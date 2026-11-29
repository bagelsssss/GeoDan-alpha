// Tests for core/dan_scorer.hpp (docs/skill-scorer-design.md, step 4).
#include "dan_scorer.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>

using namespace geodan::core;
using casefile::CaseFile;
using casefile::CaseSection;

namespace {
bool near(double a, double b, double eps = 1e-9) { return std::abs(a - b) < eps * std::max(1.0, std::abs(b)); }

// A one-section case whose 300 frames are all in one clearance bin.
CaseFile makeCase(const char* level, std::size_t bin, const char* stop = "level_complete", std::uint32_t presses = 10) {
    CaseFile c;
    c.verdict = "trusted"; c.levelName = level; c.stopReason = stop;
    CaseSection s;
    s.firstFrame = 0; s.lastFrame = 299; s.histogramKnown = true; s.histogram[bin] = 300;
    s.mean = {50.0, 300, "measured"};
    s.presses = {presses, 0};
    c.sections.push_back(s);
    c.presses = {presses, 0};
    return c;
}
} // namespace

int main() {
    // Three anchor levels, tighter gaps for harder levels: the curve passes through each exactly.
    {
        const auto report = dan_score::scoreRuns({makeCase("Stereo Madness", 6), makeCase("Jumper", 5), makeCase("Clubstep", 3)});
        assert(report.mapping.valid && !report.mapping.provisional && report.mapping.anchors.size() == 3);
        assert(report.runs.size() == 3 && report.levels.size() == 3);
        for (const auto& r : report.runs) assert(r.scored && !r.partial && r.dan > 0.0 && !r.label.empty());
        for (const auto& l : report.levels) assert(l.isAnchor && near(l.dan, l.estimate, 1e-6) && l.runs == 1);
        // Three anchors give a leave-one-out check; the middle anchor is predicted close to, not exactly at, its estimate.
        assert(report.leaveOneOut.size() == 3);
        for (const auto& l : report.leaveOneOut) assert(l.predicted);
        // Fewer than four anchors: still provisional in the reasons.
        bool flagged = false;
        for (const auto& reason : report.runs[0].reasons) flagged = flagged || reason.rfind("provisional_calibration", 0) == 0;
        assert(flagged);
    }

    // A level that is not an anchor is mapped through the curve and lands between its neighbours.
    {
        const auto report = dan_score::scoreRuns({makeCase("Stereo Madness", 6), makeCase("Clubstep", 3), makeCase("My Level", 5)});
        const dan_score::Level* mine = nullptr;
        for (const auto& l : report.levels) if (l.level == "My Level") mine = &l;
        assert(mine && !mine->isAnchor && mine->dan > 1.20 && mine->dan < 5.50);
    }

    // Presses do not change the score.
    {
        const auto a = dan_score::scoreRuns({makeCase("Stereo Madness", 6, "level_complete", 10), makeCase("Clubstep", 3, "level_complete", 10), makeCase("X", 5, "level_complete", 10)});
        const auto b = dan_score::scoreRuns({makeCase("Stereo Madness", 6, "level_complete", 400), makeCase("Clubstep", 3, "level_complete", 900), makeCase("X", 5, "level_complete", 1)});
        for (std::size_t i = 0; i < 3; ++i) assert(near(a.runs[i].dan, b.runs[i].dan));
    }

    // A partial run is scored and flagged but is not an anchor and not in the level mean.
    {
        const auto report = dan_score::scoreRuns({makeCase("Stereo Madness", 6), makeCase("Clubstep", 3),
                                                  makeCase("Jumper", 5, "player_died")});
        assert(report.mapping.anchors.size() == 2);
        const auto& jumper = report.runs[2];
        assert(jumper.scored && jumper.partial);
        bool flagged = false;
        for (const auto& reason : jumper.reasons) flagged = flagged || reason.rfind("partial_run", 0) == 0;
        assert(flagged);
        for (const auto& l : report.levels) assert(l.level != "Jumper");
    }

    // Two whole runs of one level are averaged; the spread is reported.
    {
        const auto report = dan_score::scoreRuns({makeCase("Jumper", 5), makeCase("Jumper", 4), makeCase("Stereo Madness", 6), makeCase("Clubstep", 3)});
        const dan_score::Level* jumper = nullptr;
        for (const auto& l : report.levels) if (l.level == "Jumper") jumper = &l;
        assert(jumper && jumper->runs == 2 && jumper->spread > 0.0);
        assert(near(jumper->dan, 2.30, 1e-6));   // the curve passes through the averaged anchor
    }

    // One anchor: provisional, with the default slope.
    {
        const auto report = dan_score::scoreRuns({makeCase("Jumper", 5)});
        assert(report.mapping.valid && report.mapping.provisional && report.leaveOneOut.empty());
        assert(near(report.runs[0].dan, 2.30, 1e-6));
        assert(report.runs[0].reasons[0].rfind("provisional_calibration", 0) == 0);
    }

    // No anchors: a skill but no Dan, and the reason says so.
    {
        const auto report = dan_score::scoreRuns({makeCase("My Level", 5)});
        assert(!report.mapping.valid && report.runs[0].scored && report.runs[0].dan == 0.0 && report.runs[0].label.empty());
        assert(report.runs[0].reasons[0].rfind("no_mapping", 0) == 0);
    }

    // An inverted anchor pair (the harder level has the wider gaps) is refused and named.
    {
        const auto report = dan_score::scoreRuns({makeCase("Stereo Madness", 3), makeCase("Clubstep", 6)});
        assert(!report.mapping.valid && report.mapping.reason.rfind("anchors_not_monotone", 0) == 0);
        assert(report.runs[0].reasons[0].rfind("no_mapping", 0) == 0);
    }

    // A rejected case is not scored; an old-schema case says why.
    {
        auto rejected = makeCase("Jumper", 5);
        rejected.verdict = "rejected";
        rejected.findings.push_back({"rejected", "video_mismatch", ""});
        auto old = makeCase("Jumper", 5);
        old.sections[0].histogramKnown = false;
        const auto report = dan_score::scoreRuns({rejected, old});
        assert(!report.runs[0].scored && report.runs[0].reasons[0] == "rejected: video_mismatch");
        assert(!report.runs[1].scored && report.runs[1].reasons[0] == "no_histogram");
    }

    // Degraded evidence is scored and says so.
    {
        auto degraded = makeCase("Jumper", 5);
        degraded.verdict = "degraded";
        degraded.findings.push_back({"degraded", "hitches", ""});
        const auto report = dan_score::scoreRuns({degraded});
        assert(report.runs[0].scored && report.runs[0].reasons.back() == "degraded_evidence: hitches");
    }

    std::puts("Dan scorer tests passed");
    return 0;
}
