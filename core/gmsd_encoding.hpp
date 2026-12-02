// GeoDan Gmsd - encodes a recorded input log as MinaCalc rows (portable, no MinaCalc code here).
//
// MinaCalc takes rows of (column bitmask, time in seconds) in 4, 6 or 7 keys. Geometry Dash has no
// columns, so the encoding decides what the number means. Gmsd is a second opinion on rhythm and
// input density; it cannot see how closely hazards are threaded (see docs/ROADMAP.md section 4).
//
// Encodings (all use presses only, except PressRelease):
//   Single       every press is one note in column 0.
//   PerPlayer    player 1 presses go to column 0, player 2 presses to column 1; presses of the two
//                players within 1 ms share a row, so a dual run makes real chords.
//   PressRelease a press is a note in column 0 and a release is a note in column 1.
//   Alternate    presses alternate between column 0 and column 1 (one note per press, like two hands).
//   ByMode       column by the gamemode at the time of the press: cube 0, ship 1, ball 2, ufo 3,
//                wave 4, anything else 5 (6 keys). Needs a mode timeline.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "input_session.hpp"

namespace geodan::core::gmsd {

// Same layout as MinaCalc's NoteInfo (unsigned int notes; float rowTime).
struct Row {
    unsigned int notes = 0;
    float time = 0.0f;
};

enum class Encoding { Single, PerPlayer, PressRelease, Alternate, ByMode };

inline const char* encodingName(Encoding e) {
    switch (e) {
        case Encoding::Single: return "single";
        case Encoding::PerPlayer: return "per_player";
        case Encoding::PressRelease: return "press_release";
        case Encoding::Alternate: return "alternate";
        case Encoding::ByMode: return "by_mode";
    }
    return "?";
}

inline bool parseEncoding(const std::string& name, Encoding& out) {
    for (Encoding e : {Encoding::Single, Encoding::PerPlayer, Encoding::PressRelease,
                       Encoding::Alternate, Encoding::ByMode}) {
        if (name == encodingName(e)) { out = e; return true; }
    }
    return false;
}

inline unsigned int keycountFor(Encoding e) { return e == Encoding::ByMode ? 6u : 4u; }

// A gamemode that starts at fromNs and lasts until the next span (spans sorted by fromNs).
struct ModeSpan {
    std::uint64_t fromNs = 0;
    std::string mode;
};

inline int modeColumn(const std::string& mode) {
    if (mode == "cube") return 0;
    if (mode == "ship") return 1;
    if (mode == "ball") return 2;
    if (mode == "ufo") return 3;
    if (mode == "wave") return 4;
    return 5;
}

inline int columnAt(const std::vector<ModeSpan>& spans, std::uint64_t timeNs) {
    int column = 5;
    for (const auto& span : spans) {
        if (span.fromNs > timeNs) break;
        column = modeColumn(span.mode);
    }
    return column;
}

// Events closer than this share one row (a chord).
constexpr double kChordWindowSeconds = 0.001;

namespace detail {
struct Event {
    std::uint64_t timeNs = 0;
    int column = 0;
};
}  // namespace detail

// Builds the rows. Time zero is the first event kept by the encoding. Returns an empty vector when
// the log holds no usable event.
inline std::vector<Row> encodeRows(const std::vector<input_session::InputRecord>& inputs,
                                   Encoding encoding,
                                   const std::vector<ModeSpan>& modes = {}) {
    std::vector<input_session::InputRecord> sorted = inputs;
    std::stable_sort(sorted.begin(), sorted.end(),
                     [](const auto& a, const auto& b) { return a.timeNs < b.timeNs; });

    std::vector<detail::Event> events;
    int alternate = 0;
    for (const auto& r : sorted) {
        if (!r.down && encoding != Encoding::PressRelease) continue;
        detail::Event e;
        e.timeNs = r.timeNs;
        switch (encoding) {
            case Encoding::Single: e.column = 0; break;
            case Encoding::PerPlayer: e.column = r.player1 ? 0 : 1; break;
            case Encoding::PressRelease: e.column = r.down ? 0 : 1; break;
            case Encoding::Alternate: e.column = alternate; alternate ^= 1; break;
            case Encoding::ByMode: e.column = columnAt(modes, r.timeNs); break;
        }
        events.push_back(e);
    }
    std::vector<Row> rows;
    if (events.empty()) return rows;

    const std::uint64_t origin = events.front().timeNs;
    std::uint64_t lastNs = 0;
    for (const auto& e : events) {
        const double seconds = static_cast<double>(e.timeNs - origin) * 1e-9;
        const bool chord = !rows.empty() &&
                           static_cast<double>(e.timeNs - lastNs) * 1e-9 <= kChordWindowSeconds;
        if (chord) {
            rows.back().notes |= 1u << e.column;
        } else {
            Row row;
            row.notes = 1u << e.column;
            row.time = static_cast<float>(seconds);
            rows.push_back(row);
            lastNs = e.timeNs;
        }
    }
    return rows;
}

// Presses of a run per second, a plain density figure printed next to the MinaCalc numbers.
inline double pressesPerSecond(const std::vector<input_session::InputRecord>& inputs) {
    std::uint64_t first = 0, last = 0;
    std::size_t presses = 0;
    for (const auto& r : inputs) {
        if (!r.down) continue;
        if (presses == 0 || r.timeNs < first) first = r.timeNs;
        if (presses == 0 || r.timeNs > last) last = r.timeNs;
        ++presses;
    }
    if (presses < 2 || last <= first) return 0.0;
    return static_cast<double>(presses - 1) / (static_cast<double>(last - first) * 1e-9);
}

}  // namespace geodan::core::gmsd
