// Tests for the case file to Dan Analyzer evidence mapping.
#include "core/case_to_evidence.hpp"

#include <cassert>
#include <cstdio>

using namespace geodan::core;
using namespace geodan::core::casefile;

namespace {

MetricValue measured(double v, std::uint32_t n = 10) { return {v, n, "measured"}; }

CaseFile baseCase(const std::string& verdict = "trusted") {
    CaseFile c;
    c.levelName = "Test";
    c.stopReason = "level_complete";
    c.fps = 60; c.width = 360; c.height = 1080;
    c.framesTotal = 400; c.framesAnalyzed = 340; c.endScreenFrames = 60; c.framesUnsupported = 30;
    c.verdict = verdict;
    CaseSection a;
    a.index = 0; a.firstFrame = 0; a.lastFrame = 299;
    a.mean = measured(80.0, 100); a.median = measured(70.0, 100); a.minimum = measured(5.0, 100); a.percentile10 = measured(20.0, 100);
    a.histogramKnown = true; a.histogram = {0, 10, 10, 20, 30, 30, 0};   // 100 measured frames
    CaseSection b;
    b.index = 1; b.firstFrame = 300; b.lastFrame = 339;   // no hazards on screen: nothing measured
    b.noHazards = true;
    c.sections = {a, b};
    return c;
}

} // namespace

int main() {
    // A trusted case maps to validated parser evidence and is never rejected by the judge.
    {
        const auto level = caseToEvidence(baseCase("trusted"));
        assert(level.captureComplete && level.parserComplete && level.levelName == "Test");
        assert(level.parser.sourceFrameCount == 400 && level.parser.unclassifiedFrameCount == 30 &&
               level.parser.processedFrameCount == 370);
        assert(level.segments.size() == 3);
        assert(level.segments[0].phase == dan::SegmentPhase::ActiveGameplay && level.segments[2].phase == dan::SegmentPhase::Transition);
        assert(level.segments[2].firstSampleIndex == 340 && level.segments[2].lastSampleIndex == 399);
        assert(level.segments[0].clearance.meanPx.validatedFrom(dan::EvidenceSource::ImageParser));
        // The hazard-free section has nothing measured, so its clearance is absent, not zero.
        assert(!level.segments[1].clearance.meanPx.present && level.segments[1].noHazards);
        assert(!level.segments[0].noHazards);
        // Frame windows and Nerves are not produced by the I/I Analyzer.
        assert(!level.segments[0].frameWindows.windows60.present && !level.segments[0].nerves.present);
        // The summary is rebuilt from the sections: weighted mean over samples, smallest minimum.
        assert(level.parser.clearance.meanPx.present && level.parser.clearance.meanPx.value == 80.0);
        assert(level.parser.clearance.minimumPx.value == 5.0);
        assert(!level.parser.clearance.medianPx.present);
        const auto judged = dan::judge(level);
        assert(judged.status == dan::JudgeStatus::InsufficientEvidence);
        assert(judged.activeSegmentCount == 2 && judged.validatedClearanceSegmentCount == 2);
        assert(judged.validatedTimingSegmentCount == 0 && judged.validatedNervesSegmentCount == 0);
        assert(judged.consistency == dan::ConsistencyStatus::Incomplete);
    }

    // A degraded case is measured, never validated, so it cannot pass the validated checks.
    {
        const auto level = caseToEvidence(baseCase("degraded"));
        assert(level.segments[0].clearance.meanPx.present && level.segments[0].clearance.meanPx.state == dan::EvidenceState::Measured);
        assert(!level.segments[0].clearance.meanPx.validatedFrom(dan::EvidenceSource::ImageParser));
        const auto judged = dan::judge(level);
        assert(judged.status == dan::JudgeStatus::InsufficientEvidence && judged.validatedClearanceSegmentCount == 0);
    }

    // A rejected case is rejected by the judge.
    {
        CaseFile c;
        c.verdict = "rejected";
        c.findings.push_back({"rejected", "x", "y"});
        assert(dan::judge(caseToEvidence(c)).status == dan::JudgeStatus::Rejected);
    }

    // The recorded run is the reference route, completed only when the level was completed.
    {
        auto level = caseToEvidence(baseCase());
        assert(level.routes.size() == 1 && level.routes[0].kind == dan::RouteKind::Reference);
        assert(level.routes[0].outcome == dan::RouteOutcome::Completed && level.routeSearch == dan::RouteSearchState::NotRun);
        auto quit = baseCase();
        quit.stopReason = "user_quit";
        level = caseToEvidence(quit);
        assert(level.routes[0].outcome == dan::RouteOutcome::Unknown);
        assert(dan::judge(level).status != dan::JudgeStatus::Rejected);
    }

    // No end screen means no transition segment.
    {
        auto c = baseCase();
        c.endScreenFrames = 0; c.framesAnalyzed = 400; c.sections.back().lastFrame = 399;
        const auto level = caseToEvidence(c);
        assert(level.segments.size() == 2);
        assert(dan::judge(level).status == dan::JudgeStatus::InsufficientEvidence);
    }

    // Round trip through the written file: the judge sees the same thing.
    {
        const auto c = baseCase();
        std::string error;
        const auto parsed = parseCaseFile(caseFileJson(c), error);
        assert(parsed);
        assert(dan::judge(caseToEvidence(*parsed)).status == dan::judge(caseToEvidence(c)).status);
    }

    std::puts("Case to evidence tests passed");
    return 0;
}
