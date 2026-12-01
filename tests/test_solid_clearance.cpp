// Portable test for core/solid_clearance.hpp (BUGLOG A27). Build:
// g++ -std=c++20 -Wall -Wextra -Werror -pthread -Icore -I. tests/test_solid_clearance.cpp
#include "solid_clearance.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>

using namespace geodan::core;

static level::LevelObject block(std::uint64_t index, double x0, double y0, double x1, double y1,
                                level::ObjectCategory category = level::ObjectCategory::Solid, const char* status = "ok") {
    level::LevelObject o;
    o.index = index;
    o.objectId = 1;
    o.category = category;
    o.status = status;
    o.vertices = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
    o.outerBox = level::Box{x0, y0, x1, y1};
    return o;
}

static bool near(double a, double b, double eps = 1e-9) { return std::fabs(a - b) <= eps; }

int main() {
    // collectSolids keeps only solid, ok objects that have an outer box.
    {
        std::vector<level::LevelObject> objects;
        objects.push_back(block(1, 0, 0, 30, 30));
        objects.push_back(block(2, 0, 0, 30, 30, level::ObjectCategory::Hazard));
        objects.push_back(block(3, 0, 0, 30, 30, level::ObjectCategory::Modifier));
        objects.push_back(block(4, 0, 0, 30, 30, level::ObjectCategory::Solid, "unsupported"));
        auto noBox = block(5, 0, 0, 30, 30);
        noBox.outerBox.reset();
        objects.push_back(noBox);
        const auto s = solids::collectSolids(objects);
        assert(s.size() == 1 && near(s[0].maxX, 30.0));
    }

    // fitPixelsPerUnit: median of pixels / units, bad pairs skipped, nothing usable gives nullopt.
    {
        assert(!solids::fitPixelsPerUnit({}));
        assert(!solids::fitPixelsPerUnit({{0.0, 30.0}, {10.0, 0.0}, {-5.0, 30.0}, {10.0, 0.25}}));
        const auto exact = solids::fitPixelsPerUnit({{50.625, 30.0}, {50.625, 30.0}, {50.625, 30.0}});
        assert(exact && near(*exact, 1.6875));
        // One outlier does not move the median.
        const auto robust = solids::fitPixelsPerUnit({{50.625, 30.0}, {50.625, 30.0}, {999.0, 30.0}});
        assert(robust && near(*robust, 1.6875));
        assert(!solids::fitPixelsPerUnit({{std::nan(""), 30.0}}));
    }

    // rectGap: touching and overlapping are 0, apart on one axis is that distance, diagonal is Euclidean.
    {
        const solids::Solid s{100, 0, 130, 30};
        assert(near(solids::rectGap(0, 0, 40, 40, s), 60.0));
        assert(near(solids::rectGap(0, 0, 100, 30, s), 0.0));
        assert(near(solids::rectGap(90, 10, 110, 20, s), 0.0));
        assert(near(solids::rectGap(0, 40, 100 - 30, 70, s), std::hypot(30.0, 10.0)));
    }

    // isSupport, normal gravity: a floor under the player's box is a support, a wall or ceiling is not.
    {
        const solids::Pose p{200, 100, false, true};   // box centre y 100, half height 7.5: bottom at 92.5
        assert(solids::isSupport({0, 0, 400, 92.5}, p, 7.5));          // top flush with the player's bottom
        assert(solids::isSupport({0, 0, 400, 93.0}, p, 7.5));          // within the 0.5 rounding allowance
        assert(solids::isSupport({0, -30, 400, 60}, p, 7.5));          // well below
        assert(!solids::isSupport({210, 80, 240, 110}, p, 7.5));       // a wall ahead
        assert(!solids::isSupport({0, 110, 400, 140}, p, 7.5));        // a ceiling
        assert(!solids::isSupport({0, 0, 400, 95.0}, p, 7.5));         // top 2.5 units above the bottom: a step the box overlaps
    }

    // isSupport, flipped gravity: mirrored. The ceiling the player stands under is the support.
    {
        const solids::Pose p{200, 100, true, true};   // top of the box at 107.5
        assert(solids::isSupport({0, 107.5, 400, 140}, p, 7.5));
        assert(solids::isSupport({0, 130, 400, 160}, p, 7.5));
        assert(!solids::isSupport({0, 60, 400, 92.0}, p, 7.5));        // a floor is a threat when flipped
        assert(!solids::isSupport({210, 80, 240, 110}, p, 7.5));
    }

    // nearestThreatGap.
    {
        const solids::Pose p{200, 100, false, true};
        const std::vector<solids::Solid> world = {
            {0, 0, 1000, 92.5},        // the floor: ignored
            {260, 80, 290, 140},       // a wall 52.5 units ahead of the box's right edge (207.5)
            {200, 130, 230, 160},      // a block above, 22.5 units over the box's top (107.5)
        };
        const auto g = solids::nearestThreatGap(world, p, 7.5, 7.5);
        assert(g && near(*g, 22.5));

        // Only the floor: no threat at all, not a zero.
        assert(!solids::nearestThreatGap({{0, 0, 1000, 92.5}}, p, 7.5, 7.5));
        // Nothing: no threat.
        assert(!solids::nearestThreatGap({}, p, 7.5, 7.5));
        // A solid beyond the range is not a threat.
        assert(!solids::nearestThreatGap({{900, 80, 930, 140}}, p, 7.5, 7.5, 400.0));
        // Inside a solid (overlap) the gap is 0.
        const auto inside = solids::nearestThreatGap({{195, 95, 205, 105}}, p, 7.5, 7.5);
        assert(inside && near(*inside, 0.0));
        // Flipped gravity: the same world, the floor is now the threat and the ceiling above is not a threat.
        const solids::Pose flipped{200, 100, true, true};
        const auto f = solids::nearestThreatGap({{0, 0, 1000, 92.5}, {200, 130, 230, 160}}, flipped, 7.5, 7.5);
        assert(f && near(*f, 0.0));   // the floor's top is flush with the box's bottom
        // An invalid pose or box size measures nothing.
        assert(!solids::nearestThreatGap(world, solids::Pose{}, 7.5, 7.5));
        assert(!solids::nearestThreatGap(world, p, 0.0, 7.5));
    }

    std::puts("Solid clearance tests passed");
    return 0;
}
