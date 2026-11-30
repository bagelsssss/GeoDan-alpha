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
#include <string>
#include <vector>

using namespace geode::prelude;

namespace geodan::tools::trajectory {
namespace {

constexpr std::size_t kIterations = 300;            // steps per path (Eclipse uses 300)
constexpr std::size_t kIterationsDual = 100;        // dual mode steps four hidden paths a frame; 300 each cost 45 fps (A36)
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
    CCLabelBMFont* status = nullptr;
    std::string statusText;
    int steps = 0, ticks = 0;
    bool dead = false;
    CCPoint start{}, end{};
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

namespace lg = geodan::core::trajlog;

// Steps one hidden player. Drawing is the preview; `record`, when given, collects the positions
// (the node position, getPositionX/Y: a hidden player's m_position is not advanced by update, so recording it gave stationary paths, see A36) for trajectory.csv. Either, both or,
// for a headless run, only the recording.
void iterateForPlayer(PlayerObject* player, bool down, bool isPlayer2, std::size_t horizon,
                      bool draw, lg::Path* record) {
    auto* pl = PlayLayer::get();
    if (!pl || (draw && !g.draw)) return;
    player->setVisible(false);
    g.simulationDead = false;
    bool actionDone = false;
    const ccColor4F colour = down ? ccColor4F{0.f, 1.f, 0.1f, 1.f} : ccColor4F{1.f, 0.f, 0.1f, 1.f};

    if (record) {
        record->start = {static_cast<double>(player->getPositionX()), static_cast<double>(player->getPositionY())};
        record->stepSeconds = static_cast<double>(g.frameDt);
        record->positions.clear();
        record->died = false;
    }

    for (std::size_t i = 0; i < horizon; ++i) {
        const CCPoint before = player->getPosition();
        resetCollisionLog(player);

        pl->checkCollisions(player, g.frameDt, false);
        if (g.simulationDead) {
            g.dead = true;
            if (record) record->died = true;   // destroyed after positions.size() steps
            break;
        }

        const bool pressed = isPlayer2 ? g.player2Pressed : g.player1Pressed;
        if (!actionDone && !pressed) {
            actionDone = true;
            down ? player->pushButton(PlayerButton::Jump) : player->releaseButton(PlayerButton::Jump);
        }

        player->update(g.frameDt);
        player->updateRotation(g.frameDt);

        if (record)
            record->positions.push_back({static_cast<double>(player->getPositionX()),
                                         static_cast<double>(player->getPositionY())});
        if (draw) {
            g.draw->drawSegment(before, player->getPosition(), kLineWidth, colour);
            if (i == 0) g.start = before;
            g.end = player->getPosition();
        }
        ++g.steps;
    }
    if (draw) drawForPlayer(player, colour);
}

void buttonForPlayer(PlayerObject* player, PlayerObject* base, bool down, std::size_t horizon,
                     bool draw, lg::Path* record) {
    auto* pl = PlayLayer::get();
    if (!player || !base || !pl) return;
    const bool isPlayer2 = base == pl->m_player2;

    player->copyAttributes(base);
    player->m_gravityMod = base->m_gravityMod;

    if ((isPlayer2 && g.player2Pressed) || (!isPlayer2 && g.player1Pressed))
        down ? player->pushButton(PlayerButton::Jump) : player->releaseButton(PlayerButton::Jump);

    player->m_isOnGround = base->m_isOnGround;
    if (record) {
        record->player = isPlayer2 ? 2 : 1;
        record->branch = down ? lg::Branch::Held : lg::Branch::Released;
    }
    iterateForPlayer(player, down, isPlayer2, horizon, draw, record);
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

void setStatus(const std::string& text) {
    g.statusText = text;
    if (!g.status) return;
    g.status->setVisible(true);
    g.status->setString(text.c_str());
}

void simulate() {
    auto* pl = PlayLayer::get();
    if (!pl) return;
    if (pl != g.owner) { setStatus("TRAJ: layer mismatch (init did not run for this level)"); return; }
    if (!g.player1 || !g.player2) { setStatus("TRAJ: hidden players were not created"); return; }
    if (!g.draw) { setStatus("TRAJ: no draw node"); return; }
    if (!pl->m_player1 || pl->m_player1->m_isDead) { hideDraw(); setStatus("TRAJ: player dead, paused"); return; }

    g.steps = 0;
    g.dead = false;
    g.simulating = true;
    g.draw->setVisible(true);
    g.draw->clear();

    const bool dual = pl->m_gameState.m_isDualMode && pl->m_player2;
    const std::size_t horizon = dual ? kIterationsDual : kIterations;
    buttonForPlayer(g.player1, pl->m_player1, true, horizon, true, nullptr);
    buttonForPlayer(g.player2, pl->m_player1, false, horizon, true, nullptr);
    if (dual) {
        buttonForPlayer(g.player1, pl->m_player2, true, horizon, true, nullptr);
        buttonForPlayer(g.player2, pl->m_player2, false, horizon, true, nullptr);
    }
    g.simulating = false;
    ++g.ticks;
    setStatus(fmt::format("TRAJ ok: dt {:.5f} steps {} dead {} start ({:.0f},{:.0f}) end ({:.0f},{:.0f}) real ({:.0f},{:.0f})",
        g.frameDt, g.steps, g.dead ? 1 : 0, g.start.x, g.start.y, g.end.x, g.end.y,
        pl->m_player1->getPositionX(), pl->m_player1->getPositionY()));
}

}  // namespace

bool recordPaths(PlayLayer* pl, std::size_t horizon, std::vector<lg::Path>& out) {
    out.clear();
    if (!pl || pl != g.owner || !g.player1 || !g.player2) return false;
    if (!pl->m_player1 || pl->m_player1->m_isDead || !(g.frameDt > 0.f) || horizon == 0) return false;

    g.simulating = true;
    g.steps = 0;
    g.dead = false;
    const auto run = [&](PlayerObject* base) {
        lg::Path held, released;
        buttonForPlayer(g.player1, base, true, horizon, false, &held);
        buttonForPlayer(g.player2, base, false, horizon, false, &released);
        out.push_back(std::move(held));
        out.push_back(std::move(released));
    };
    run(pl->m_player1);
    if (pl->m_gameState.m_isDualMode && pl->m_player2) run(pl->m_player2);
    g.simulating = false;
    return true;
}

bool isSimulating() { return g.simulating; }

bool isHiddenPlayer(PlayerObject* p) { return p && (p == g.player1 || p == g.player2); }

void markSimulationDead() { g.simulationDead = true; }

void setFrameDelta(float dt) { g.frameDt = dt; }

void tick() {
    auto* mod = Mod::get();
    if (!mod->getSettingValue<bool>("trajectory-preview")) {
        hideDraw();
        if (g.status) g.status->setVisible(false);
        return;
    }
    simulate();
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
    g.status = CCLabelBMFont::create("TRAJ", "chatFont.fnt");
    if (g.status) {
        g.status->setScale(0.35f);
        g.status->setAnchorPoint(ccp(0.f, 0.f));
        g.status->setColor(ccc3(120, 255, 160));
        g.status->setPosition(ccp(4.f, 4.f));
        g.status->setVisible(false);
        layer->addChild(g.status, 100002);
    }
    log::info("trajectory: init owner={} p1={} p2={} draw={} label={}",
        static_cast<void*>(layer), static_cast<void*>(g.player1), static_cast<void*>(g.player2),
        static_cast<void*>(g.draw), static_cast<void*>(g.status));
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
