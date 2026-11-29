// Portable test for core/trajectory_model.hpp (trajectory P1: free-air cube). Build:
// g++ -std=c++20 -Wall -Wextra -Werror -pthread -Icore -I. tests/test_trajectory_model.cpp
//
// The model is replayed against positions recorded in test level 2 (media-and-test-footage,
// sessions 1-4 and 6). The launch sub-step of each jump is the one free number per jump: it is
// stored in the fixture as found by a fit. Everything else is the model's own constants.
#include "trajectory_model.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <utility>
#include <vector>

using namespace geodan::core::trajectory;

#include "trajectory_fixtures.inc"

static double maxAbs(double a, double b) { return std::fabs(a - b); }

int main() {
    // 1. Every recorded jump: the whole recorded y trace within 0.02 px, and the recorded
    //    sub-step counts equal what substepsFromDx() reads from the recorded x.
    for (const auto& jump : kJumps) {
        const Physics physics = physicsFor(jump.speed);
        Cube cube{jump.x.front(), jump.startY, 0.0, true};
        double worstY = 0.0, worstX = 0.0;
        for (std::size_t f = 0; f < jump.y.size(); ++f) {
            const double dx = jump.x[f + 1] - jump.x[f];
            assert(substepsFromDx(dx, physics) == jump.substeps[f]);
            FrameInput in;
            in.substeps = jump.substeps[f];
            in.substepsBeforeLaunch = f == 0 ? jump.before : -1;
            const auto result = advanceFrame(cube, physics, jump.floorY, in);
            assert(!result.unsupported);
            assert(result.launched == (f == 0));
            worstY = std::fmax(worstY, maxAbs(cube.y, jump.y[f]));
            worstX = std::fmax(worstX, maxAbs(cube.x, jump.x[f + 1]));
        }
        std::printf("%-18s frames %2zu  worst y %.4f  worst x %.4f\n", jump.name, jump.y.size(), worstY, worstX);
        assert(worstY < 0.02);
        // states.csv prints x with 6 significant digits: 0.01 resolution from 1000, 0.1 from 10000.
        const double xResolution = std::pow(10.0, std::floor(std::log10(jump.x.back())) - 5.0);
        // The start x and each recorded x are each rounded, so allow two resolution steps.
        // The game adds to x in 32-bit floats, which drifts about 0.02 px over 14 frames near x = 8600.
        assert(worstX <= 2.0 * xResolution + 0.02);
    }

    // 2. A ground jump that is fully recorded lands exactly on the floor.
    {
        const auto& jump = kJumps.front();
        const Physics physics = physicsFor(jump.speed);
        Cube cube{0.0, jump.startY, 0.0, true};
        bool landed = false;
        for (std::size_t f = 0; f < jump.y.size(); ++f) {
            FrameInput in;
            in.substeps = jump.substeps[f];
            in.substepsBeforeLaunch = f == 0 ? jump.before : -1;
            landed = advanceFrame(cube, physics, jump.floorY, in).landed || landed;
        }
        assert(landed && cube.onGround && cube.y == jump.floorY && cube.vy == 0.0);
    }

    // 3. Flat run: 1x moves 5.193 per frame from the first moving frame (session 1).
    {
        const Physics physics = physicsFor(Speed::Normal);
        Cube cube{0.0, 105.0, 0.0, true};
        int frame = 0;
        for (const auto& [target, expectedX] : kFlatRun) {
            while (frame < target) { advanceFrame(cube, physics, 105.0, FrameInput{}); ++frame; }
            assert(maxAbs(cube.x, expectedX) < 0.02);
            assert(cube.y == 105.0 && cube.onGround);
        }
    }

    // 4. A jump requested while already airborne does nothing.
    {
        const Physics physics = physicsFor(Speed::Normal);
        Cube cube{0.0, 105.0, 0.0, true};
        FrameInput first; first.substepsBeforeLaunch = 0;
        advanceFrame(cube, physics, 105.0, first);
        const Cube before = cube;
        FrameInput again; again.substepsBeforeLaunch = 0;
        const auto result = advanceFrame(cube, physics, 105.0, again);
        assert(!result.launched);
        assert(cube.y != before.y);  // still flying along the same arc
        Cube reference = before;
        advanceFrame(reference, physics, 105.0, FrameInput{});
        assert(cube.y == reference.y && cube.vy == reference.vy);
    }

    // 5. Speeds without fitted jump constants refuse the launch instead of guessing.
    for (const Speed speed : {Speed::Double, Speed::Triple, Speed::Quadruple}) {
        const Physics physics = physicsFor(speed);
        assert(!physics.jumpFitted && physics.unitsPerSecond > 0.0);
        Cube cube{0.0, 105.0, 0.0, true};
        FrameInput in; in.substepsBeforeLaunch = 2;
        const auto result = advanceFrame(cube, physics, 105.0, in);
        assert(result.unsupported && !result.launched);
        assert(cube.y == 105.0 && cube.onGround);
    }

    // 6. A frame with fewer or more sub-steps moves x in proportion.
    {
        const Physics physics = physicsFor(Speed::Normal);
        for (const int n : {6, 8, 10}) {
            Cube cube{0.0, 105.0, 0.0, true};
            FrameInput in; in.substeps = n;
            advanceFrame(cube, physics, 105.0, in);
            assert(maxAbs(cube.x, 311.58 / 480.0 * n) < 1e-9);
            assert(substepsFromDx(cube.x, physics) == n);
        }
    }

    // 7. Speeds measured from the 0.7x/2x/3x/4x sections of session 6 (x step per 8 sub-steps).
    assert(maxAbs(physicsFor(Speed::Triple).unitsPerSecond / 60.0, 7.8) < 1e-9);
    assert(maxAbs(physicsFor(Speed::Quadruple).unitsPerSecond / 60.0, 9.6) < 1e-9);
    assert(maxAbs(physicsFor(Speed::Double).unitsPerSecond / 60.0, 6.457) < 1e-9);
    assert(maxAbs(physicsFor(Speed::Slow).unitsPerSecond / 60.0, 4.186) < 1e-9);

    std::puts("trajectory model: ok");
    return 0;
}
