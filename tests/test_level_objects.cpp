// Portable test for core/level_objects.hpp. Build:
// g++ -std=c++20 -Wall -Wextra -Werror -pthread -Icore -I. tests/test_level_objects.cpp
#include "level_objects.hpp"

#include <cassert>
#include <cstdio>

using namespace geodan::core::level;

static LevelObject solid(std::uint64_t index, double x0, double y0, double x1, double y1) {
    LevelObject o;
    o.index = index;
    o.type = 0;
    o.category = ObjectCategory::Solid;
    o.vertices = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
    return o;
}

static bool rejects(const std::string& text, const char* code) {
    std::string error;
    const auto parsed = parseLevelObjectsCsv(text, error);
    return !parsed && error.find(code) != std::string::npos;
}

int main() {
    const std::string head = std::string(kLevelObjectsHeader) + "\n";

    // Round trip, including values that need all their digits, a triangle and an unsupported row.
    {
        std::vector<LevelObject> objects;
        objects.push_back(solid(1, 0.0, 0.0, 30.0, 30.0));
        LevelObject spike;
        spike.index = 7; spike.type = 2; spike.category = ObjectCategory::Hazard;
        spike.vertices = {{105.25, 15.0}, {120.0000001, 45.5}, {134.75, 15.0}};
        objects.push_back(spike);
        LevelObject slope = solid(9, -30.5, -1e-7, 1e9, 2.5);
        slope.type = 25;
        objects.push_back(slope);
        LevelObject edge;
        edge.index = 12; edge.type = 25; edge.category = ObjectCategory::Solid;
        edge.status = "hazard_edge";            // not representable: kept, never dropped
        objects.push_back(edge);

        std::string error;
        const auto text = levelObjectsCsv(objects, error);
        assert(text && error.empty());
        const auto back = parseLevelObjectsCsv(*text, error);
        assert(back && error.empty());
        assert(*back == objects);               // exact, including the 1e-7 and 120.0000001
        assert(back->at(3).vertices.empty() && !back->at(3).ok());
        const auto again = levelObjectsCsv(*back, error);
        assert(again && *again == *text);       // the written form is stable
    }

    // Writer refuses what it cannot write faithfully.
    {
        std::string error;
        LevelObject bad = solid(1, 0, 0, 1, 1);
        bad.status = "Not OK";
        assert(!levelObjectsCsv({bad}, error) && error == "bad_status_token");
        LevelObject few = solid(1, 0, 0, 1, 1);
        few.vertices.resize(2);
        assert(!levelObjectsCsv({few}, error) && error == "ok_object_needs_3_vertices");
        LevelObject inf = solid(1, 0, 0, 1, 1);
        inf.vertices[2].x = 1.0 / 0.0;
        assert(!levelObjectsCsv({inf}, error) && error == "non_finite_vertex");
    }

    // Strict reader: each fault is named with its line number.
    assert(rejects("", "line 1: bad_header"));
    assert(rejects("index,type\n", "line 1: bad_header"));
    assert(rejects(head + "\n", "line 2: empty_line"));
    assert(rejects(head + "1,0,solid,ok,4\n", "wrong_column_count"));
    assert(rejects(head + "1,0,solid,ok,4,0 0 1 0 1 1 0 1,extra\n", "wrong_column_count"));
    assert(rejects(head + "0,0,solid,ok,4,0 0 1 0 1 1 0 1\n", "bad_index"));
    assert(rejects(head + "x,0,solid,ok,4,0 0 1 0 1 1 0 1\n", "bad_index"));
    assert(rejects(head + "1,0,solid,ok,4,0 0 1 0 1 1 0 1\n1,0,solid,ok,4,0 0 1 0 1 1 0 1\n", "line 3: index_not_increasing"));
    assert(rejects(head + "2,0,solid,ok,4,0 0 1 0 1 1 0 1\n1,0,solid,ok,4,0 0 1 0 1 1 0 1\n", "index_not_increasing"));
    assert(rejects(head + "1,q,solid,ok,4,0 0 1 0 1 1 0 1\n", "bad_type"));
    assert(rejects(head + "1,0,wall,ok,4,0 0 1 0 1 1 0 1\n", "bad_category"));
    assert(rejects(head + "1,0,solid,OK,4,0 0 1 0 1 1 0 1\n", "bad_status"));
    assert(rejects(head + "1,0,solid,ok,-1,\n", "bad_vertex_count"));
    assert(rejects(head + "1,0,solid,ok,5000,0 0\n", "bad_vertex_count"));
    assert(rejects(head + "1,0,solid,ok,4,0 0 1 0 1 1\n", "vertex_count_mismatch"));
    assert(rejects(head + "1,0,solid,ok,3,0 0 1 0 1 1 0 1\n", "vertex_count_mismatch"));
    assert(rejects(head + "1,0,solid,ok,3,0 0 1 0 1 nan\n", "bad_number"));
    assert(rejects(head + "1,0,solid,ok,3,0 0 1 0 1 inf\n", "bad_number"));
    assert(rejects(head + "1,0,solid,ok,3,0 0 1 0 1 1e999\n", "bad_number"));
    assert(rejects(head + "1,0,solid,ok,2,0 0 1 1\n", "ok_object_needs_3_vertices"));

    // A row that is not ok may carry no vertices; Windows line endings are accepted.
    {
        std::string error;
        const auto parsed = parseLevelObjectsCsv(
            "index,type,category,status,vertex_count,vertices\r\n3,25,solid,shape_failed,0,\r\n", error);
        assert(parsed && parsed->size() == 1 && !(*parsed)[0].ok() && (*parsed)[0].vertices.empty());
    }

    // Bounds and summary.
    {
        const auto b = boundsOf(solid(1, 10, 20, 40, 50));
        assert(b && b->minX == 10 && b->maxX == 40 && b->minY == 20 && b->maxY == 50);
        assert(!boundsOf(LevelObject{}));
        std::vector<LevelObject> objects = {solid(1, 0, 0, 30, 30), solid(2, 30, 0, 60, 30)};
        LevelObject spike; spike.index = 3; spike.type = 2; spike.category = ObjectCategory::Hazard;
        spike.vertices = {{0, 0}, {1, 0}, {0, 1}};
        objects.push_back(spike);
        LevelObject trig; trig.index = 4; trig.type = 20; trig.category = ObjectCategory::Modifier;
        trig.status = "shape_failed";
        objects.push_back(trig);
        const auto s = summarize(objects);
        assert(s.total == 4 && s.ok == 3 && s.unsupported == 1);
        assert(s.solids == 2 && s.hazards == 1 && s.modifiers == 1 && s.unclassified == 0);
    }

    std::puts("Level objects tests passed");
    return 0;
}
