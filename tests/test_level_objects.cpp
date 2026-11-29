// Portable test for core/level_objects.hpp. Build:
// g++ -std=c++20 -Wall -Wextra -Werror -pthread -Icore -I. tests/test_level_objects.cpp
#include "level_objects.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>

using namespace geodan::core::level;

static LevelObject solid(std::uint64_t index, double x0, double y0, double x1, double y1) {
    LevelObject o;
    o.index = index;
    o.objectId = 1;
    o.type = 0;
    o.category = ObjectCategory::Solid;
    o.vertices = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
    o.outerBox = Box{x0, y0, x1, y1};
    const double m = std::fmin(9.0, std::fmin(x1 - x0, y1 - y0) / 4.0);
    o.innerBox = Box{x0 + m, y0 + m, x1 - m, y1 - m};
    return o;
}

static bool rejects(const std::string& text, const char* code) {
    std::string error;
    const auto parsed = parseLevelObjectsCsv(text, error);
    return !parsed && error.find(code) != std::string::npos;
}

int main() {
    const std::string head = std::string(kLevelObjectsHeader) + "\n";
    // A valid row to break one field at a time: 10 fields.
    const std::string good = "1,1,0,solid,ok,4,0 0 1 0 1 1 0 1,,0 0 1 1,0 0 1 1";

    // Round trip, including values that need all their digits, a triangle, a hazardous slope with
    // its edge, a row with no boxes, and an unsupported row.
    {
        std::vector<LevelObject> objects;
        objects.push_back(solid(1, 0.0, 0.0, 30.0, 30.0));
        LevelObject spike;
        spike.index = 7; spike.objectId = 8; spike.type = 2; spike.category = ObjectCategory::Hazard;
        spike.vertices = {{105.25, 15.0}, {120.0000001, 45.5}, {134.75, 15.0}};
        spike.outerBox = Box{105.25, 15.0, 134.75, 45.5};
        objects.push_back(spike);                  // no inner box: it is optional
        LevelObject slope = solid(9, -30.5, -1e-7, 1e9, 2.5);
        slope.objectId = 289; slope.type = 25;
        slope.innerBox = Box{-20.5, -1e-7, 1e9 - 9, 2.5};
        slope.edge = Edge{{-30.5, 2.5}, {1e9, -1e-7}};
        objects.push_back(slope);
        LevelObject saw;
        saw.index = 11; saw.objectId = 1705; saw.type = 4; saw.category = ObjectCategory::Hazard;
        saw.vertices = {{0, 0}, {1, 0}, {1, 1}};   // no boxes at all
        objects.push_back(saw);
        LevelObject failed;
        failed.index = 12; failed.objectId = 5; failed.type = 25; failed.category = ObjectCategory::Solid;
        failed.status = "shape_failed";            // not representable: kept, never dropped
        objects.push_back(failed);

        std::string error;
        const auto text = levelObjectsCsv(objects, error);
        assert(text && error.empty());
        const auto back = parseLevelObjectsCsv(*text, error);
        assert(back && error.empty());
        assert(*back == objects);                  // exact, including the 1e-7 and 120.0000001
        assert(back->at(1).objectId == 8 && !back->at(1).innerBox && back->at(1).outerBox);
        assert(back->at(2).edge && back->at(2).edge->b.x == 1e9);
        assert(!back->at(3).outerBox && !back->at(3).innerBox && !back->at(3).edge);
        assert(back->at(4).vertices.empty() && !back->at(4).ok());
        const auto again = levelObjectsCsv(*back, error);
        assert(again && *again == *text);          // the written form is stable
    }

    // The valid sample row parses; everything below breaks exactly one thing in it.
    {
        std::string error;
        const auto parsed = parseLevelObjectsCsv(head + good + "\n", error);
        assert(parsed && parsed->size() == 1 && parsed->at(0).outerBox && !parsed->at(0).edge);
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
        LevelObject boxInf = solid(1, 0, 0, 1, 1);
        boxInf.outerBox->maxX = 1.0 / 0.0;
        assert(!levelObjectsCsv({boxInf}, error) && error == "non_finite_box");
        LevelObject inverted = solid(1, 0, 0, 1, 1);
        inverted.innerBox = Box{5, 0, 1, 1};
        assert(!levelObjectsCsv({inverted}, error) && error == "inverted_box");
        LevelObject edgeNan = solid(1, 0, 0, 1, 1);
        edgeNan.edge = Edge{{0, 0}, {0.0 / 0.0, 1}};
        assert(!levelObjectsCsv({edgeNan}, error) && error == "non_finite_edge");
    }

    // Strict reader: each fault is named with its line number.
    assert(rejects("", "line 1: bad_header"));
    assert(rejects("index,type\n", "line 1: bad_header"));
    assert(rejects("index,type,category,status,vertex_count,vertices\n", "line 1: bad_header")); // the old format
    assert(rejects(head + "\n", "line 2: empty_line"));
    assert(rejects(head + "1,1,0,solid,ok,4\n", "wrong_column_count"));
    assert(rejects(head + good + ",extra\n", "wrong_column_count"));
    assert(rejects(head + "0,1,0,solid,ok,4,0 0 1 0 1 1 0 1,,,\n", "bad_index"));
    assert(rejects(head + "x,1,0,solid,ok,4,0 0 1 0 1 1 0 1,,,\n", "bad_index"));
    assert(rejects(head + good + "\n" + good + "\n", "line 3: index_not_increasing"));
    assert(rejects(head + "2,1,0,solid,ok,4,0 0 1 0 1 1 0 1,,,\n1,1,0,solid,ok,4,0 0 1 0 1 1 0 1,,,\n", "index_not_increasing"));
    assert(rejects(head + "1,x,0,solid,ok,4,0 0 1 0 1 1 0 1,,,\n", "bad_object_id"));
    assert(rejects(head + "1,1,q,solid,ok,4,0 0 1 0 1 1 0 1,,,\n", "bad_type"));
    assert(rejects(head + "1,1,0,wall,ok,4,0 0 1 0 1 1 0 1,,,\n", "bad_category"));
    assert(rejects(head + "1,1,0,solid,OK,4,0 0 1 0 1 1 0 1,,,\n", "bad_status"));
    assert(rejects(head + "1,1,0,solid,ok,-1,,,,\n", "bad_vertex_count"));
    assert(rejects(head + "1,1,0,solid,ok,5000,0 0,,,\n", "bad_vertex_count"));
    assert(rejects(head + "1,1,0,solid,ok,4,0 0 1 0 1 1,,,\n", "vertex_count_mismatch"));
    assert(rejects(head + "1,1,0,solid,ok,3,0 0 1 0 1 1 0 1,,,\n", "vertex_count_mismatch"));
    assert(rejects(head + "1,1,0,solid,ok,3,0 0 1 0 1 nan,,,\n", "bad_number"));
    assert(rejects(head + "1,1,0,solid,ok,3,0 0 1 0 1 inf,,,\n", "bad_number"));
    assert(rejects(head + "1,1,0,solid,ok,3,0 0 1 0 1 1e999,,,\n", "bad_number"));
    assert(rejects(head + "1,1,0,solid,ok,2,0 0 1 1,,,\n", "ok_object_needs_3_vertices"));
    // The new fields.
    assert(rejects(head + "1,1,0,solid,ok,3,0 0 1 0 1 1,0 0 1,,\n", "bad_edge"));
    assert(rejects(head + "1,1,0,solid,ok,3,0 0 1 0 1 1,0 0 1 1 5,,\n", "bad_edge"));
    assert(rejects(head + "1,1,0,solid,ok,3,0 0 1 0 1 1,0 0 1 q,,\n", "bad_number"));
    assert(rejects(head + "1,1,0,solid,ok,3,0 0 1 0 1 1,,0 0 1,\n", "bad_outer_box"));
    assert(rejects(head + "1,1,0,solid,ok,3,0 0 1 0 1 1,,5 0 1 1,\n", "bad_outer_box"));  // minX > maxX
    assert(rejects(head + "1,1,0,solid,ok,3,0 0 1 0 1 1,,,0 5 1 1\n", "bad_inner_box"));  // minY > maxY
    assert(rejects(head + "1,1,0,solid,ok,3,0 0 1 0 1 1,,,0 0 1\n", "bad_inner_box"));

    // A row that is not ok may carry no vertices; Windows line endings are accepted.
    {
        std::string error;
        const auto parsed = parseLevelObjectsCsv(
            std::string(kLevelObjectsHeader) + "\r\n3,5,25,solid,shape_failed,0,,,,\r\n", error);
        assert(parsed && parsed->size() == 1 && !(*parsed)[0].ok() && (*parsed)[0].vertices.empty());
        assert((*parsed)[0].objectId == 5);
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
        objects.back().edge = Edge{{0, 0}, {1, 1}};   // spike carries an edge
        objects.push_back(trig);
        const auto s = summarize(objects);
        assert(s.total == 4 && s.ok == 3 && s.unsupported == 1);
        assert(s.solids == 2 && s.hazards == 1 && s.modifiers == 1 && s.unclassified == 0);
        assert(s.withEdge == 1 && s.withOuterBox == 2 && s.withInnerBox == 2);
    }

    std::puts("Level objects tests passed");
    return 0;
}
