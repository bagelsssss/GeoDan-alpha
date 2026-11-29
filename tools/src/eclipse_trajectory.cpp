// This Source Code Form is subject to the terms of the Eclipse Public License,
// v. 2.0. If a copy of the EPL was not distributed with this file, You can
// obtain one at https://www.eclipse.org/legal/epl-2.0/.
//
// Adapted from Eclipse Menu, src/hacks/Player/ShowTrajectory.cpp
// (https://github.com/EclipseMenu/EclipseMenu, EPL-2.0). Modified for GeoDan Tools,
// see eclipse_trajectory.hpp and THIRD_PARTY_NOTICES.md.
#include "eclipse_trajectory.hpp"

#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/GameObject.hpp>
#include <Geode/modify/EffectGameObject.hpp>
#include <Geode/modify/HardStreak.hpp>

#include <algorithm>
#include <vector>

using namespace geode::prelude;

namespace geodan::tools::trajectory {
namespace {

constexpr std::size_t kIterations = 300;            // steps per path (Eclipse uses 300)
constexpr float kInnerScale = 0.3f;                 // same inner box as the recorder (see A29)
constexpr float kLineWidth = 0.65f;

struct State {
    PlayLayer* owner = nullptr;
    PlayerObject* player1 = nullptr;                // hidden: jump held, then released
    PlayerObject* player2 = nullptr;
    CCDrawNode* draw = nullptr;
    bool simulating = false;
    bool simulationDead = false;
    bool player1Pressed = false;
    bool player2Pressed = false;
    float frameDt = 0.f;
};

State g;

// The player's collision log arrays were unnamed (m_unk4e8 to m_unk4f4) in older
// bindings and have names in newer ones. Each is cleared if it exists, so a renamed
// member does not stop the build; if none exists nothing is cleared and the preview
// may drift between steps (logged once).
template <class T>
void clearOne(T* container) {
    if (!container) return;
    if constexpr (requires { container->removeAllObjects(); }) container->removeAllObjects();
    else if constexpr (requires { container->clear(); }) container->clear();
}

template <class P>
bool resetCollisionLog(P* self) {
    bool any = false;
    if constexpr (requires { self->m_unk4e8; }) { clearOne(self->m_unk4e8); any = true; }
    if constexpr (requires { self->m_unk4ec; }) { clearOne(self->m_unk4ec); any = true; }
    if constexpr (requires { self->m_unk4f0; }) { clearOne(self->m_unk4f0); any = true; }
    if constexpr (requires { self->m_unk4f4; }) { clearOne(self->m_unk4f4); any = true; }
    if constexpr (requires { self->m_collisionLogTop; }) { clearOne(self->m_collisionLogTop); any = true; }
    if constexpr (requires { self->m_collisionLogBottom; }) { clearOne(self->m_collisionLogBottom); any = true; }
    if constexpr (requires { self->m_collisionLogLeft; }) { clearOne(self->m_collisionLogLeft); any = true; }
    if constexpr (requires { self->m_collisionLogRight; }) { clearOne(self->m_collisionLogRight); any = true; }
    return any;
}

void drawRect(const CCRect& r, ccColor4F border) {
    if (!g.draw) return;
    CCPoint pts[4] = {
        {r.getMinX(), r.getMinY()}, {r.getMinX(), r.getMaxY()},
        {r.getMaxX(), r.getMaxY()}, {r.getMaxX(), r.getMinY()},
    };
    g.draw->drawPolygon(pts, 4, ccColor4F{0.f, 0.f, 0.f, 0.f}, 0.25f, border);
}

void drawForPlayer(PlayerObject* player, ccColor4F branchColour) {
    if (!player) return;
    drawRect(player->getObjectRect(), branchColour);                              // outer box
    drawRect(player->getObjectRect(kInnerScale, kInnerScale), {0.78f, 0.78f, 0.78f, 1.f});  // inner box, light grey
}

void iterateForPlayer(PlayerObject* player, bool down, bool isPlayer2) {
    auto* pl = PlayLayer::get();
    if (!pl || !g.draw) return;
    player->setVisible(false);
    g.simulationDead = false;
    bool actionDone = false;
    const ccColor4F colour = down ? ccColor4F{0.f, 1.f, 0.1f, 1.f} : ccColor4F{1.f, 0.f, 0.1f, 1.f};

    for (std::size_t i = 0; i < kIterations; ++i) {
        const CCPoint before = player->getPosition();
        resetCollisionLog(player);

        pl->checkCollisions(player, g.frameDt, false);
        if (g.simulationDead) break;

        const bool pressed = isPlayer2 ? g.player2Pressed : g.player1Pressed;
        if (!actionDone && !pressed) {
            actionDone = true;
            down ? player->pushButton(PlayerButton::Jump) : player->releaseButton(PlayerButton::Jump);
        }

        player->update(g.frameDt);
        player->updateRotation(g.frameDt);

        g.draw->drawSegment(before, player->getPosition(), kLineWidth, colour);
    }
    drawForPlayer(player, colour);
}

void buttonForPlayer(PlayerObject* player, PlayerObject* base, bool down) {
    auto* pl = PlayLayer::get();
    if (!player || !base || !pl) return;
    const bool isPlayer2 = base == pl->m_player2;

    player->copyAttributes(base);
    player->m_gravityMod = base->m_gravityMod;

    if ((isPlayer2 && g.player2Pressed) || (!isPlayer2 && g.player1Pressed))
        down ? player->pushButton(PlayerButton::Jump) : player->releaseButton(PlayerButton::Jump);

    player->m_isOnGround = base->m_isOnGround;
    iterateForPlayer(player, down, isPlayer2);
}

PlayerObject* createHiddenPlayer(PlayLayer* pl) {
    auto* player = PlayerObject::create(1, 1, pl, pl, true);
    if (!player) return nullptr;
    player->setPosition({0, 105});
    player->setVisible(false);
    pl->m_objectLayer->addChild(player);   // the layer owns it; quit() drops our pointer
    return player;
}

void hideDraw() {
    if (g.draw) g.draw->setVisible(false);
}

// The preview is a diagnostic. It stays off while the level recorder is on, so a
// recording is never touched by the hidden players.
bool wanted() {
    auto* mod = Mod::get();
    return mod->getSettingValue<bool>("trajectory-preview")
        && !mod->getSettingValue<bool>("level-recorder");
}

void simulate() {
    auto* pl = PlayLayer::get();
    if (!pl || pl != g.owner || !g.player1 || !g.player2 || !g.draw) return;
    if (!pl->m_player1 || pl->m_player1->m_isDead) { hideDraw(); return; }

    g.simulating = true;
    g.draw->setVisible(true);
    g.draw->clear();

    buttonForPlayer(g.player1, pl->m_player1, true);
    buttonForPlayer(g.player2, pl->m_player1, false);
    if (pl->m_gameState.m_isDualMode && pl->m_player2) {
        buttonForPlayer(g.player1, pl->m_player2, true);
        buttonForPlayer(g.player2, pl->m_player2, false);
    }
    g.simulating = false;
}

}  // namespace

bool isSimulating() { return g.simulating; }

bool isHiddenPlayer(PlayerObject* p) { return p && (p == g.player1 || p == g.player2); }

void markSimulationDead() { g.simulationDead = true; }

void setFrameDelta(float dt) { g.frameDt = dt; }

void tick() {
    if (wanted()) simulate();
    else hideDraw();
}

void onButton(bool down, int button, bool isPlayer1) {
    if (button != 1) return;
    (isPlayer1 ? g.player1Pressed : g.player2Pressed) = down;
}

void initFor(PlayLayer* layer) {
    quit();
    if (!layer || !layer->m_objectLayer) return;
    g.owner = layer;
    g.player1 = createHiddenPlayer(layer);
    g.player2 = createHiddenPlayer(layer);
    g.draw = CCDrawNode::create();
    if (g.draw) {
        g.draw->setVisible(false);
        layer->m_objectLayer->addChild(g.draw, 10001);
    }
}

void quit() {
    g = State{};
}

}  // namespace geodan::tools::trajectory

namespace traj = geodan::tools::trajectory;

// New hooks only. Functions GeoDan's overlay already hooks are not hooked twice.

class $modify(GeoDanTrajectoryPlayLayer, PlayLayer) {
    bool init(GJGameLevel* level, bool useReplay, bool dontCreateObjects) {
        const bool ok = PlayLayer::init(level, useReplay, dontCreateObjects);
        if (ok) traj::initFor(this);
        return ok;
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        if (traj::isSimulating() && traj::isHiddenPlayer(player)) {
            traj::markSimulationDead();
            return;
        }
        PlayLayer::destroyPlayer(player, object);
    }

    void flipGravity(PlayerObject* player, bool flip, bool noEffects) {
        if (traj::isSimulating()) return;
        PlayLayer::flipGravity(player, flip, noEffects);
    }
};

class $modify(GeoDanTrajectoryHardStreak, HardStreak) {
    void addPoint(CCPoint point) {
        if (traj::isSimulating()) return;
        HardStreak::addPoint(point);
    }
};

class $modify(GeoDanTrajectoryEffectObject, EffectGameObject) {
    void triggerObject(GJBaseGameLayer* layer, int p1, const gd::vector<int>* p2) {
        if (traj::isSimulating()) return;
        EffectGameObject::triggerObject(layer, p1, p2);
    }
};

class $modify(GeoDanTrajectoryGameObject, GameObject) {
    void playShineEffect() {
        if (traj::isSimulating()) return;
        GameObject::playShineEffect();
    }
};

class $modify(GeoDanTrajectoryPlayer, PlayerObject) {
    void playSpiderDashEffect(CCPoint from, CCPoint to) {
        if (traj::isSimulating()) return;
        PlayerObject::playSpiderDashEffect(from, to);
    }

    void incrementJumps() {
        if (traj::isSimulating()) return;
        PlayerObject::incrementJumps();
    }

    void ringJump(RingObject* ring, bool p1) {
        if (traj::isSimulating()) return;
        PlayerObject::ringJump(ring, p1);
    }

    // The real player's step length is the simulation step.
    void update(float dt) {
        PlayerObject::update(dt);
        if (auto* pl = PlayLayer::get(); pl && !traj::isSimulating())
            traj::setFrameDelta(dt / pl->m_gameState.m_timeWarp);
    }
};

class $modify(GeoDanTrajectoryGameLayer, GJBaseGameLayer) {
    bool canBeActivatedByPlayer(PlayerObject* player, EffectGameObject* object) {
        if (traj::isSimulating()) return false;
        return GJBaseGameLayer::canBeActivatedByPlayer(player, object);
    }

    // Do not trigger objects early: only solids, hazards and slopes are collided with.
    void collisionCheckObjects(PlayerObject* player, gd::vector<GameObject*>* objects, int count, float dt) {
        if (traj::isSimulating() && objects) {
            gd::vector<GameObject*> saved = *objects;
            objects->erase(std::remove_if(objects->begin(), objects->end(), [](GameObject* o) {
                return o->m_objectType != GameObjectType::Solid
                    && o->m_objectType != GameObjectType::Hazard
                    && o->m_objectType != GameObjectType::AnimatedHazard
                    && o->m_objectType != GameObjectType::Slope;
            }), objects->end());
            GJBaseGameLayer::collisionCheckObjects(player, objects, static_cast<int>(objects->size()), dt);
            *objects = saved;
            return;
        }
        GJBaseGameLayer::collisionCheckObjects(player, objects, count, dt);
    }

    void updateCamera(float dt) {
        traj::tick();
        GJBaseGameLayer::updateCamera(dt);
    }
};
