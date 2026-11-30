// Portable test for core/trajectory_log.hpp. Build:
// g++ -std=c++20 -Wall -Wextra -Werror -pthread -Icore -I. tests/test_trajectory_log.cpp
#include "trajectory_log.hpp"

#include <cassert>
#include <cstdio>

using namespace geodan::core::trajlog;

static Path pathOf(int count, bool died, Branch branch = Branch::Held, int player = 1) {
    Path p;
    p.player = player;
    p.branch = branch;
    p.start = {100.0, 105.0};
    p.stepSeconds = 1.0 / 240.0;
    for (int i = 1; i <= count; ++i) p.positions.push_back({100.0 + i * 1.5, 105.0 + i * 0.25});
    p.died = died;
    return p;
}

static bool rejects(const std::string& text, const char* code) {
    std::string error;
    const auto parsed = parseTrajectoryCsv(text, error);
    return !parsed && error.find(code) != std::string::npos;
}

int main() {
    const std::string head = std::string(kHeader) + "\n";

    // Thinning. 10 steps, stride 4: steps 4, 8 and the last (10).
    {
        const auto rows = sampleRows(7, pathOf(10, false), 4);
        assert(rows.size() == 3);
        assert(rows[0].step == 4 && rows[1].step == 8 && rows[2].step == 10);
        assert(rows[0].position == (Point{106.0, 106.0}));            // positions[3]
        assert(rows[2].position == (Point{115.0, 107.5}));            // positions[9]
        assert(rows[2].status == Status::Ok && rows[0].sequence == 7);
        assert(rows[0].stepSeconds == 1.0 / 240.0);                    // dt travels with every row
    }
    // A length that stride divides: the last step is written once, not twice.
    {
        const auto rows = sampleRows(1, pathOf(8, false), 4);
        assert(rows.size() == 2 && rows[0].step == 4 && rows[1].step == 8);
        const auto one = sampleRows(1, pathOf(8, false), 1);
        assert(one.size() == 8);
        assert(sampleRows(1, pathOf(8, false), 0).size() == 8);       // stride 0 is read as 1
    }
    // A death ends on its exact step, at the last position reached, whatever the stride.
    {
        const auto rows = sampleRows(2, pathOf(10, true), 4);
        assert(rows.size() == 3 && rows[2].step == 10 && rows[2].status == Status::Dead);
        assert(rows[2].position == (Point{115.0, 107.5}));
        assert(rows[0].status == Status::Ok && rows[1].status == Status::Ok);
        const auto onStride = sampleRows(2, pathOf(8, true), 4);      // death lands on a stride step
        assert(onStride.size() == 2 && onStride[1].step == 8 && onStride[1].status == Status::Dead);
        // Dead on the very first step: one row at step 0, at the start position.
        const auto first = sampleRows(2, pathOf(0, true), 4);
        assert(first.size() == 1 && first[0].step == 0 && first[0].status == Status::Dead);
        assert(first[0].position == (Point{100.0, 105.0}));
    }
    // Nothing to write for an empty path that survived.
    assert(sampleRows(3, pathOf(0, false), 4).empty());

    // Round trip, with both branches, both players, a death, and awkward digits.
    {
        std::vector<Row> rows;
        for (auto r : sampleRows(5, pathOf(10, false, Branch::Held), 4)) rows.push_back(r);
        for (auto r : sampleRows(5, pathOf(6, true, Branch::Released), 4)) rows.push_back(r);
        for (auto r : sampleRows(5, pathOf(4, false, Branch::Held, 2), 4)) rows.push_back(r);
        Row odd;
        odd.sequence = 6; odd.player = 1; odd.branch = Branch::Held; odd.step = 4;
        odd.stepSeconds = 0.0041666666666666666;
        odd.position = {12823.2000001, -1e-7};
        rows.push_back(odd);
        std::string error;
        const auto text = trajectoryCsv(rows, error);
        assert(text && error.empty());
        const auto back = parseTrajectoryCsv(*text, error);
        assert(back && error.empty() && *back == rows);               // exact, digits included
        const auto again = trajectoryCsv(*back, error);
        assert(again && *again == *text);
        const auto out = outcomes(*back);
        assert(out.size() == 4);
        assert(out[0].branch == Branch::Held && !out[0].died && out[0].lastStep == 10);
        assert(out[1].branch == Branch::Released && out[1].died && out[1].lastStep == 6);
        assert(out[2].player == 2 && out[2].lastStep == 4);
        assert(out[3].sequence == 6);
    }

    // Header only is a valid, empty file.
    {
        std::string error;
        const auto parsed = parseTrajectoryCsv(head, error);
        assert(parsed && parsed->empty());
    }

    // Writer refuses what it cannot write faithfully.
    {
        std::string error;
        Row r;
        r.step = 1;
        r.player = 3;
        assert(!trajectoryCsv({r}, error) && error == "bad_player");
        r.player = 1;
        r.position.x = 1.0 / 0.0;
        assert(!trajectoryCsv({r}, error) && error == "non_finite_position");
        r.position.x = 0.0;
        r.stepSeconds = 0.0;
        assert(!trajectoryCsv({r}, error) && error == "bad_step_seconds");
        r.stepSeconds = 0.004;
        r.step = 0;                                                    // step 0 is only a death
        assert(!trajectoryCsv({r}, error) && error == "step_zero_not_dead");
        r.status = Status::Dead;
        assert(trajectoryCsv({r}, error));
    }

    // Strict reader. Every row is: sequence,player,branch,step,dt,x,y,status.
    assert(rejects("", "line 1: bad_header"));
    assert(rejects("sequence,player\n", "line 1: bad_header"));
    assert(rejects("sequence,player,branch,step,x,y,status\n", "line 1: bad_header"));   // before dt existed
    assert(rejects(head + "\n", "line 2: empty_line"));
    assert(rejects(head + "1,1,held,4,0.004,1,2\n", "wrong_column_count"));
    assert(rejects(head + "1,1,held,4,0.004,1,2,ok,extra\n", "wrong_column_count"));
    assert(rejects(head + "x,1,held,4,0.004,1,2,ok\n", "bad_sequence"));
    assert(rejects(head + "1,0,held,4,0.004,1,2,ok\n", "bad_player"));
    assert(rejects(head + "1,3,held,4,0.004,1,2,ok\n", "bad_player"));
    assert(rejects(head + "1,1,up,4,0.004,1,2,ok\n", "bad_branch"));
    assert(rejects(head + "1,1,held,-4,0.004,1,2,ok\n", "bad_step"));
    assert(rejects(head + "1,1,held,4,0,1,2,ok\n", "bad_step_seconds"));
    assert(rejects(head + "1,1,held,4,-0.004,1,2,ok\n", "bad_step_seconds"));
    assert(rejects(head + "1,1,held,4,inf,1,2,ok\n", "bad_step_seconds"));
    assert(rejects(head + "1,1,held,4,,1,2,ok\n", "bad_step_seconds"));
    assert(rejects(head + "1,1,held,4,0.004,nan,2,ok\n", "bad_number"));
    assert(rejects(head + "1,1,held,4,0.004,1,1e999,ok\n", "bad_number"));
    assert(rejects(head + "1,1,held,4,0.004,1,2,alive\n", "bad_status"));
    assert(rejects(head + "1,1,held,0,0.004,1,2,ok\n", "step_zero_not_dead"));
    assert(rejects(head + "2,1,held,4,0.004,1,2,ok\n1,1,held,4,0.004,1,2,ok\n", "line 3: sequence_decreasing"));
    assert(rejects(head + "1,1,held,4,0.004,1,2,ok\n1,1,held,4,0.004,1,2,ok\n", "line 3: step_not_increasing"));
    assert(rejects(head + "1,1,held,8,0.004,1,2,ok\n1,1,held,4,0.004,1,2,ok\n", "step_not_increasing"));
    assert(rejects(head + "1,1,held,4,0.004,1,2,dead\n1,1,held,8,0.004,1,2,ok\n", "line 3: row_after_dead"));
    assert(rejects(head + "1,1,held,4,0.004,1,2,ok\n1,1,held,8,0.005,1,2,ok\n", "line 3: step_seconds_changed"));
    // Different paths may reuse a step or differ in dt, and a death in one does not end another.
    {
        std::string error;
        const auto ok = parseTrajectoryCsv(
            head + "1,1,held,4,0.004,1,2,dead\n1,1,released,4,0.004,1,2,ok\n1,2,held,4,0.004,1,2,ok\n2,1,held,4,0.005,1,2,ok\n", error);
        assert(ok && ok->size() == 4);
    }
    // Windows line endings are accepted.
    {
        std::string error;
        const auto ok = parseTrajectoryCsv(std::string(kHeader) + "\r\n1,1,held,4,0.004,1,2,ok\r\n", error);
        assert(ok && ok->size() == 1);
    }

    std::puts("Trajectory log tests passed");
    return 0;
}
