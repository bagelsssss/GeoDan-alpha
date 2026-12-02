// Portable test for the Gmsd encoding of an input log into MinaCalc rows. Build:
// g++ -std=c++20 -Wall -Wextra -Werror -pthread -Icore -I. tests/test_gmsd_encoding.cpp
#include "gmsd_encoding.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>

using namespace geodan::core::gmsd;
using geodan::core::input_session::InputRecord;

static InputRecord rec(std::uint64_t ms, bool down, bool p1 = true) {
    InputRecord r;
    r.timeNs = ms * 1000000ull;
    r.down = down;
    r.button = 1;
    r.player1 = p1;
    return r;
}

static bool near(float a, float b) { return std::fabs(a - b) < 1e-4f; }

int main() {
    // A single-player run: press at 100 ms and 600 ms, releases 50 ms later.
    const std::vector<InputRecord> run = {rec(100, true), rec(150, false), rec(600, true), rec(650, false)};

    // Single: presses only, time zero at the first press.
    auto single = encodeRows(run, Encoding::Single);
    assert(single.size() == 2);
    assert(single[0].notes == 1u && near(single[0].time, 0.0f));
    assert(single[1].notes == 1u && near(single[1].time, 0.5f));

    // PressRelease: releases are notes in column 1.
    auto pr = encodeRows(run, Encoding::PressRelease);
    assert(pr.size() == 4);
    assert(pr[0].notes == 1u && pr[1].notes == 2u && pr[2].notes == 1u && pr[3].notes == 2u);
    assert(near(pr[1].time, 0.05f));

    // Alternate: columns 0, 1, 0, ...
    auto alt = encodeRows({rec(0, true), rec(100, true), rec(200, true)}, Encoding::Alternate);
    assert(alt.size() == 3 && alt[0].notes == 1u && alt[1].notes == 2u && alt[2].notes == 1u);

    // PerPlayer: two players within 1 ms make a chord, further apart they are separate rows.
    std::vector<InputRecord> dual = {rec(100, true, true), rec(100, true, false), rec(300, true, false)};
    dual[1].timeNs += 500000ull;  // 0.5 ms after player 1
    auto pp = encodeRows(dual, Encoding::PerPlayer);
    assert(pp.size() == 2);
    assert(pp[0].notes == 3u);
    assert(pp[1].notes == 2u && near(pp[1].time, 0.2f));
    // The same events in Single stay two rows only when more than 1 ms apart.
    auto sameSingle = encodeRows(dual, Encoding::Single);
    assert(sameSingle.size() == 2 && sameSingle[0].notes == 1u);

    // ByMode: column by gamemode at the press time, 6 keys.
    std::vector<ModeSpan> modes = {{0, "cube"}, {300ull * 1000000ull, "ship"}, {500ull * 1000000ull, "wave"}};
    auto bm = encodeRows({rec(100, true), rec(400, true), rec(700, true)}, Encoding::ByMode, modes);
    assert(bm.size() == 3 && bm[0].notes == 1u && bm[1].notes == 2u && bm[2].notes == 16u);
    assert(keycountFor(Encoding::ByMode) == 6 && keycountFor(Encoding::Single) == 4);
    assert(modeColumn("robot") == 5 && modeColumn("ball") == 2 && modeColumn("ufo") == 3);
    // Before the first span the column is the catch-all.
    assert(columnAt(modes, 0) == 0);
    assert(columnAt({{100, "cube"}}, 50) == 5);

    // Rows come out sorted even when the log is not.
    auto unsorted = encodeRows({rec(500, true), rec(100, true)}, Encoding::Single);
    assert(unsorted.size() == 2 && unsorted[0].time == 0.0f && near(unsorted[1].time, 0.4f));

    // Empty and release-only logs give no rows for press encodings.
    assert(encodeRows({}, Encoding::Single).empty());
    assert(encodeRows({rec(10, false)}, Encoding::Single).empty());

    // Names round-trip.
    for (Encoding e : {Encoding::Single, Encoding::PerPlayer, Encoding::PressRelease, Encoding::Alternate,
                       Encoding::ByMode}) {
        Encoding back{};
        assert(parseEncoding(encodingName(e), back) && back == e);
    }
    Encoding bad{};
    assert(!parseEncoding("nope", bad));

    // Density: 2 presses 0.5 s apart is 2 per second; fewer than two presses is 0.
    assert(near(static_cast<float>(pressesPerSecond(run)), 2.0f));
    assert(pressesPerSecond({rec(1, true)}) == 0.0);

    std::puts("Gmsd encoding tests passed");
    return 0;
}
