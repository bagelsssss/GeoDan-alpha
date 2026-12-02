// GeoDan macro bot, input schedule (portable, no Geode). Design: docs/macro-bot-design.md.
//
// A schedule is a list of button events keyed by physics tick (default 240 Hz, the rate the trajectory model
// checks collisions at). The recorder's inputs.csv has wall-clock nanoseconds; `fromInputs` turns those into
// ticks counted from a chosen origin (the first captured frame), so a replay does not depend on wall time.
// A replay hook, to be written on the PC, asks a `Cursor` which events are due at the current tick.
//
// What this module does not know: how the game's own step counter lines up with the recorder's clock. That
// offset has to be measured in game (see the design doc). Until then the schedule is only as accurate as the
// origin you give it.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

#include "input_session.hpp"

namespace geodan::core::macro {

inline constexpr double kDefaultTickRate = 240.0;

struct Event {
    std::uint64_t tick = 0;
    bool down = false;
    int button = 1;
    bool player1 = true;

    bool operator==(const Event& o) const {
        return tick == o.tick && down == o.down && button == o.button && player1 == o.player1;
    }
};

struct Schedule {
    double tickRate = kDefaultTickRate;
    std::vector<Event> events;   // sorted by tick; at the same tick, releases before presses
};

struct BuildReport {
    std::size_t droppedLeadingReleases = 0;   // a release with no press before it (button held from before)
    std::size_t bumpedReleases = 0;           // release moved one tick after its press (hold shorter than a tick)
    double maxQuantizationSeconds = 0.0;      // largest |recorded time - tick time|, at most half a tick
};

inline bool sameKey(const Event& a, const Event& b) { return a.button == b.button && a.player1 == b.player1; }

// Builds a schedule from recorded inputs. `originNs` is the recorder timestamp that becomes tick 0. Returns false
// and sets `error` when an event is before the origin or when a press follows a press of the same button and player.
inline bool fromInputs(const std::vector<input_session::InputRecord>& inputs, std::uint64_t originNs, double tickRate,
                       Schedule& out, BuildReport& report, std::string& error) {
    out = Schedule{};
    report = BuildReport{};
    if (!(tickRate > 0.0)) { error = "tick_rate_invalid"; return false; }
    out.tickRate = tickRate;

    std::vector<input_session::InputRecord> sorted = inputs;
    std::stable_sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.timeNs < b.timeNs; });

    struct Open { int button; bool player1; bool down; std::size_t pressIndex; };
    std::vector<Open> state;
    for (const auto& r : sorted) {
        if (r.timeNs < originNs) { error = "event_before_origin"; return false; }
        const double seconds = static_cast<double>(r.timeNs - originNs) * 1e-9;
        const double exact = seconds * tickRate;
        Event e;
        e.tick = static_cast<std::uint64_t>(std::llround(exact));
        e.down = r.down;
        e.button = r.button;
        e.player1 = r.player1;
        report.maxQuantizationSeconds = std::max(report.maxQuantizationSeconds, std::fabs(exact - static_cast<double>(e.tick)) / tickRate);

        Open* open = nullptr;
        for (auto& s : state)
            if (s.button == e.button && s.player1 == e.player1) open = &s;
        if (!open) {
            state.push_back({e.button, e.player1, false, 0});
            open = &state.back();
        }
        if (e.down) {
            if (open->down) { error = "press_while_down"; return false; }
            open->down = true;
            open->pressIndex = out.events.size();
            out.events.push_back(e);
        } else {
            if (!open->down) {
                // Release with no press: only legal as the first event of that button (held before recording).
                bool seenPress = false;
                for (const auto& prev : out.events) seenPress = seenPress || (sameKey(prev, e));
                if (seenPress) { error = "release_while_up"; return false; }
                ++report.droppedLeadingReleases;
                continue;
            }
            open->down = false;
            const std::uint64_t pressTick = out.events[open->pressIndex].tick;
            if (e.tick <= pressTick) { e.tick = pressTick + 1; ++report.bumpedReleases; }
            out.events.push_back(e);
        }
    }
    std::stable_sort(out.events.begin(), out.events.end(), [](const Event& a, const Event& b) {
        if (a.tick != b.tick) return a.tick < b.tick;
        return !a.down && b.down;   // releases first at the same tick
    });
    return true;
}

// Checks a schedule: sorted, and each button of each player alternates press, release, press, ...
// (a release first is rejected here; fromInputs drops those).
inline bool validate(const Schedule& s, std::string& error) {
    if (!(s.tickRate > 0.0)) { error = "tick_rate_invalid"; return false; }
    struct Open { int button; bool player1; bool down; };
    std::vector<Open> state;
    std::uint64_t last = 0;
    for (const auto& e : s.events) {
        if (e.tick < last) { error = "schedule_not_sorted"; return false; }
        last = e.tick;
        Open* open = nullptr;
        for (auto& o : state)
            if (o.button == e.button && o.player1 == e.player1) open = &o;
        if (!open) { state.push_back({e.button, e.player1, false}); open = &state.back(); }
        if (e.down == open->down) { error = e.down ? "press_while_down" : "release_while_up"; return false; }
        open->down = e.down;
    }
    return true;
}

// CSV text: first line "tick_rate,<hz>" then header "tick,down,button,player1" then one event per line.
inline std::string toCsv(const Schedule& s) {
    std::ostringstream o;
    o << "tick_rate," << s.tickRate << "\n";
    o << "tick,down,button,player1\n";
    for (const auto& e : s.events) o << e.tick << ',' << (e.down ? 1 : 0) << ',' << e.button << ',' << (e.player1 ? 1 : 0) << '\n';
    return o.str();
}

inline bool fromCsv(const std::string& text, Schedule& out, std::string& error) {
    out = Schedule{};
    std::istringstream in(text);
    std::string line;
    if (!std::getline(in, line) || line.rfind("tick_rate,", 0) != 0) { error = "schedule_rate_line_invalid"; return false; }
    char* end = nullptr;
    const std::string rate = line.substr(10);
    out.tickRate = std::strtod(rate.c_str(), &end);
    if (rate.empty() || end != rate.c_str() + rate.size() || !(out.tickRate > 0.0)) { error = "schedule_rate_invalid"; return false; }
    if (!std::getline(in, line) || line != "tick,down,button,player1") { error = "schedule_header_invalid"; return false; }
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        std::vector<std::string> f;
        std::size_t start = 0;
        while (true) {
            const auto comma = line.find(',', start);
            f.push_back(line.substr(start, comma == std::string::npos ? std::string::npos : comma - start));
            if (comma == std::string::npos) break;
            start = comma + 1;
        }
        Event e;
        int down = 0, player = 0;
        if (f.size() != 4 || !input_session::parseU64(f[0], e.tick) || !input_session::parseInt(f[1], down) ||
            !input_session::parseInt(f[2], e.button) || !input_session::parseInt(f[3], player) || (down != 0 && down != 1) ||
            (player != 0 && player != 1)) {
            error = "schedule_row_invalid";
            return false;
        }
        e.down = down == 1;
        e.player1 = player == 1;
        out.events.push_back(e);
    }
    return validate(out, error);
}

// Walks a schedule as the game's step counter advances. `due(tick)` returns every event with event.tick <= tick that
// has not been returned yet, in schedule order. Ask once per step with the current tick; if a step was skipped
// the missed events come out on the next call (late, never lost). Ticks must not go backwards between calls.
class Cursor {
public:
    explicit Cursor(const Schedule& schedule) : schedule_(&schedule) {}

    std::vector<Event> due(std::uint64_t tick) {
        std::vector<Event> out;
        while (next_ < schedule_->events.size() && schedule_->events[next_].tick <= tick) out.push_back(schedule_->events[next_++]);
        return out;
    }
    bool done() const { return next_ >= schedule_->events.size(); }
    std::size_t remaining() const { return schedule_->events.size() - next_; }
    void reset() { next_ = 0; }

private:
    const Schedule* schedule_;
    std::size_t next_ = 0;
};

// Index of the n-th press (0-based) of a player's button, or -1.
inline long pressIndex(const Schedule& s, std::size_t n, int button = 1, bool player1 = true) {
    std::size_t seen = 0;
    for (std::size_t i = 0; i < s.events.size(); ++i) {
        const auto& e = s.events[i];
        if (e.down && e.button == button && e.player1 == player1) {
            if (seen == n) return static_cast<long>(i);
            ++seen;
        }
    }
    return -1;
}

// Moves the n-th press and its release by deltaTicks (the hold length stays the same). Used for timing-window
// scans: "what if this press were 1 tick earlier or later". Fails when there is no such press, when the move
// would go before tick 0, or when it would cross the previous release or the next press of that button.
inline bool shiftPress(const Schedule& in, std::size_t n, long deltaTicks, Schedule& out, std::string& error, int button = 1,
                       bool player1 = true) {
    const long idx = pressIndex(in, n, button, player1);
    if (idx < 0) { error = "no_such_press"; return false; }
    out = in;
    Event& press = out.events[static_cast<std::size_t>(idx)];
    const long newPress = static_cast<long>(press.tick) + deltaTicks;
    if (newPress < 0) { error = "shift_before_tick_zero"; return false; }
    // Find this press's release (next event of the same button and player) and the neighbours.
    long releaseIdx = -1;
    for (std::size_t i = static_cast<std::size_t>(idx) + 1; i < out.events.size(); ++i)
        if (!out.events[i].down && out.events[i].button == button && out.events[i].player1 == player1) { releaseIdx = static_cast<long>(i); break; }
    long previousRelease = -1;
    for (long i = idx - 1; i >= 0; --i) {
        const auto& e = out.events[static_cast<std::size_t>(i)];
        if (!e.down && e.button == button && e.player1 == player1) { previousRelease = static_cast<long>(e.tick); break; }
    }
    long nextPress = -1;
    const std::size_t from = releaseIdx >= 0 ? static_cast<std::size_t>(releaseIdx) + 1 : out.events.size();
    for (std::size_t i = from; i < out.events.size(); ++i)
        if (out.events[i].down && out.events[i].button == button && out.events[i].player1 == player1) { nextPress = static_cast<long>(out.events[i].tick); break; }
    if (previousRelease >= 0 && newPress <= previousRelease) { error = "shift_crosses_previous_release"; return false; }
    const long newRelease = releaseIdx >= 0 ? static_cast<long>(out.events[static_cast<std::size_t>(releaseIdx)].tick) + deltaTicks : -1;
    if (newRelease >= 0 && nextPress >= 0 && newRelease >= nextPress) { error = "shift_crosses_next_press"; return false; }
    press.tick = static_cast<std::uint64_t>(newPress);
    if (releaseIdx >= 0) out.events[static_cast<std::size_t>(releaseIdx)].tick = static_cast<std::uint64_t>(newRelease);
    std::stable_sort(out.events.begin(), out.events.end(), [](const Event& a, const Event& b) {
        if (a.tick != b.tick) return a.tick < b.tick;
        return !a.down && b.down;
    });
    return validate(out, error);
}

}  // namespace geodan::core::macro
