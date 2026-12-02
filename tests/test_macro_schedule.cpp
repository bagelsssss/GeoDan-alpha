// Portable test for the macro bot input schedule. Build:
// g++ -std=c++20 -Wall -Wextra -Werror -pthread -Icore -I. tests/test_macro_schedule.cpp
#include "macro_schedule.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>

using namespace geodan::core::macro;
using geodan::core::input_session::InputRecord;

static InputRecord rec(double ms, bool down, bool p1 = true, int button = 1) {
    InputRecord r;
    r.timeNs = static_cast<std::uint64_t>(ms * 1e6);
    r.down = down;
    r.button = button;
    r.player1 = p1;
    return r;
}

static Schedule build(const std::vector<InputRecord>& in, std::uint64_t origin = 0, BuildReport* rep = nullptr) {
    Schedule s;
    BuildReport local;
    std::string err;
    const bool ok = fromInputs(in, origin, kDefaultTickRate, s, rep ? *rep : local, err);
    assert(ok);
    return s;
}

static bool fails(const std::vector<InputRecord>& in, const char* code, std::uint64_t origin = 0) {
    Schedule s;
    BuildReport rep;
    std::string err;
    return !fromInputs(in, origin, kDefaultTickRate, s, rep, err) && err == code;
}

int main() {
    // Basic conversion at 240 Hz: 100 ms -> tick 24, 150 ms -> tick 36.
    {
        BuildReport rep;
        auto s = build({rec(100, true), rec(150, false)}, 0, &rep);
        assert(s.events.size() == 2 && s.events[0].tick == 24 && s.events[0].down && s.events[1].tick == 36 && !s.events[1].down);
        assert(rep.maxQuantizationSeconds < 1e-9);
        std::string err;
        assert(validate(s, err));
    }

    // Origin shifts ticks; quantization error is at most half a tick (2.08 ms).
    {
        BuildReport rep;
        auto s = build({rec(1001.0, true), rec(1052.0, false)}, 1000000000ull, &rep);
        assert(s.events[0].tick == 0 && s.events[1].tick == 12);   // 52 ms = 12.48 ticks
        assert(rep.maxQuantizationSeconds <= 0.5 / 240.0 + 1e-12);
    }

    // A leading release (button held before recording) is dropped and counted.
    {
        BuildReport rep;
        auto s = build({rec(7, false), rec(100, true), rec(200, false)}, 0, &rep);
        assert(rep.droppedLeadingReleases == 1 && s.events.size() == 2 && s.events[0].down);
    }

    // A hold shorter than one tick: the release moves one tick after the press.
    {
        BuildReport rep;
        auto s = build({rec(100, true), rec(101, false)}, 0, &rep);
        assert(rep.bumpedReleases == 1 && s.events[1].tick == s.events[0].tick + 1);
    }

    // Errors.
    assert(fails({rec(50, true)}, "event_before_origin", 100000000ull));
    assert(fails({rec(100, true), rec(200, true)}, "press_while_down"));
    assert(fails({rec(100, true), rec(200, false), rec(300, false)}, "release_while_up"));
    {
        Schedule s;
        BuildReport rep;
        std::string err;
        assert(!fromInputs({}, 0, 0.0, s, rep, err) && err == "tick_rate_invalid");
        assert(fromInputs({}, 0, 240.0, s, rep, err) && s.events.empty());
    }

    // Two players hold at the same time without conflict; a press and the next release/press at one tick: release first.
    {
        auto s = build({rec(100, true, true), rec(110, true, false), rec(200, false, true), rec(210, false, false)});
        std::string err;
        assert(validate(s, err) && s.events.size() == 4);
        auto t = build({rec(100, true), rec(200, false), rec(200.5, true), rec(300, false)});
        assert(t.events[1].tick == t.events[2].tick && !t.events[1].down && t.events[2].down);
        // The unordered input is sorted before building.
        auto u = build({rec(200, false), rec(100, true)});
        assert(u.events[0].down && u.events[0].tick == 24);
    }

    // CSV round trip and errors.
    {
        auto s = build({rec(100, true), rec(150, false), rec(400, true, false), rec(450, false, false)});
        std::string text = toCsv(s), err;
        Schedule back;
        assert(fromCsv(text, back, err) && back.tickRate == s.tickRate && back.events == s.events);
        assert(!fromCsv("tick,down\n", back, err) && err == "schedule_rate_line_invalid");
        assert(!fromCsv("tick_rate,abc\ntick,down,button,player1\n", back, err) && err == "schedule_rate_invalid");
        assert(!fromCsv("tick_rate,240\nwrong\n", back, err) && err == "schedule_header_invalid");
        assert(!fromCsv("tick_rate,240\ntick,down,button,player1\n5,1,1\n", back, err) && err == "schedule_row_invalid");
        assert(!fromCsv("tick_rate,240\ntick,down,button,player1\n5,1,1,1\n6,1,1,1\n", back, err) && err == "press_while_down");
        assert(!fromCsv("tick_rate,240\ntick,down,button,player1\n9,1,1,1\n5,0,1,1\n", back, err) && err == "schedule_not_sorted");
    }

    // Cursor: events come out once, in order; a skipped step delivers late, never lost.
    {
        auto s = build({rec(100, true), rec(150, false), rec(400, true), rec(450, false)});   // ticks 24, 36, 96, 108
        Cursor c(s);
        assert(c.due(23).empty() && c.remaining() == 4);
        auto a = c.due(24);
        assert(a.size() == 1 && a[0].tick == 24);
        assert(c.due(24).empty());
        auto b = c.due(100);   // steps 36 and 96 were skipped
        assert(b.size() == 2 && b[0].tick == 36 && b[1].tick == 96);
        assert(!c.done());
        assert(c.due(200).size() == 1 && c.done());
        c.reset();
        assert(c.remaining() == 4);
    }

    // Press shifting for timing-window scans.
    {
        auto s = build({rec(100, true), rec(150, false), rec(400, true), rec(450, false)});   // 24-36, 96-108
        Schedule out;
        std::string err;
        assert(shiftPress(s, 1, -2, out, err) && out.events[2].tick == 94 && out.events[3].tick == 106);
        assert(shiftPress(s, 0, 3, out, err) && out.events[0].tick == 27 && out.events[1].tick == 39);
        assert(shiftPress(s, 0, 0, out, err) && out.events == s.events);
        assert(!shiftPress(s, 0, -25, out, err) && err == "shift_before_tick_zero");
        assert(!shiftPress(s, 5, 1, out, err) && err == "no_such_press");
        assert(!shiftPress(s, 1, -61, out, err) && err == "shift_crosses_previous_release");
        assert(!shiftPress(s, 0, 61, out, err) && err == "shift_crosses_next_press");
        assert(pressIndex(s, 1) == 2 && pressIndex(s, 2) == -1);
    }

    std::puts("Macro schedule tests passed");
    return 0;
}
