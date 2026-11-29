// GeoDan skill solver (Dan Analyzer, step 2 of docs/skill-scorer-design.md). Portable, no Geode.
//
// It turns a case file's per-section clearance histograms into one number, the skill a
// model player needs to survive the run. Presses are NOT an input: adding clicks without
// changing the clearance changes nothing (the user's decision, bug log A22).
//
// Model: a frame with clearance c asks for precision d(c) = kReferencePx / max(c, kFloorPx).
// A section's demand is the power mean of its frames' demands. The run's skill is the power
// mean of the section demands, weighted by each section's share of the frames:
//
//     skill = ( sum_i W_i * D_i^k )^(1/k)
//
// This is the closed form of "survive every section" (a product of per-section survival
// chances base^((D_i/s)^k)) solved for s, up to a constant factor that depends on the target
// survival chance. That factor is absorbed by the later mapping onto the Dan scale, so it is
// not a parameter here. A large k makes one pinched stretch count far more than a long easy
// one, and the weights sum to 1, so repeating a level's sections leaves the skill unchanged.
//
// This is not a Dan value. The mapping to the 0.00 to 50.00 scale is step 3.
#pragma once

#include "case_file.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace geodan::core::skill {

// All provisional. They are fitted on anchors later (design questions 1, 3 and 4).
inline constexpr double kExponent = 4.0;        // k: how much one hard stretch outweighs easy ones
inline constexpr double kReferencePx = 40.0;    // a 40 px gap has demand 1
inline constexpr double kFloorPx = 1.0;         // a gap under 1 px is treated as 1 px

// The clearance a frame in each histogram bin is taken to have (reference pixels). Bins are
// ii_analyzer::kClearanceEdgesPx plus an open last bin: under 5, 10, 20, 40, 80, 160, 160+.
inline constexpr std::array<double, ii_analyzer::kClearanceBins> kBinClearancePx = {2.5, 7.5, 15.0, 30.0, 60.0, 120.0, 200.0};

inline double frameDemand(double clearancePx) {
    return kReferencePx / std::max(clearancePx, kFloorPx);
}

struct Params {
    double exponent = kExponent;               // across sections
    double withinSectionExponent = kExponent;  // across the frames of one section
};

struct SectionDemand {
    std::uint32_t index = 0;
    std::uint64_t frames = 0;   // frames that count: measured frames, or all frames of a hazard-free section
    double demand = 0.0;        // 0 for a hazard-free section
    bool noHazards = false;
};

struct Result {
    bool valid = false;
    std::string reason;         // set when not valid: case_rejected, no_histogram, no_measured_sections
    double skill = 0.0;
    // The run did not reach the level's end (stop reason is not level_complete). It is scored
    // over the sections it reached and must not be used to fit anchors (A23).
    bool partial = false;
    std::uint64_t framesUsed = 0;
    std::uint32_t sectionsUsed = 0, sectionsSkipped = 0;   // skipped: no measured clearance and not hazard-free
    std::vector<SectionDemand> sections;
};

inline double powerMean(const std::vector<std::pair<double, double>>& weightedValues, double exponent) {
    double weightSum = 0.0, acc = 0.0;
    for (const auto& [weight, value] : weightedValues) {
        weightSum += weight;
        acc += weight * std::pow(value, exponent);
    }
    return weightSum > 0.0 ? std::pow(acc / weightSum, 1.0 / exponent) : 0.0;
}

inline Result solve(const casefile::CaseFile& c, const Params& params = {}) {
    Result r;
    r.partial = c.stopReason != "level_complete";
    if (c.verdict == "rejected") { r.reason = "case_rejected"; return r; }
    for (const auto& s : c.sections)
        if (!s.histogramKnown) { r.reason = "no_histogram"; return r; }

    std::vector<std::pair<double, double>> perSection;   // (frames, demand)
    for (const auto& s : c.sections) {
        SectionDemand d;
        d.index = s.index;
        d.noHazards = s.noHazards;
        std::uint64_t measured = 0;
        for (const auto n : s.histogram) measured += n;
        if (s.noHazards) {
            d.frames = s.lastFrame - s.firstFrame + 1;
            d.demand = 0.0;
        } else if (measured == 0) {
            ++r.sectionsSkipped;
            continue;
        } else {
            std::vector<std::pair<double, double>> frames;
            for (std::size_t b = 0; b < s.histogram.size(); ++b)
                if (s.histogram[b] > 0) frames.emplace_back(static_cast<double>(s.histogram[b]), frameDemand(kBinClearancePx[b]));
            d.frames = measured;
            d.demand = powerMean(frames, params.withinSectionExponent);
        }
        r.framesUsed += d.frames;
        ++r.sectionsUsed;
        perSection.emplace_back(static_cast<double>(d.frames), d.demand);
        r.sections.push_back(d);
    }
    if (r.sectionsUsed == 0) { r.reason = "no_measured_sections"; return r; }
    r.skill = powerMean(perSection, params.exponent);
    r.valid = true;
    return r;
}

} // namespace geodan::core::skill
