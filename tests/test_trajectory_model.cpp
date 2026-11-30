// Portable test for core/trajectory_model.hpp and core/trajectory_replay.hpp (trajectory P1:
// the cube over blocks). Run it from the repository root, or pass the fixture folder as the first
// argument. Build:
//   g++ -std=c++20 -Wall -Wextra -Werror -pthread -Icore -I. tests/test_trajectory_model.cpp
//
// Part 1 replays four recorded sessions of test level 2 (tests/data/p1, copied from
// media-and-test-footage). The launch sub-step of each press is the one fitted number; everything
// else is the model's own constants. Part 2 checks each rule on small made-up levels.
#include "trajectory_replay.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>

using namespace geodan::core::trajectory;

static std::string readFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) { std::fprintf(stderr, "cannot read %s (run from the repository root)\n", path.c_str()); std::exit(2); }
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

static ReplayResult replayFixture(const std::string& root, int session, Level* levelOut = nullptr) {
    const std::string dir = root + "/session" + std::to_string(session) + "/";
    const auto states = parseStates(readFile(dir + "states.csv"));
    const auto times = parseFrameTimes(readFile(dir + "frames.csv"));
    const auto inputs = parseInputs(readFile(dir + "inputs.csv"));
    std::string error;
    const auto objects = geodan::core::level::parseLevelObjectsCsv(readFile(dir + "level_objects.csv"), error);
    assert(states && times && inputs && objects);
    const Level level = levelFromObjects(*objects);
    assert(level.skipped == 0 && !level.blocks.empty());
    if (levelOut) *levelOut = level;
    return replaySession(*states, *times, *inputs, level);
}

static bool visited(const ReplayResult& r, Speed s) {
    for (const auto& f : r.frames) if (f.speed == s) return true;
    return false;
}

int main(int argc, char** argv) {
    const std::string root = argc > 1 ? argv[1] : "tests/data/p1";

    // 1a. Session 3 (steps, 1x): every jump, landing and walk-off, all 455 frames up to the death.
    {
        const auto r = replayFixture(root, 3);
        std::printf("session 3: %zu frames, worst y %.4f x %.4f, stop %s\n", r.frames.size(), r.worstY, r.worstX, r.stop.c_str());
        assert(r.stop == "end" && r.frames.size() == 455 && r.pressesFitted == 4);
        assert(r.worstY < 0.02 && r.worstX < 0.25);
    }
    // 1b. Session 4 (pit and platform, 1x): 292 frames, two jumps.
    {
        const auto r = replayFixture(root, 4);
        std::printf("session 4: %zu frames, worst y %.4f x %.4f, stop %s\n", r.frames.size(), r.worstY, r.worstX, r.stop.c_str());
        assert(r.stop == "end" && r.frames.size() == 292 && r.pressesFitted == 2);
        assert(r.worstY < 0.02 && r.worstX < 0.25);
    }
    // 1c. Session 6 (speed section): 1x, 2x, 3x, 4x, then 0.7x with two jumps, 572 frames. x is only
    //     recorded to 0.1 here (BUGLOG A32) so its tolerance is wider.
    {
        const auto r = replayFixture(root, 6);
        std::printf("session 6: %zu frames, worst y %.4f x %.4f, stop %s\n", r.frames.size(), r.worstY, r.worstX, r.stop.c_str());
        assert(r.stop == "end" && r.frames.size() == 572 && r.pressesFitted == 2);
        assert(r.worstY < 0.02 && r.worstX < 0.6);
        assert(visited(r, Speed::Normal) && visited(r, Speed::Double) && visited(r, Speed::Triple) &&
               visited(r, Speed::Quadruple) && visited(r, Speed::Slow));
    }
    // 1d. Session 2 (jump lab, long hold): the first jump and its landing replay exactly, then the
    //     held button meets the landing at frame 89 (the game jumps again; not modelled, BUGLOG A34).
    {
        const auto r = replayFixture(root, 2);
        std::printf("session 2: %zu frames, worst y %.4f x %.4f, stop %s at %d\n", r.frames.size(), r.worstY, r.worstX, r.stop.c_str(), r.stopFrame);
        assert(r.stop == "rejump" && r.stopFrame == 89 && r.frames.size() == 89);
        assert(r.worstY < 0.02 && r.worstX < 0.05);
    }

    // 2. Rules on small levels.
    const Physics one = physicsFor(Speed::Normal);
    const double dx = one.unitsPerSecond / kSubstepsPerSecond;
    {   // 2a. Flat ground: nothing happens but x.
        Level flat;
        Cube c{0.0, 105.0, 0.0, true, false, Speed::Normal};
        for (int i = 0; i < 10; ++i) advanceFrame(c, flat, FrameInput{});
        assert(c.y == 105.0 && c.onGround && std::fabs(c.x - 80.0 * dx) < 1e-9);
    }
    {   // 2b. A hitching frame (6 or 10 sub-steps) moves x in proportion.
        Level flat;
        for (const int n : {6, 8, 10}) {
            Cube c{0.0, 105.0, 0.0, true, false, Speed::Normal};
            FrameInput in; in.substeps = n;
            advanceFrame(c, flat, in);
            assert(std::fabs(c.x - dx * n) < 1e-9 && substepsFromDx(c.x, one) == n);
        }
    }
    {   // 2c. A jump on the ground lands exactly on the ground, one launch, no rejump.
        Level flat;
        Cube c{0.0, 105.0, 0.0, true, false, Speed::Normal};
        FrameInput press; press.pressAt = 3; press.releaseAt = 5;
        FrameResult first = advanceFrame(c, flat, press);
        assert(first.launched && !c.onGround);
        bool landed = false, rejump = false;
        for (int i = 0; i < 40 && !landed; ++i) {
            const FrameResult r = advanceFrame(c, flat, FrameInput{});
            landed = r.landed; rejump = rejump || r.rejump;
        }
        assert(landed && !rejump && c.onGround && c.y == 105.0 && c.vy == 0.0);
    }
    {   // 2d. Landing on a block top, then walking off its right edge starts a fall at the right chunk.
        Level level;
        level.blocks.push_back({100.0, 90.0, 130.0, 120.0});   // top 120: the cube stands at y 135
        Cube c{140.0, 135.0, 0.0, true, false, Speed::Normal};   // cube spans 125..155, over the block
        // Edge: the cube leaves when its left edge (x - 15) reaches 130, i.e. x = 145.
        int frames = 0;
        while (c.onGround && frames < 20) { advanceFrame(c, level, FrameInput{}); ++frames; }
        assert(!c.onGround && c.x > 145.0 - 2.0 && c.x < 145.0 + 2.0 * dx + 8.0 * dx);
        assert(c.y < 135.0 && c.vy < 0.0);
    }
    {   // 2e. A jump onto a 1-block step lands on its top and stays.
        Level level;
        level.blocks.push_back({60.0, 90.0, 400.0, 120.0});
        Cube c{0.0, 105.0, 0.0, true, false, Speed::Normal};
        FrameInput press; press.pressAt = 0; press.releaseAt = 1;
        advanceFrame(c, level, press);
        bool onTop = false;
        for (int i = 0; i < 60; ++i) { advanceFrame(c, level, FrameInput{}); if (c.onGround && c.y == 135.0) { onTop = true; break; } }
        assert(onTop);
    }
    {   // 2f. A speed portal changes the speed when the cube's centre passes it.
        Level level;
        level.portals.push_back({50.0, Speed::Double});
        Cube c{0.0, 105.0, 0.0, true, false, Speed::Normal};
        bool sawDouble = false;
        for (int i = 0; i < 40; ++i) { advanceFrame(c, level, FrameInput{}); if (c.speed == Speed::Double) sawDouble = true; }
        assert(sawDouble && c.x > 50.0);
    }
    {   // 2g. 2x, 3x and 4x have no fitted jump: the launch is refused and the cube stays on the ground.
        Level flat;
        for (const Speed s : {Speed::Double, Speed::Triple, Speed::Quadruple}) {
            assert(!physicsFor(s).jumpFitted && physicsFor(s).unitsPerSecond > 0.0);
            Cube c{0.0, 105.0, 0.0, true, false, s};
            FrameInput in; in.pressAt = 2;
            const FrameResult r = advanceFrame(c, flat, in);
            assert(r.unsupported && !r.launched && c.onGround && c.y == 105.0);
        }
    }
    {   // 2h. Landing with the button still down is flagged, not guessed.
        Level flat;
        Cube c{0.0, 105.0, 0.0, true, false, Speed::Normal};
        FrameInput press; press.pressAt = 0;
        advanceFrame(c, flat, press);
        bool rejump = false;
        for (int i = 0; i < 60 && !rejump; ++i) rejump = advanceFrame(c, flat, FrameInput{}).rejump;
        assert(rejump && c.onGround);
    }
    {   // 2i. Level loading: axis-aligned solids become blocks, speed portals are found, others are skipped.
        std::vector<geodan::core::level::LevelObject> objects;
        geodan::core::level::LevelObject block;
        block.objectId = 1; block.category = geodan::core::level::ObjectCategory::Solid;
        block.vertices = {{0, 60}, {30, 60}, {30, 90}, {0, 90}};
        objects.push_back(block);
        geodan::core::level::LevelObject slanted = block;
        slanted.vertices = {{0, 60}, {30, 90}, {0, 90}, {10, 60}};
        slanted.vertices[1] = {31, 91};
        objects.push_back(slanted);
        geodan::core::level::LevelObject portal;
        portal.objectId = 203; portal.category = geodan::core::level::ObjectCategory::Modifier;
        portal.vertices = {{300, 120}, {330, 120}, {330, 150}, {300, 150}};
        objects.push_back(portal);
        geodan::core::level::LevelObject notPortal = portal;
        notPortal.objectId = 31;
        objects.push_back(notPortal);
        const Level level = levelFromObjects(objects);
        assert(level.blocks.size() == 1 && level.skipped == 1);
        assert(level.portals.size() == 1 && level.portals[0].speed == Speed::Triple && level.portals[0].x == 315.0);
    }

    std::puts("trajectory model: ok");
    return 0;
}
