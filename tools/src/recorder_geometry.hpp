// Game-facing adapter: snapshots the existing diagnostic collision geometry
// into portable capture-pixel bounds. This is metadata only; it never changes
// gameplay collision or rendering.
#pragma once

#include <Geode/Geode.hpp>

#include <algorithm>
#include <cstdint>
#include <vector>

#include "core/hitbox_model.hpp"
#include "core/level_objects.hpp"
#include "core/recorder_geometry.hpp"
#include "overlay_renderer.hpp"

namespace geodan::tools::capture {

namespace hb = geodan::core::hitbox;
namespace rec = geodan::core::recorder;
namespace overlay = geodan::tools::overlay;
namespace lvl = geodan::core::level;

inline rec::CaptureBounds mapObjectLayerRect(
    const CCRect& rect, CCNode* objectLayer, const rec::CaptureTransform& transform) {
    if (!objectLayer) return {};
    const CCPoint corners[] = {
        ccp(rect.getMinX(), rect.getMinY()),
        ccp(rect.getMaxX(), rect.getMinY()),
        ccp(rect.getMaxX(), rect.getMaxY()),
        ccp(rect.getMinX(), rect.getMaxY())
    };
    std::vector<rec::CapturePoint> world;
    world.reserve(4);
    for (const auto& corner : corners) {
        const auto point = objectLayer->convertToWorldSpace(corner);
        world.push_back({point.x, point.y});
    }
    return rec::boundsFromWorldPoints(world, transform);
}

inline rec::CaptureBounds mapObjectLayerPolygon(
    const std::vector<hb::Pt>& polygon, CCNode* objectLayer,
    const rec::CaptureTransform& transform) {
    if (!objectLayer || polygon.size() < 3) return {};
    std::vector<rec::CapturePoint> world;
    world.reserve(polygon.size());
    for (const auto& vertex : polygon) {
        const auto point = objectLayer->convertToWorldSpace(ccp(vertex.x, vertex.y));
        world.push_back({point.x, point.y});
    }
    return rec::boundsFromWorldPoints(world, transform);
}

inline void markUnsupported(rec::FrameGeometry& frame, const char* reason, int objectType = -1) {
    frame.status = rec::GeometryStatus::Unsupported;
    frame.unsupportedNotes.push_back({reason, objectType});
}

inline void addPlayer(rec::FrameGeometry& frame, PlayerObject* player,
                      std::uint64_t playerId, CCNode* objectLayer,
                      const rec::CaptureTransform& transform) {
    if (!player || !player->isVisible()) {
        markUnsupported(frame, "player_hidden");
        return;
    }
    // This is the inner collision block already used by the live hitbox trail.
    // It is a diagnostic proxy until checked against the engine collision path.
    const auto bounds = mapObjectLayerRect(
        player->getObjectRect(0.3f, 0.3f), objectLayer, transform);
    if (!bounds.valid()) {
        markUnsupported(frame, "player_bounds_invalid");
        return;
    }
    const auto clipped = rec::clipToCapture(bounds, transform.width, transform.height);
    if (clipped.valid())
        frame.entities.push_back({rec::GeometryEntityKind::Player, playerId, clipped});

    // A29: the outer box too. Hazards are probably tested against it, so clearance to hazards is
    // measured from it. A missing or invalid outer box is not an error: analysis falls back to the
    // inner box and says so.
    const auto outerBounds = mapObjectLayerRect(player->getObjectRect(), objectLayer, transform);
    const auto outerClipped = rec::clipToCapture(outerBounds, transform.width, transform.height);
    if (outerClipped.valid())
        frame.entities.push_back({rec::GeometryEntityKind::PlayerOuter, playerId, outerClipped});
}

inline rec::FrameGeometry snapshotGeometry(
    PlayLayer* layer, std::uint64_t sequence, rec::CapturePhase phase,
    const rec::CaptureTransform& transform) {
    rec::FrameGeometry frame;
    frame.sequence = sequence;
    frame.phase = phase;
    frame.status = rec::GeometryStatus::Valid;
    if (phase == rec::CapturePhase::Unknown) markUnsupported(frame, "phase_unknown");

    if (!layer || !layer->m_objectLayer || !layer->m_objects || !transform.valid()) {
        markUnsupported(frame, "layer_missing");
        return frame;
    }

    addPlayer(frame, layer->m_player1, 1, layer->m_objectLayer, transform);
    if (layer->m_player2 && layer->m_player2->isVisible())
        addPlayer(frame, layer->m_player2, 2, layer->m_objectLayer, transform);

    for (unsigned int i = 0; i < layer->m_objects->count(); ++i) {
        auto* object = static_cast<GameObject*>(layer->m_objects->objectAtIndex(i));
        if (!object || object->getGroupDisabled() || object->m_isNoTouch) continue;

        const int type = static_cast<int>(object->getType());
        if (type == 7) continue; // Decoration is explicitly non-collidable.
        if (hb::isRecorderIgnored(type)) {
            // Logged for the reasons file only; the frame stays supported.
            frame.unsupportedNotes.push_back({"ignored_type", type});
            continue;
        }

        const auto classification = hb::classifyType(type);
        const bool hazardousSlope =
            object->getType() == GameObjectType::Slope && object->m_slopeIsHazard;

        if (classification.category == hb::Category::Unclassified || !classification.draw) {
            // Unknown interactive types are not silently interpreted as safe, but one that is off
            // screen cannot affect this frame (A37: one far-away object rejected every frame).
            // Bounds that cannot be mapped still count: unknown is not harmless.
            const auto outer = mapObjectLayerRect(object->getObjectRect(), layer->m_objectLayer, transform);
            if (rec::unclassifiedMarksFrame(outer, transform.width, transform.height))
                markUnsupported(frame, "unclassified", type);
            continue;
        }
        if (classification.category != hb::Category::Hazard && !hazardousSlope)
            continue;

        std::vector<hb::Pt> polygon;
        hb::Category category = hb::Category::Unclassified;
        bool hazardEdge = false;
        hb::Pt edgeA, edgeB;
        if (!overlay::buildShape(object, true, polygon, category,
                                  hazardEdge, edgeA, edgeB)) {
            markUnsupported(frame, "shape_failed", type);
            continue;
        }
        // A lethal slope edge is a segment, not a filled polygon. The current
        // parser contract stores rectangles, so preserve uncertainty explicitly.
        if (hazardEdge || polygon.size() < 3) {
            markUnsupported(frame, hazardEdge ? "hazard_edge" : "polygon_too_small", type);
            continue;
        }

        const auto bounds = mapObjectLayerPolygon(polygon, layer->m_objectLayer, transform);
        if (!bounds.valid()) {
            markUnsupported(frame, "hazard_bounds_invalid", type);
            continue;
        }
        if (!rec::intersectsCapture(bounds, transform.width, transform.height)) continue;
        const auto clipped = rec::clipToCapture(bounds, transform.width, transform.height);
        if (!clipped.valid()) {
            markUnsupported(frame, "hazard_clip_invalid", type);
            continue;
        }
        // Object-array index is stable for the duration of a level session and
        // unique within each frame. It is not a persistent editor object ID.
        frame.entities.push_back({rec::GeometryEntityKind::Hazard,
                                  static_cast<std::uint64_t>(i) + 1, clipped});
    }

    if (std::none_of(frame.entities.begin(), frame.entities.end(), [](const auto& entity) {
            return entity.kind == rec::GeometryEntityKind::Player;
        })) {
        markUnsupported(frame, "no_player");
    }
    return frame;
}

// One-time dump of the level's collidable geometry for level_objects.csv (BUGLOG A27, trajectory
// P0). Uses the same object filter and the same shape builder as the per-frame hazard snapshot, so
// the two agree. The index is the object-array position plus one: the id hitboxes.csv gives a
// hazard. Coordinates are the object layer's, in level units. An object whose shape cannot be
// taken is kept with a reason and no polygon, so the simulator knows it is there and does not
// treat the space as empty. Adds the editor object id, a hazardous slope's lethal edge and the
// object's outer and inner rects. Not compiled or run in the agent sandbox.
inline std::vector<lvl::LevelObject> snapshotLevelObjects(PlayLayer* layer) {
    std::vector<lvl::LevelObject> objects;
    if (!layer || !layer->m_objects) return objects;
    objects.reserve(layer->m_objects->count());

    for (unsigned int i = 0; i < layer->m_objects->count(); ++i) {
        auto* object = static_cast<GameObject*>(layer->m_objects->objectAtIndex(i));
        if (!object || object->getGroupDisabled() || object->m_isNoTouch) continue;

        const int type = static_cast<int>(object->getType());
        if (type == 7) continue;                 // decoration is explicitly non-collidable
        if (hb::isRecorderIgnored(type)) continue;
        const auto classification = hb::classifyType(type);
        if (!classification.draw) continue;

        lvl::LevelObject entry;
        entry.index = static_cast<std::uint64_t>(i) + 1;
        entry.objectId = object->m_objectID;
        entry.type = type;
        switch (classification.category) {
            case hb::Category::Hazard: entry.category = lvl::ObjectCategory::Hazard; break;
            case hb::Category::Solid: entry.category = lvl::ObjectCategory::Solid; break;
            case hb::Category::Modifier: entry.category = lvl::ObjectCategory::Modifier; break;
            case hb::Category::Unclassified: entry.category = lvl::ObjectCategory::Unclassified; break;
        }

        std::vector<hb::Pt> polygon;
        hb::Category category = hb::Category::Unclassified;
        bool hazardEdge = false;
        hb::Pt edgeA, edgeB;
        if (!overlay::buildShape(object, true, polygon, category, hazardEdge, edgeA, edgeB)) {
            entry.status = "shape_failed";
        } else {
            for (const auto& vertex : polygon)
                entry.vertices.push_back({static_cast<double>(vertex.x), static_cast<double>(vertex.y)});
            if (hazardEdge)  // a hazardous slope: the polygon is the slope, only this edge kills
                entry.edge = lvl::Edge{{static_cast<double>(edgeA.x), static_cast<double>(edgeA.y)},
                                       {static_cast<double>(edgeB.x), static_cast<double>(edgeB.y)}};
            if (polygon.size() < 3) entry.status = "polygon_too_small";
        }

        // The game's own rects for the object: the full one, and the one taken with the scale the
        // player's inner box uses. Which of them the game tests an object against is A29; the
        // simulator can be fitted with either.
        const auto toBox = [](const cocos2d::CCRect& r) {
            return lvl::Box{r.getMinX(), r.getMinY(), r.getMaxX(), r.getMaxY()};
        };
        entry.outerBox = toBox(object->getObjectRect());
        entry.innerBox = toBox(object->getObjectRect(0.3f, 0.3f));
        objects.push_back(std::move(entry));
    }
    return objects;
}

} // namespace geodan::tools::capture
