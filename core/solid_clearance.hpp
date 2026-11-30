// GeoDan solid clearance (BUGLOG A27). Portable, no Geode.
//
// hitboxes.csv holds only the player and hazards, so a squeeze between two solid blocks never
// showed up in the clearance and a section of solids with no spikes counted as zero demand. The
// static solids are in level_objects.csv (core/level_objects.hpp). This module measures the gap
// between the player's box and the nearest solid that can kill it.
//
// Which solids count. The player's inner box detects lethal collisions with solids; the outer box
// lands on surfaces (the user's definition, BUGLOG A29). A solid under the player's feet is a floor
// to stand on, not a threat, so it is left out: with normal gravity a solid whose top is at or
// below the bottom of the player's box, with the mirror rule when gravity is flipped. Everything
// else is a threat: a wall ahead, a block above, a gap's far edge.
//
// Geometry. Solids are taken as their own rectangles (the outer box, getObjectRect()), in level
// units, the same space as world_x and world_y in states.csv. The player's box comes from
// hitboxes.csv in capture pixels, so the size is converted to level units with a scale fitted from
// the hazards that appear in both files (their capture rectangle against their outer box). The
// camera follows the player, so a world position needs no camera of its own.
//
// What is not measured: rotated solids are their axis-aligned box (a lower bound on the gap),
// slopes and moving objects are not solids here, and a level_objects.csv that is missing or has no
// usable scale leaves solids unmeasured, which the case file says.
#pragma once

#include "level_objects.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <vector>

namespace geodan::core::solids {

struct Solid {
    double minX = 0.0, minY = 0.0, maxX = 0.0, maxY = 0.0;
};

// A player's position (box centre) from states.csv.
struct Pose {
    double x = 0.0, y = 0.0;
    bool upsideDown = false;
    bool valid = false;
};

// Solid blocks the model can represent: category solid, status ok, with an outer box.
inline std::vector<Solid> collectSolids(const std::vector<level::LevelObject>& objects) {
    std::vector<Solid> out;
    for (const auto& o : objects) {
        if (o.category != level::ObjectCategory::Solid || !o.ok() || !o.outerBox) continue;
        out.push_back({o.outerBox->minX, o.outerBox->minY, o.outerBox->maxX, o.outerBox->maxY});
    }
    return out;
}

// Capture pixels per level unit, as the median of (rectangle width / box width) over the
// pairs given. nullopt without a usable pair. A pair is (capture width in px, box width in units).
struct ScalePair {
    double pixels = 0.0, units = 0.0;
};

inline std::optional<double> fitPixelsPerUnit(std::vector<ScalePair> pairs) {
    std::vector<double> ratios;
    for (const auto& p : pairs)
        if (std::isfinite(p.pixels) && std::isfinite(p.units) && p.pixels > 0.0 && p.units > 0.5)
            ratios.push_back(p.pixels / p.units);
    if (ratios.empty()) return std::nullopt;
    std::sort(ratios.begin(), ratios.end());
    return ratios[ratios.size() / 2];
}

// Rectangle gap in level units: 0 when the rectangles touch or overlap.
inline double rectGap(double aMinX, double aMinY, double aMaxX, double aMaxY, const Solid& b) {
    const double dx = std::max({0.0, b.minX - aMaxX, aMinX - b.maxX});
    const double dy = std::max({0.0, b.minY - aMaxY, aMinY - b.maxY});
    return std::hypot(dx, dy);
}

// True when the solid is a floor under the player (normal gravity) or a ceiling over it
// (flipped gravity): a surface to land on, not a threat. eps absorbs rounding.
inline bool isSupport(const Solid& s, const Pose& p, double halfHeight, double eps = 0.5) {
    return p.upsideDown ? s.minY >= p.y + halfHeight - eps : s.maxY <= p.y - halfHeight + eps;
}

// Distance in level units from the player's box (centre `pose`, half sizes hx, hy) to the nearest
// threatening solid within `range` units. nullopt when there is none.
inline std::optional<double> nearestThreatGap(const std::vector<Solid>& solids, const Pose& pose,
                                              double hx, double hy, double range = 400.0) {
    if (!pose.valid || hx <= 0.0 || hy <= 0.0) return std::nullopt;
    double best = std::numeric_limits<double>::infinity();
    const double minX = pose.x - hx, maxX = pose.x + hx, minY = pose.y - hy, maxY = pose.y + hy;
    for (const auto& s : solids) {
        if (s.maxX < minX - range || s.minX > maxX + range) continue;
        if (isSupport(s, pose, hy)) continue;
        best = std::min(best, rectGap(minX, minY, maxX, maxY, s));
    }
    if (!std::isfinite(best) || best > range) return std::nullopt;
    return best;
}

}  // namespace geodan::core::solids
