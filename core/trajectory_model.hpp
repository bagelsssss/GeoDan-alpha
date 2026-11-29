// GeoDan trajectory model, phase P1 (portable, no Geode). The cube's motion, written to be
// replayed against states.csv. It is the model's own physics: it never asks the game.
//
// What is modelled (and fitted to recorded sessions, see docs/trajectory-design.md):
//   * Time. The game advances in fixed small steps of 1/480 s. One captured frame at 60 fps holds
//     8 of them, but when the game hitches a captured frame holds 6 or 10 (seen as an x step of
//     0.75x or 1.25x the usual one). The model therefore advances in sub-steps, and the caller
//     says how many sub-steps each captured frame holds (substepsFromDx() reads that off x).
//   * Horizontal: x grows by unitsPerSecond / 480 per sub-step.
//   * Vertical: one velocity, vy. A jump sets vy to the launch velocity. Each sub-step then does
//       y += vy / 8;  vy -= gravity / 8;
//     (per-frame units, so the numbers read as units per frame and per frame squared).
//   * A jump starts part-way through a captured frame: `substepsBeforeLaunch` sub-steps of that
//     frame pass before it. The game's own input timing is finer than the capture, so this number
//     cannot be read off the capture timestamps; the replay takes it as an input and a fit finds it.
//   * Floor: one flat floor height for now. Landing clamps y to the floor and zeroes vy.
//
// NOT modelled yet (later phases): block tops and walk-off edges, ceilings, death, orbs, pads,
// portals other than speed, other modes. A launch at a speed whose jump constants are not yet
// fitted is refused (FrameResult::unsupported), never guessed.
#pragma once

#include <cmath>
#include <cstdint>

namespace geodan::core::trajectory {

inline constexpr int kSubstepsPerFrame = 8;           // at 60 captured frames per second
inline constexpr double kSubstepsPerSecond = 480.0;

enum class Speed { Slow, Normal, Double, Triple, Quadruple };

struct Physics {
    double unitsPerSecond = 0.0;
    double launchVelocity = 0.0;   // vy right after a jump, units per frame
    double gravity = 0.0;          // units per frame squared
    bool jumpFitted = false;       // false: the speed is known, its jump constants are not
};

// Speeds: measured from section 1 and the speed section of test level 2 (BUGLOG A32). The jump
// constants are fitted only where a recorded jump exists: 1x (many jumps, error under 0.01 px)
// and 0.7x (one jump). Fits at 2x, 3x and 4x need jumps recorded in those sections.
inline Physics physicsFor(Speed speed) {
    switch (speed) {
        case Speed::Slow: return {251.16, 9.416, 0.7633, true};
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

struct Cube {
    double x = 0.0;
    double y = 0.0;
    double vy = 0.0;
    bool onGround = true;
};

struct FrameInput {
    int substeps = kSubstepsPerFrame;
    int substepsBeforeLaunch = -1;  // -1: no jump starts in this frame
};

struct FrameResult {
    bool launched = false;
    bool landed = false;
    bool unsupported = false;       // a launch was asked for but the speed has no fitted jump
};

// One captured frame. A launch only takes effect while the cube is on the ground.
inline FrameResult advanceFrame(Cube& cube, const Physics& physics, double floorY,
                                const FrameInput& input) {
    FrameResult result;
    const double dx = physics.unitsPerSecond / kSubstepsPerSecond;
    for (int i = 0; i < input.substeps; ++i) {
        cube.x += dx;
        if (i == input.substepsBeforeLaunch && cube.onGround) {
            if (!physics.jumpFitted) {
                result.unsupported = true;
            } else {
                cube.vy = physics.launchVelocity;
                cube.onGround = false;
                result.launched = true;
            }
        }
        if (!cube.onGround) {
            cube.y += cube.vy / kSubstepsPerFrame;
            cube.vy -= physics.gravity / kSubstepsPerFrame;
            if (cube.y <= floorY) {
                cube.y = floorY;
                cube.vy = 0.0;
                cube.onGround = true;
                result.landed = true;
            }
        }
    }
    return result;
}

} // namespace geodan::core::trajectory
