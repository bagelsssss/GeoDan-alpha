// GeoDan trajectory model, phase P1 (portable, no Geode). The cube's motion over a level's
// blocks, written to be replayed against states.csv. It is the model's own physics: it never
// asks the game. Fitted to test level 2 (media-and-test-footage sessions 2, 3, 4 and 6; the
// numbers and where each came from are in docs/trajectory-design.md, "P1 results").
//
// Time. The game advances in fixed small steps of 1/480 s ("sub-steps"). A captured frame at
//   60 fps holds 8, but when the game hitches it holds 6 or 10 (an x step of 0.75x or 1.25x).
//   The caller says how many sub-steps each captured frame holds (substepsFromDx()).
// Horizontal. x grows by unitsPerSecond / 480 per sub-step. Speed portals change the speed when
//   the cube's centre passes them.
// Vertical. One velocity vy. Each sub-step: y += vy / 8; vy -= gravity / 8 (per-frame units).
//   A jump sets vy to the launch velocity; it starts at one sub-step inside a captured frame that
//   the capture timestamps cannot reveal, so the caller supplies it (a fit finds it).
// Collisions. Blocks are checked in 2-sub-step chunks (240 Hz): the cube leaves a block top when
//   its box no longer overlaps the block after the chunk, and starts falling with an initial
//   velocity of -1.5 gravity/8 at the START of that chunk; it lands when its bottom reaches a top
//   during a chunk, with a small tolerance so a corner landing counts as a landing.
//
// NOT modelled (later phases): death, ceilings, block sides, orbs, pads, other modes, and the
// jump that starts when a held or buffered press meets a landing (reported as `rejump`; the cube
// stays on the ground with the button treated as released; see BUGLOG A34). A launch at a speed
// whose jump constants are not fitted is refused (`unsupported`), never guessed.
#pragma once

#include "level_objects.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace geodan::core::trajectory {

inline constexpr int kSubstepsPerFrame = 8;           // at 60 captured frames per second
inline constexpr double kSubstepsPerSecond = 480.0;
inline constexpr double kCubeHalf = 15.0;             // 30 x 30 cube
inline constexpr double kGroundTop = 90.0;            // top of the ground
// Support rule constants (fitted; ranges in the design doc). The cube is supported by a block
// while it overlaps it horizontally: its right edge must pass the block's left edge by more
// than kLeftInset, and its left edge must still be left of the block's right edge.
inline constexpr double kLeftInset = 3.0;             // fitted range 1 .. 5 (one corner landing)
inline constexpr double kRightInset = 0.0;            // fitted range -0.09 .. 0.05 (six walk-offs)
inline constexpr double kLandMargin = 3.0;            // fitted: at least 1.5 (one corner landing)
inline constexpr double kWalkOffVelocity = -1.5;      // in units of gravity / 8 (six walk-offs)

enum class Speed { Slow, Normal, Double, Triple, Quadruple };

struct Physics {
    double unitsPerSecond = 0.0;
    double launchVelocity = 0.0;   // vy right after a jump, units per frame
    double gravity = 0.0;          // units per frame squared
    bool jumpFitted = false;       // false: the speed is known, its jump constants are not
};

// Jump constants are fitted only where a recorded jump exists: 1x (many jumps, under 0.01 px)
// and 0.7x (one jump). 2x, 3x and 4x need jumps recorded in those sections.
inline Physics physicsFor(Speed speed) {
    switch (speed) {
        case Speed::Slow: return {251.20, 9.416, 0.7633, true};
        case Speed::Normal: return {311.58, 9.916, 0.77756, true};
        case Speed::Double: return {387.42, 0.0, 0.0, false};
        case Speed::Triple: return {468.0, 0.0, 0.0, false};
        case Speed::Quadruple: return {576.0, 0.0, 0.0, false};
    }
    return {};
}

// Sub-steps a captured frame holds, from how far x moved in it. 8 for a normal frame.
inline int substepsFromDx(double dx, const Physics& physics) {
    const double perSubstep = physics.unitsPerSecond / kSubstepsPerSecond;
    if (perSubstep <= 0.0) return 0;
    return static_cast<int>(std::lround(dx / perSubstep));
}

struct Block {
    double left = 0.0, bottom = 0.0, right = 0.0, top = 0.0;
};

struct Portal {
    double x = 0.0;
    Speed speed = Speed::Normal;
};

struct Level {
    std::vector<Block> blocks;     // solid, axis-aligned
    std::vector<Portal> portals;   // sorted by x
    int skipped = 0;               // solid objects that are not axis-aligned rectangles
};

// The speed portal object ids of the editor.
inline bool portalSpeed(int objectId, Speed& out) {
    switch (objectId) {
        case 200: out = Speed::Slow; return true;
        case 201: out = Speed::Normal; return true;
        case 202: out = Speed::Double; return true;
        case 203: out = Speed::Triple; return true;
        case 1334: out = Speed::Quadruple; return true;
        default: return false;
    }
}

inline Level levelFromObjects(const std::vector<level::LevelObject>& objects) {
    Level level;
    for (const auto& o : objects) {
        if (!o.ok() || o.vertices.empty()) continue;
        double minX = o.vertices[0].x, maxX = minX, minY = o.vertices[0].y, maxY = minY;
        for (const auto& v : o.vertices) {
            minX = std::min(minX, v.x); maxX = std::max(maxX, v.x);
            minY = std::min(minY, v.y); maxY = std::max(maxY, v.y);
        }
        if (o.category == level::ObjectCategory::Solid) {
            const bool rect = o.vertices.size() == 4 &&
                std::all_of(o.vertices.begin(), o.vertices.end(), [&](const level::Vertex& v) {
                    return (v.x == minX || v.x == maxX) && (v.y == minY || v.y == maxY);
                });
            if (rect) level.blocks.push_back({minX, minY, maxX, maxY});
            else ++level.skipped;
        } else if (o.category == level::ObjectCategory::Modifier) {
            Speed speed;
            if (portalSpeed(o.objectId, speed)) level.portals.push_back({(minX + maxX) / 2.0, speed});
        }
    }
    std::sort(level.portals.begin(), level.portals.end(), [](const Portal& a, const Portal& b) { return a.x < b.x; });
    return level;
}

struct Cube {
    double x = 0.0;
    double y = 0.0;
    double vy = 0.0;
    bool onGround = true;
    bool held = false;            // the jump button is down
    Speed speed = Speed::Normal;
};

struct FrameInput {
    int substeps = kSubstepsPerFrame;
    int pressAt = -1;     // sub-step (0-based) in this frame where the button goes down; -1 none
    int releaseAt = -1;   // sub-step where it goes up; -1 none
};

struct FrameResult {
    bool launched = false;
    bool landed = false;
    bool unsupported = false;     // a launch was asked for but the speed has no fitted jump
    bool rejump = false;          // landed while the button was down: the game would jump again (unmodelled)
};

// The top of the highest block (or the ground) that supports a cube centred at x whose bottom was
// at `bottom`; blocks whose top is more than kLandMargin above the bottom do not.
inline double supportTop(const Level& level, double x, double bottom) {
    double best = kGroundTop;
    for (const auto& b : level.blocks) {
        if (x + kCubeHalf - kLeftInset > b.left && x - kCubeHalf + kRightInset < b.right &&
            b.top <= bottom + kLandMargin && b.top > best)
            best = b.top;
    }
    return best;
}

// One captured frame.
inline FrameResult advanceFrame(Cube& cube, const Level& level, const FrameInput& input) {
    FrameResult result;
    double chunkStartBottom = cube.y - kCubeHalf;
    for (int i = 0; i < input.substeps; ++i) {
        Physics p = physicsFor(cube.speed);
        const double dx = p.unitsPerSecond / kSubstepsPerSecond;
        const double u = p.gravity / kSubstepsPerFrame;
        if (i == input.pressAt) cube.held = true;
        if (i == input.releaseAt) cube.held = false;
        if (i % 2 == 0) {
            chunkStartBottom = cube.y - kCubeHalf;
            // Leave the block when, after this chunk, the cube no longer overlaps it.
            if (cube.onGround && supportTop(level, cube.x + 2.0 * dx, cube.y - kCubeHalf) < cube.y - kCubeHalf - 1e-6) {
                cube.onGround = false;
                cube.vy = kWalkOffVelocity * u;
            }
        }
        cube.x += dx;
        for (const auto& portal : level.portals)
            if (cube.x - dx < portal.x && portal.x <= cube.x) {
                cube.speed = portal.speed;
                p = physicsFor(cube.speed);
            }
        if (cube.onGround && cube.held) {
            if (!p.jumpFitted) {
                result.unsupported = true;
            } else {
                cube.vy = p.launchVelocity;
                cube.onGround = false;
                result.launched = true;
            }
        }
        if (!cube.onGround) {
            cube.y += cube.vy / kSubstepsPerFrame;
            cube.vy -= p.gravity / kSubstepsPerFrame;
            if (i % 2 == 1) {
                const double top = supportTop(level, cube.x, chunkStartBottom);
                if (cube.y - kCubeHalf <= top) {
                    cube.y = top + kCubeHalf;
                    cube.vy = 0.0;
                    cube.onGround = true;
                    result.landed = true;
                    if (cube.held) {
                        result.rejump = true;
                        cube.held = false;   // the game would jump again here; not modelled, so the cube stays down
                    }
                }
            }
        }
    }
    return result;
}

} // namespace geodan::core::trajectory
