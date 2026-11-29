// Maps a case file (from the I/I Analyzer) into the Dan Analyzer's evidence schema.
//
// The mapping states only what the case file measured:
//  - Clearance statistics come from the sections. A metric that was not measured is
//    absent, never zero. Evidence is `Validated` when the case verdict is trusted and
//    `Measured` when it is degraded, so a degraded session can never pass the judge's
//    "validated" checks.
//  - Frame-window counts (60/120/240) and Nerves are not produced by the I/I Analyzer.
//    They are absent, so the judge reports insufficient evidence instead of guessing.
//  - The recorded run is the level's reference route. It counts as completed only when
//    the recording ended at level complete. No route search has run.
//  - Start delay and end screen are not gameplay: the end screen becomes a Transition
//    segment so it stays in the audit trail and out of the active evidence.
//  - A rejected case file becomes evidence the judge rejects.
#pragma once

#include "case_file.hpp"
#include "dan_analyzer_model.hpp"

#include <algorithm>
#include <cstdint>

namespace geodan::core::casefile {

inline dan::Measurement toMeasurement(const MetricValue& m, dan::EvidenceState state) {
    dan::Measurement out;
    if (m.status != "measured" || m.samples == 0) return out;   // absent
    out.present = true;
    out.value = m.value;
    out.sampleCount = m.samples;
    out.state = state;
    out.source = dan::EvidenceSource::ImageParser;
    return out;
}

inline dan::LevelEvidence caseToEvidence(const CaseFile& c) {
    dan::LevelEvidence level;
    level.levelName = c.levelName;
    if (c.verdict == "rejected") return level;   // capture and parser flags stay false

    const auto state = c.verdict == "trusted" ? dan::EvidenceState::Validated : dan::EvidenceState::Measured;
    level.captureComplete = true;
    level.parserComplete = true;

    level.parser.sourceFrameCount = c.framesTotal;
    level.parser.unclassifiedFrameCount = std::min(c.framesUnsupported, c.framesTotal);
    level.parser.processedFrameCount = c.framesTotal - level.parser.unclassifiedFrameCount;

    // Level summary from the sections, so the judge can cross-check it. Median and 10th
    // percentile cannot be rebuilt from section summaries and are left absent.
    double weightedSum = 0.0, minimum = 0.0;
    std::uint64_t samples = 0;
    bool haveMinimum = false;
    for (const auto& s : c.sections) {
        const auto mean = toMeasurement(s.mean, state);
        if (mean.present) { weightedSum += mean.value * mean.sampleCount; samples += mean.sampleCount; }
        const auto min = toMeasurement(s.minimum, state);
        if (min.present && (!haveMinimum || min.value < minimum)) { minimum = min.value; haveMinimum = true; }
    }
    if (samples > 0 && samples <= 0xFFFFFFFFull) {
        level.parser.clearance.meanPx = {weightedSum / static_cast<double>(samples), static_cast<std::uint32_t>(samples),
                                         state, dan::EvidenceSource::ImageParser, true};
    }
    if (haveMinimum && samples > 0 && samples <= 0xFFFFFFFFull) {
        level.parser.clearance.minimumPx = {minimum, static_cast<std::uint32_t>(samples), state,
                                            dan::EvidenceSource::ImageParser, true};
    }

    std::uint32_t nextIndex = 0;
    for (const auto& s : c.sections) {
        dan::SegmentEvidence seg;
        seg.index = s.index;
        seg.firstSampleIndex = s.firstFrame;
        seg.lastSampleIndex = s.lastFrame;
        seg.phase = dan::SegmentPhase::ActiveGameplay;
        // Like every other measurement, hazard-free is validated only on a trusted session.
        seg.noHazards = s.noHazards && state == dan::EvidenceState::Validated;
        seg.clearance.meanPx = toMeasurement(s.mean, state);
        seg.clearance.medianPx = toMeasurement(s.median, state);
        seg.clearance.minimumPx = toMeasurement(s.minimum, state);
        seg.clearance.percentile10Px = toMeasurement(s.percentile10, state);
        level.segments.push_back(seg);
        nextIndex = s.index + 1;
    }
    if (c.endScreenFrames > 0 && c.framesTotal > c.framesAnalyzed) {
        dan::SegmentEvidence seg;
        seg.index = nextIndex;
        seg.firstSampleIndex = c.framesAnalyzed;
        seg.lastSampleIndex = c.framesTotal - 1;
        seg.phase = dan::SegmentPhase::Transition;
        level.segments.push_back(seg);
    }

    // The recorded run is the reference route. No route search has run.
    dan::SwagRouteEvidence reference;
    reference.routeId = 0;
    reference.kind = dan::RouteKind::Reference;
    reference.outcome = c.stopReason == "level_complete" ? dan::RouteOutcome::Completed : dan::RouteOutcome::Unknown;
    reference.relationToReference = dan::DifficultyRelation::Equal;
    level.routes.push_back(reference);
    level.routeSearch = dan::RouteSearchState::NotRun;
    return level;
}

} // namespace geodan::core::casefile
