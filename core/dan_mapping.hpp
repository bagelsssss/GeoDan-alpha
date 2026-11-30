// GeoDan skill-to-Dan mapping (Dan Analyzer, step 3 of docs/skill-scorer-design.md). Portable.
//
// The solver (core/skill_solver.hpp) gives a skill. This maps it onto the 0.00 to 50.00 Dan
// scale through anchor levels: levels whose Dan the user estimated (the Robtop set) and whose
// whole-level runs were measured. Like Prism's fitted knots, the curve is piecewise linear in
// log(skill) against log(Dan), so it is monotone and passes through every anchor exactly.
//
// Fewer than two usable anchors cannot define a curve. With one, the curve is a power law
// through it with a default slope; with none there is no mapping. Both cases are marked
// provisional and the caller must show that.
#pragma once

#include "case_file.hpp"
#include "skill_solver.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace geodan::core::danmap {

// Slope of log(Dan) against log(skill) used with a single anchor, and the limits on the slope
// used past the end anchors. Provisional (Prism's fitted knots run between about 0.6 and 1.5).
inline constexpr double kDefaultSlope = 1.0;
inline constexpr double kMinSlope = 0.5;
inline constexpr double kMaxSlope = 2.0;

struct RobtopAnchor { const char* level; double estimateDan; };

// The user's estimates (all approximate), docs/dan-analyzer-design.md "Robtop anchor set".
inline constexpr std::array<RobtopAnchor, 22> kRobtopAnchors = {{
    {"Back on Track", 1.10}, {"Stereo Madness", 1.20}, {"Polargeist", 1.30}, {"Dry Out", 1.50},
    {"Base After Base", 1.60}, {"Can't Let Go", 2.10}, {"Jumper", 2.30}, {"Time Machine", 2.50},
    {"Cycles", 3.20}, {"xStep", 3.50}, {"Clutterfunk", 3.60}, {"Blast Processing", 3.70},
    {"Theory of Everything", 3.80}, {"Electroman Adventures", 4.10}, {"Hexagon Force", 4.30},
    {"Geometrical Dominator", 4.50}, {"Fingerdash", 4.70}, {"Dash", 4.75}, {"Electrodynamix", 4.90},
    {"Clubstep", 5.50}, {"Theory of Everything 2", 5.90}, {"Deadlocked", 6.50},
}};

// Lower-case, trimmed, runs of spaces collapsed. "Theory of Everything" and "Theory of
// Everything 2" stay different levels.
inline std::string normalizeName(const std::string& name) {
    std::string out;
    bool space = false;
    for (const unsigned char ch : name) {
        if (std::isspace(ch)) { space = !out.empty(); continue; }
        if (space) { out += ' '; space = false; }
        out += static_cast<char>(std::tolower(ch));
    }
    return out;
}

inline std::optional<double> robtopEstimate(const std::string& levelName) {
    const auto wanted = normalizeName(levelName);
    for (const auto& a : kRobtopAnchors)
        if (normalizeName(a.level) == wanted) return a.estimateDan;
    return std::nullopt;
}

// One scored run of an anchor level.
struct AnchorRun {
    std::string level;
    double estimateDan = 0.0;
    double skill = 0.0;
};

// An anchor level after averaging its runs.
struct Anchor {
    std::string level;
    double dan = 0.0;
    double skill = 0.0;       // mean of the runs' skills
    std::uint32_t runs = 0;
};

// A case file as an anchor run: only a whole-level run (not partial) of a level in the table,
// with a valid skill. `why` says what is wrong otherwise.
inline std::optional<AnchorRun> anchorRunFrom(const casefile::CaseFile& c, std::string* why = nullptr) {
    const auto say = [&](const char* text) { if (why) *why = text; return std::nullopt; };
    const auto estimate = robtopEstimate(c.levelName);
    if (!estimate) return say("level_not_in_anchor_table");
    const auto solved = skill::solve(c);
    if (!solved.valid) return say("not_scorable");
    if (solved.partial) return say("partial_run");
    if (!(solved.skill > 0.0)) return say("zero_skill");
    return AnchorRun{c.levelName, *estimate, solved.skill};
}

struct Mapping {
    bool valid = false;
    std::string reason;                  // set when not valid
    bool provisional = true;             // fewer than two anchors, so the slope is a default
    std::vector<Anchor> anchors;         // sorted by skill, strictly increasing in skill and Dan
    double defaultSlope = kDefaultSlope;

    // Dan for a skill. 0 for a skill of 0 or below, or when the mapping is not valid.
    double toDan(double skillValue) const {
        if (!valid || !(skillValue > 0.0)) return 0.0;
        const double x = std::log(skillValue);
        const auto lx = [&](std::size_t i) { return std::log(anchors[i].skill); };
        const auto ly = [&](std::size_t i) { return std::log(anchors[i].dan); };
        const std::size_t n = anchors.size();
        if (n == 1) return std::exp(ly(0) + defaultSlope * (x - lx(0)));
        std::size_t i = 1;
        while (i < n - 1 && x > lx(i)) ++i;     // segment (i - 1, i)
        const double slope = (ly(i) - ly(i - 1)) / (lx(i) - lx(i - 1));
        if (x < lx(0)) return std::exp(ly(0) + std::clamp(slope, kMinSlope, kMaxSlope) * (x - lx(0)));
        if (x > lx(n - 1)) {
            const double endSlope = (ly(n - 1) - ly(n - 2)) / (lx(n - 1) - lx(n - 2));
            return std::exp(ly(n - 1) + std::clamp(endSlope, kMinSlope, kMaxSlope) * (x - lx(n - 1)));
        }
        return std::exp(ly(i - 1) + slope * (x - lx(i - 1)));
    }
};

// Averages the runs of each level (mean skill), then builds the curve. Fails, naming the two
// levels, when a harder-estimated level has an equal or lower skill: no monotone curve exists.
inline Mapping fit(const std::vector<AnchorRun>& runs) {
    Mapping m;
    std::map<std::string, Anchor> byLevel;
    for (const auto& r : runs) {
        if (!(r.skill > 0.0) || !(r.estimateDan > 0.0)) { m.reason = "bad_anchor_run"; return m; }
        auto& a = byLevel[normalizeName(r.level)];
        if (a.runs == 0) { a.level = r.level; a.dan = r.estimateDan; }
        else if (a.dan != r.estimateDan) { m.reason = "conflicting_estimates_for_" + r.level; return m; }
        a.skill += r.skill;
        ++a.runs;
    }
    for (auto& [name, a] : byLevel) { a.skill /= a.runs; m.anchors.push_back(a); }
    if (m.anchors.empty()) { m.reason = "no_anchors"; return m; }
    std::sort(m.anchors.begin(), m.anchors.end(), [](const Anchor& a, const Anchor& b) { return a.skill < b.skill; });
    for (std::size_t i = 1; i < m.anchors.size(); ++i) {
        if (m.anchors[i].skill <= m.anchors[i - 1].skill || m.anchors[i].dan <= m.anchors[i - 1].dan) {
            m.reason = "anchors_not_monotone_" + m.anchors[i - 1].level + "_and_" + m.anchors[i].level;
            m.anchors.clear();
            return m;
        }
    }
    m.valid = true;
    m.provisional = m.anchors.size() < 2;
    return m;
}

} // namespace geodan::core::danmap
