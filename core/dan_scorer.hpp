// GeoDan Dan scorer (Dan Analyzer, step 4 of docs/skill-scorer-design.md). Portable.
//
// Case files in, Dan values out:  case file -> skill (core/skill_solver.hpp) -> Dan through the
// anchor mapping (core/dan_mapping.hpp). Presses are not an input (A22). This replaces the
// interim scorer (core/case_scorer.hpp), which dan_cli no longer uses.
//
// The anchors come from the same set of runs: whole-level runs of the levels in the Robtop
// table form the curve, and every other run is mapped through it. A level that is itself an
// anchor reproduces its estimate by construction, so the real test is the leave-one-out check:
// each anchor level is predicted from the other anchors and compared with its estimate.
//
// A run that did not reach the end (A23) is scored and flagged partial, and is left out of
// the anchors and of the per-level mean.
#pragma once

#include "case_scorer.hpp"
#include "dan_mapping.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <vector>

namespace geodan::core::dan_score {

// Fewer anchor levels than this and every result is marked provisional.
inline constexpr std::size_t kMinAnchorsForFinal = 4;

struct Run {
    std::string level;
    std::string verdict;
    std::string judgeStatus;
    bool scored = false;          // false for a rejected or unscorable case
    bool partial = false;
    double skill = 0.0;
    double dan = 0.0;             // 0 when there is no mapping
    std::string label;            // empty when there is no mapping
    std::vector<std::string> reasons;
};

struct Level {
    std::string level;
    std::size_t runs = 0;         // whole runs only
    double skill = 0.0;           // mean of the runs
    double dan = 0.0;
    std::string label;
    double spread = 0.0;          // largest minus smallest Dan among the runs
    bool isAnchor = false;
    double estimate = 0.0;        // the user's estimate, for an anchor level
};

struct LeaveOneOut {
    std::string level;
    double estimate = 0.0;
    bool predicted = false;
    double dan = 0.0;
    std::string reason;           // when it could not be predicted
};

struct Report {
    danmap::Mapping mapping;
    std::vector<Run> runs;
    std::vector<Level> levels;
    std::vector<LeaveOneOut> leaveOneOut;   // only with three or more anchor levels
};

inline Run scoreRun(const casefile::CaseFile& c, const danmap::Mapping& mapping) {
    Run r;
    r.level = c.levelName;
    r.verdict = c.verdict;
    r.judgeStatus = scoring::judgeStatusName(dan::judge(casefile::caseToEvidence(c)).status);
    const auto solved = skill::solve(c);
    r.partial = solved.partial;
    if (!solved.valid) {
        if (c.verdict == "rejected") {
            for (const auto& f : c.findings)
                if (f.severity == "rejected") r.reasons.push_back("rejected: " + f.code);
        }
        if (r.reasons.empty()) r.reasons.push_back(solved.reason);
        return r;
    }
    r.scored = true;
    r.skill = solved.skill;
    if (mapping.valid) {
        r.dan = mapping.toDan(solved.skill);
        r.label = dan::danLabel(r.dan);
        if (mapping.provisional)
            r.reasons.push_back("provisional_calibration: one anchor level, the slope is a default");
        else if (mapping.anchors.size() < kMinAnchorsForFinal)
            r.reasons.push_back("provisional_calibration: only " + std::to_string(mapping.anchors.size()) + " anchor levels");
    } else {
        r.reasons.push_back("no_mapping: " + mapping.reason);
    }
    if (r.partial) r.reasons.push_back("partial_run: not used for anchors or level means");
    if (c.verdict == "degraded") {
        std::string codes;
        for (const auto& f : c.findings)
            if (f.severity == "degraded") codes += (codes.empty() ? "" : ",") + f.code;
        r.reasons.push_back("degraded_evidence: " + codes);
    }
    return r;
}

inline Report scoreRuns(const std::vector<casefile::CaseFile>& cases) {
    Report report;
    std::vector<danmap::AnchorRun> anchorRuns;
    for (const auto& c : cases)
        if (const auto run = danmap::anchorRunFrom(c)) anchorRuns.push_back(*run);
    report.mapping = danmap::fit(anchorRuns);

    for (const auto& c : cases) report.runs.push_back(scoreRun(c, report.mapping));

    // Per level, whole runs only.
    std::map<std::string, std::vector<const Run*>> grouped;
    for (const auto& r : report.runs)
        if (r.scored && !r.partial) grouped[danmap::normalizeName(r.level)].push_back(&r);
    for (const auto& [name, runs] : grouped) {
        Level l;
        l.level = runs.front()->level;
        l.runs = runs.size();
        double lo = 1e300, hi = -1e300;
        for (const auto* r : runs) {
            l.skill += r->skill;
            lo = std::min(lo, r->dan);
            hi = std::max(hi, r->dan);
        }
        l.skill /= static_cast<double>(runs.size());
        if (report.mapping.valid) {
            l.dan = report.mapping.toDan(l.skill);
            l.label = dan::danLabel(l.dan);
            l.spread = hi - lo;
        }
        if (const auto estimate = danmap::robtopEstimate(l.level)) { l.isAnchor = true; l.estimate = *estimate; }
        report.levels.push_back(l);
    }

    // Leave-one-out: predict each anchor level from the others.
    std::vector<const Level*> anchorLevels;
    for (const auto& l : report.levels) if (l.isAnchor) anchorLevels.push_back(&l);
    if (anchorLevels.size() >= 3) {
        for (const auto* held : anchorLevels) {
            LeaveOneOut out;
            out.level = held->level;
            out.estimate = held->estimate;
            std::vector<danmap::AnchorRun> others;
            for (const auto& a : anchorRuns)
                if (danmap::normalizeName(a.level) != danmap::normalizeName(held->level)) others.push_back(a);
            const auto m = danmap::fit(others);
            if (m.valid) { out.predicted = true; out.dan = m.toDan(held->skill); }
            else out.reason = m.reason;
            report.leaveOneOut.push_back(out);
        }
    }
    return report;
}

} // namespace geodan::core::dan_score
