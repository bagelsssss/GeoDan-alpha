// level_objects_cli: check a level_objects.csv dump and print what is in it.
// Build: g++ -std=c++20 -Wall -Wextra -Werror -pthread -Icore -I. cli/level_objects_cli.cpp -o level_objects_cli
// Usage: level_objects_cli <level_objects.csv | session folder>
// Exit 0 when the file parses, 1 when it does not, 2 on a usage or read error.
#include "level_objects.hpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

using namespace geodan::core::level;

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: level_objects_cli <level_objects.csv | session folder>\n");
        return 2;
    }
    std::filesystem::path path = argv[1];
    if (std::filesystem::is_directory(path)) path /= "level_objects.csv";
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        std::fprintf(stderr, "cannot open %s (sessions recorded before the dump have no level_objects.csv)\n",
                     path.string().c_str());
        return 2;
    }
    std::ostringstream text;
    text << in.rdbuf();

    std::string error;
    const auto objects = parseLevelObjectsCsv(text.str(), error);
    if (!objects) {
        std::fprintf(stderr, "%s: %s\n", path.string().c_str(), error.c_str());
        return 1;
    }

    const auto s = summarize(*objects);
    std::printf("%s\n", path.string().c_str());
    std::printf("objects %zu: ok %zu, unsupported %zu\n", s.total, s.ok, s.unsupported);
    std::printf("categories: hazard %zu, solid %zu, modifier %zu, unclassified %zu\n", s.hazards, s.solids,
                s.modifiers, s.unclassified);
    std::printf("hazard edges %zu, outer boxes %zu, inner boxes %zu\n", s.withEdge, s.withOuterBox,
                s.withInnerBox);

    // Why rows are unsupported.
    std::map<std::string, std::size_t> reasons;
    for (const auto& o : *objects)
        if (!o.ok()) ++reasons[o.status];
    for (const auto& [reason, count] : reasons) std::printf("  unsupported %s: %zu\n", reason.c_str(), count);

    // Block kinds present: object id, type, category, count. This is the list to compare
    // against what the level was built from.
    std::map<std::tuple<int, int, int>, std::size_t> kinds;
    for (const auto& o : *objects) ++kinds[{o.objectId, o.type, static_cast<int>(o.category)}];
    std::printf("kinds (object_id type category count):\n");
    for (const auto& [key, count] : kinds)
        std::printf("  %d %d %s %zu\n", std::get<0>(key), std::get<1>(key),
                    categoryName(static_cast<ObjectCategory>(std::get<2>(key))), count);

    // Extent of the level.
    bool any = false;
    Bounds all;
    for (const auto& o : *objects) {
        const auto b = boundsOf(o);
        if (!b) continue;
        if (!any) { all = *b; any = true; continue; }
        all.minX = std::min(all.minX, b->minX); all.minY = std::min(all.minY, b->minY);
        all.maxX = std::max(all.maxX, b->maxX); all.maxY = std::max(all.maxY, b->maxY);
    }
    if (any) std::printf("extent x %.1f..%.1f, y %.1f..%.1f\n", all.minX, all.maxX, all.minY, all.maxY);

    // Warnings: things the trajectory model will care about.
    std::size_t noBox = 0, wide = 0;
    for (const auto& o : *objects) {
        if (!o.ok()) continue;
        if (!o.outerBox || !o.innerBox) ++noBox;
        // A polygon sticking out of its outer rect by more than a unit means the two disagree.
        if (o.outerBox) {
            const auto b = boundsOf(o);
            const double slack = 1.0;
            if (b && (b->minX < o.outerBox->minX - slack || b->maxX > o.outerBox->maxX + slack ||
                      b->minY < o.outerBox->minY - slack || b->maxY > o.outerBox->maxY + slack))
                ++wide;
        }
    }
    if (noBox) std::printf("warning: %zu ok objects are missing an outer or inner box\n", noBox);
    if (wide) std::printf("warning: %zu objects have a polygon outside their outer box\n", wide);
    if (s.unsupported) std::printf("warning: %zu objects are unsupported; the simulator must not treat them as empty\n", s.unsupported);
    return 0;
}
