// GeoDan skillset tagging, first portable classifier (no Geode, no MinaCalc).
//
// Tag vocabulary: the 29 AREDL tags the owner kept on 2026-12-02 (version tags, Medium, Long and NONG
// are out). Carries: the share of active play time spent in each gamemode.
//
// Honesty about what is measured. Each tag result has a basis:
//   Measured     read straight from the recording (gamemode time, dual time).
//   Provisional  a rule on recorded facts with a threshold nobody has tuned yet (length, speed shares,
//                click rate). The thresholds are in `Thresholds`; they need the owner's rated levels
//                with their AREDL tag lists as a test set before anyone trusts them.
//   NotMeasured  the recording holds no evidence for it (Learny, Memory, Gimmicky, Mirror, Bossfight, Flow,
//                Timings, Chokepoints, Nerve Control, Unbalanced, Clicksync, Circles, Old/New Swing, 2P).
//                Reported as absent with basis NotMeasured, never guessed.
// Design: docs/skillset-tagging.md.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cctype>
#include <cstddef>
#include <cstdlib>
#include <cstdint>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "input_session.hpp"

namespace geodan::core::skillset {

enum class Tag : std::uint8_t {
    Xl, Xxl, TwoP, Circles, Clicksync, FastPaced, SlowPaced, Timings, Chokepoints, Unbalanced, Learny,
    Memory, HighCps, Gimmicky, Flow, Bossfight, Mirror, NerveControl, Cube, Ship, Ball, Ufo, Wave, Robot,
    Spider, OldSwing, NewSwing, Duals, Overall,
};
inline constexpr std::size_t kTagCount = 29;

inline const char* tagName(Tag t) {
    static const std::array<const char*, kTagCount> names = {
        "XL", "XXL", "2P", "Circles", "Clicksync", "Fast-Paced", "Slow-Paced", "Timings", "Chokepoints",
        "Unbalanced", "Learny", "Memory", "High CPS", "Gimmicky", "Flow", "Bossfight", "Mirror",
        "Nerve Control", "Cube", "Ship", "Ball", "UFO", "Wave", "Robot", "Spider", "Old Swing", "New Swing",
        "Duals", "Overall"};
    return names[static_cast<std::size_t>(t)];
}

enum class Basis : std::uint8_t { Measured, Provisional, NotMeasured };
inline const char* basisName(Basis b) {
    switch (b) {
        case Basis::Measured: return "measured";
        case Basis::Provisional: return "provisional";
        case Basis::NotMeasured: return "not_measured";
    }
    return "?";
}

// Provisional thresholds. None of these has been checked against rated levels.
struct Thresholds {
    double xlSeconds = 120.0;                 // owner, 2026-12-02: XL is 2 minutes up to the XXL length
    std::optional<double> xxlSeconds = 180.0; // owner, 2026-12-02: XXL is 3 minutes or more; empty = no XXL tag
    double modeShare = 0.10;                  // a gamemode tag needs this share of active time
    double dualShare = 0.05;                  // Duals needs this share of active time
    double fastShare = 0.50;                  // Fast-Paced: share of time at 3x or 4x speed
    double slowShare = 0.80;                  // Slow-Paced: share of time at 0.7x or 1x speed
    double highCpsPerSecond = 8.0;            // presses inside one 1 s window
    double highCpsWindowShare = 0.05;         // share of 1 s windows at or above that
};

// Speed classes in world units per second (measured in the P1 sessions, docs/trajectory-design.md).
enum class SpeedClass : std::uint8_t { Slow, Normal, Double, Triple, Quadruple };
inline constexpr std::array<double, 5> kSpeedUnitsPerSecond = {251.20, 311.58, 387.42, 468.0, 576.0};

inline constexpr double kIdleBelowUnitsPerSecond = 100.0;   // slower than this is not play (waiting, paused, dead)

inline SpeedClass nearestSpeed(double unitsPerSecond) {
    std::size_t best = 0;
    for (std::size_t i = 1; i < kSpeedUnitsPerSecond.size(); ++i)
        if (std::fabs(kSpeedUnitsPerSecond[i] - unitsPerSecond) < std::fabs(kSpeedUnitsPerSecond[best] - unitsPerSecond)) best = i;
    return static_cast<SpeedClass>(best);
}

// One analysed frame of active play (idle frames are dropped by the loader).
struct Frame {
    double dtSeconds = 0.0;
    std::string mode;           // cube, ship, ball, ufo, wave, robot, spider, swing
    bool dual = false;
    SpeedClass speed = SpeedClass::Normal;
};

struct Facts {
    std::vector<Frame> frames;
    std::vector<double> pressSeconds;   // press times, seconds from the first active frame
    double wallSeconds = 0.0;           // first to last active frame, stopped stretches included; 0 = use the active time
};

struct TagResult {
    Tag tag = Tag::Overall;
    Basis basis = Basis::NotMeasured;
    bool present = false;
    double value = 0.0;   // the share or figure the rule used; 0 when not measured
};

struct Carry {
    std::string name;
    double share = 0.0;
};

struct Result {
    double durationSeconds = 0.0;
    double peakPressesPerSecond = 0.0;
    std::vector<Carry> carries;          // gamemode shares, largest first
    std::string primaryCarry;            // empty when there is no active time
    std::vector<TagResult> tags;         // always kTagCount entries in Tag order
    std::vector<std::string> secondary;  // names of present tags other than Overall
};

namespace detail {

inline std::vector<std::string> splitCsv(const std::string& line) {
    std::vector<std::string> fields;
    std::size_t start = 0;
    while (true) {
        const auto comma = line.find(',', start);
        fields.push_back(line.substr(start, comma == std::string::npos ? std::string::npos : comma - start));
        if (comma == std::string::npos) break;
        start = comma + 1;
    }
    return fields;
}

inline bool parseDouble(const std::string& s, double& out) {
    if (s.empty()) return false;
    char* end = nullptr;
    out = std::strtod(s.c_str(), &end);
    return end == s.c_str() + s.size();
}

inline std::string capitalize(std::string s) {
    if (!s.empty()) s[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0])));
    return s;
}

}  // namespace detail

// Builds Facts from the text of frames.csv (sequence,timestamp_ns,...), states.csv (sequence,mode,
// upside_down,gravity,world_x,world_y,mode_p2,...) and inputs.csv. Frames before the cube first moves and
// frames where it is not moving (speed under 100 units/s: waiting, paused, dead) are dropped. Speed is the average over at least 0.2 s of frames, so one hitch
// frame does not change the class. Returns false and sets `error` on unreadable input.
inline bool loadFacts(const std::string& framesText, const std::string& statesText, const std::string& inputsText,
                      Facts& facts, std::string& error) {
    std::string inputError;
    auto inputs = input_session::parseInputCsv(inputsText, inputError);
    if (!inputs) { error = inputError; return false; }
    struct Row { std::uint64_t ns = 0; std::string mode; double x = 0; bool dual = false; };
    std::map<std::uint64_t, Row> bySequence;
    {
        std::istringstream in(framesText);
        std::string line;
        if (!std::getline(in, line) || line.rfind("sequence,timestamp_ns", 0) != 0) { error = "frames_header_invalid"; return false; }
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            auto f = detail::splitCsv(line);
            std::uint64_t seq = 0, ns = 0;
            if (f.size() >= 2 && input_session::parseU64(f[0], seq) && input_session::parseU64(f[1], ns)) bySequence[seq].ns = ns;
        }
    }
    {
        std::istringstream in(statesText);
        std::string line;
        if (!std::getline(in, line) || line.rfind("sequence,mode,", 0) != 0) { error = "states_header_invalid"; return false; }
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            auto f = detail::splitCsv(line);
            std::uint64_t seq = 0;
            double x = 0;
            if (f.size() < 7 || !input_session::parseU64(f[0], seq) || !detail::parseDouble(f[4], x)) continue;
            auto it = bySequence.find(seq);
            if (it == bySequence.end()) continue;
            it->second.mode = f[1];
            it->second.x = x;
            it->second.dual = !f[6].empty();
        }
    }
    std::vector<Row> rows;
    for (auto& kv : bySequence)
        if (!kv.second.mode.empty()) rows.push_back(kv.second);
    facts = Facts{};
    if (rows.size() < 2) return true;

    // Speed per frame from a forward window of at least 0.2 s.
    std::vector<double> speed(rows.size(), 0.0);
    std::size_t j = 0;
    for (std::size_t i = 0; i + 1 < rows.size(); ++i) {
        if (j <= i) j = i + 1;
        while (j + 1 < rows.size() && static_cast<double>(rows[j].ns - rows[i].ns) < 0.2e9) ++j;
        const double dt = static_cast<double>(rows[j].ns - rows[i].ns) * 1e-9;
        speed[i] = dt > 0 ? (rows[j].x - rows[i].x) / dt : 0.0;
    }
    std::uint64_t firstActiveNs = 0;
    bool started = false;
    for (std::size_t i = 0; i + 1 < rows.size(); ++i) {
        if (!started) {
            // Play starts at the first frame the cube moves; the speed window of that frame is fully in motion.
            if (rows[i + 1].x - rows[i].x <= 1.0) continue;
            started = true;
            firstActiveNs = rows[i].ns;
        }
        if (speed[i] < kIdleBelowUnitsPerSecond) continue;   // stopped mid-run: not active play
        Frame fr;
        fr.dtSeconds = static_cast<double>(rows[i + 1].ns - rows[i].ns) * 1e-9;
        fr.mode = rows[i].mode;
        fr.dual = rows[i].dual;
        fr.speed = nearestSpeed(speed[i]);
        facts.frames.push_back(fr);
        facts.wallSeconds = static_cast<double>(rows[i + 1].ns - firstActiveNs) * 1e-9;
    }
    for (const auto& r : *inputs)
        if (r.down && started && r.timeNs >= firstActiveNs)
            facts.pressSeconds.push_back(static_cast<double>(r.timeNs - firstActiveNs) * 1e-9);
    std::sort(facts.pressSeconds.begin(), facts.pressSeconds.end());
    return true;
}

// Presses in the busiest 1 s window, and the share of 1 s windows (stepping 0.5 s) holding at least n presses.
inline void clickWindows(const std::vector<double>& presses, double duration, double n, double& peak, double& shareAtLeastN) {
    peak = 0;
    shareAtLeastN = 0;
    if (presses.empty() || duration < 1.0) return;
    std::size_t windows = 0, hits = 0;
    for (double start = 0; start + 1.0 <= duration + 1e-9; start += 0.5) {
        const auto lo = std::lower_bound(presses.begin(), presses.end(), start);
        const auto hi = std::lower_bound(presses.begin(), presses.end(), start + 1.0);
        const double count = static_cast<double>(hi - lo);
        peak = std::max(peak, count);
        ++windows;
        if (count >= n) ++hits;
    }
    if (windows > 0) shareAtLeastN = static_cast<double>(hits) / static_cast<double>(windows);
}

inline Result classify(const Facts& facts, const Thresholds& th = {}) {
    Result r;
    for (std::size_t i = 0; i < kTagCount; ++i) r.tags.push_back({static_cast<Tag>(i), Basis::NotMeasured, false, 0.0});
    auto set = [&](Tag t, Basis b, bool present, double value) { r.tags[static_cast<std::size_t>(t)] = {t, b, present, value}; };

    for (const auto& f : facts.frames) r.durationSeconds += f.dtSeconds;
    if (r.durationSeconds <= 0.0) {
        set(Tag::Overall, Basis::Measured, true, 1.0);
        return r;
    }

    std::map<std::string, double> modeTime;
    double dualTime = 0, fastTime = 0, slowTime = 0;
    for (const auto& f : facts.frames) {
        modeTime[f.mode] += f.dtSeconds;
        if (f.dual) dualTime += f.dtSeconds;
        if (f.speed == SpeedClass::Triple || f.speed == SpeedClass::Quadruple) fastTime += f.dtSeconds;
        if (f.speed == SpeedClass::Slow || f.speed == SpeedClass::Normal) slowTime += f.dtSeconds;
    }
    for (const auto& kv : modeTime) r.carries.push_back({detail::capitalize(kv.first), kv.second / r.durationSeconds});
    std::sort(r.carries.begin(), r.carries.end(), [](const Carry& a, const Carry& b) {
        return a.share != b.share ? a.share > b.share : a.name < b.name;
    });
    r.primaryCarry = r.carries.empty() ? std::string() : r.carries.front().name;

    // Gamemodes and duals: measured shares.
    const std::array<std::pair<const char*, Tag>, 6> modeTags = {{
        {"cube", Tag::Cube}, {"ship", Tag::Ship}, {"ball", Tag::Ball}, {"ufo", Tag::Ufo}, {"wave", Tag::Wave},
        {"robot", Tag::Robot}}};
    for (const auto& mt : modeTags) {
        const double share = modeTime.count(mt.first) ? modeTime[mt.first] / r.durationSeconds : 0.0;
        set(mt.second, Basis::Measured, share >= th.modeShare, share);
    }
    {
        const double share = modeTime.count("spider") ? modeTime["spider"] / r.durationSeconds : 0.0;
        set(Tag::Spider, Basis::Measured, share >= th.modeShare, share);
    }
    set(Tag::Duals, Basis::Measured, dualTime / r.durationSeconds >= th.dualShare, dualTime / r.durationSeconds);

    // Length, speed, click rate: provisional rules.
    // A level has one length class: XL from xlSeconds up to xxlSeconds, XXL from xxlSeconds up.
    const bool isXxl = th.xxlSeconds && r.durationSeconds >= *th.xxlSeconds;
    set(Tag::Xl, Basis::Provisional, r.durationSeconds >= th.xlSeconds && !isXxl, r.durationSeconds);
    if (th.xxlSeconds) set(Tag::Xxl, Basis::Provisional, isXxl, r.durationSeconds);
    set(Tag::FastPaced, Basis::Provisional, fastTime / r.durationSeconds >= th.fastShare, fastTime / r.durationSeconds);
    set(Tag::SlowPaced, Basis::Provisional, slowTime / r.durationSeconds >= th.slowShare, slowTime / r.durationSeconds);
    double windowShare = 0;
    clickWindows(facts.pressSeconds, facts.wallSeconds > 0 ? facts.wallSeconds : r.durationSeconds, th.highCpsPerSecond, r.peakPressesPerSecond, windowShare);
    set(Tag::HighCps, Basis::Provisional, windowShare >= th.highCpsWindowShare && windowShare > 0, windowShare);

    // Overall is the fallback: present when no other tag is.
    bool any = false;
    for (const auto& t : r.tags) any = any || t.present;
    set(Tag::Overall, Basis::Measured, !any, any ? 0.0 : 1.0);

    for (const auto& t : r.tags)
        if (t.present && t.tag != Tag::Overall) r.secondary.push_back(tagName(t.tag));
    return r;
}

}  // namespace geodan::core::skillset
