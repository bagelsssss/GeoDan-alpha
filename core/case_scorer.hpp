// Interim scorer: turns a case file into a Dan score while the judge cannot yet pass.
//
// This does not replace the judge. The judge (dan_analyzer_model.hpp) needs timing
// windows, Nerves and a route search that nothing produces yet, so it answers
// "insufficient evidence". This scorer gives a number anyway, through the provisional
// difficulty model, and says plainly that it is provisional and why.
//
//  - A rejected case file gets no score.
//  - A degraded case file gets a score with its reasons attached.
//  - A trusted case file also gets a provisional score: the scale is fitted to one
//    anchor, so no score is final until more verified anchors exist (A6).
//
// The label comes from dan::danLabel (five sublevels, lower bound inclusive).
#pragma once

#include "case_to_evidence.hpp"
#include "difficulty_model.hpp"

#include <cmath>
#include <optional>
#include <string>
#include <vector>

namespace geodan::core::scoring {

struct SectionScore {
    std::uint32_t index = 0;
    double raw = 0.0;            // before scaling
    double contribution = 0.0;   // raw times the scale, in Dan units
};

struct Score {
    bool scored = false;
    double value = 0.0;          // the Dan score, 0.00 to 50.00 scale
    double rawTotal = 0.0;
    double scale = 0.0;
    std::string label;           // for example "6th Dan Mid"
    bool provisional = true;
    std::string verdict;         // the case file verdict
    std::string judgeStatus;     // what the judge says about the same evidence
    std::vector<std::string> reasons;
    std::vector<SectionScore> sections;
};

inline std::string danLabelFor(double score) { return dan::danLabel(score); }

inline const char* judgeStatusName(dan::JudgeStatus s) {
    switch (s) {
        case dan::JudgeStatus::Rejected: return "Rejected";
        case dan::JudgeStatus::InsufficientEvidence: return "InsufficientEvidence";
        case dan::JudgeStatus::ValidatedForCalibration: return "ValidatedForCalibration";
    }
    return "Rejected";
}

// The scale that makes a raw total land on a target score, or nothing when the raw total is zero.
inline std::optional<double> fitScale(double rawTotal, double target) {
    if (!(rawTotal > 0.0) || !std::isfinite(rawTotal) || !std::isfinite(target)) return std::nullopt;
    return target / rawTotal;
}

// The scale that puts the mean of several runs' raw totals on a target score (A18). Runs of
// one level differ with how closely each player threads the line, a swag route or memory, so
// the anchor takes the middle of them. Nothing when there are no runs or the mean is zero.
inline std::optional<double> fitScaleToMeanOfRuns(const std::vector<double>& rawTotals, double target) {
    if (rawTotals.empty()) return std::nullopt;
    double sum = 0.0;
    for (const double raw : rawTotals) {
        if (!std::isfinite(raw) || raw < 0.0) return std::nullopt;
        sum += raw;
    }
    return fitScale(sum / static_cast<double>(rawTotals.size()), target);
}

inline Score scoreCase(const casefile::CaseFile& c, double scale = difficulty::kScale) {
    Score out;
    out.scale = scale;
    out.verdict = c.verdict;
    out.judgeStatus = judgeStatusName(dan::judge(casefile::caseToEvidence(c)).status);

    if (c.verdict == "rejected") {
        for (const auto& f : c.findings)
            if (f.severity == "rejected") out.reasons.push_back("rejected: " + f.code);
        if (out.reasons.empty()) out.reasons.push_back("rejected");
        return out;
    }
    if (c.sections.empty()) { out.reasons.push_back("no_sections"); return out; }

    for (const auto& s : c.sections) {
        ii_analyzer::Section section;
        section.presses = static_cast<std::uint32_t>(s.presses[0] + s.presses[1]);
        section.closeApproaches = s.closeApproaches;
        SectionScore part;
        part.index = s.index;
        part.raw = difficulty::sectionRaw(section);
        part.contribution = scale * part.raw;
        out.rawTotal += part.raw;
        out.sections.push_back(part);
    }
    out.value = scale * out.rawTotal;
    out.label = danLabelFor(out.value);
    out.scored = true;
    out.provisional = true;
    out.reasons.push_back("provisional_calibration: one anchor, press weight is a guess");
    if (c.verdict == "degraded") {
        std::string codes;
        for (const auto& f : c.findings)
            if (f.severity == "degraded") codes += (codes.empty() ? "" : ",") + f.code;
        out.reasons.push_back("degraded_evidence: " + codes);
    }
    return out;
}

} // namespace geodan::core::scoring
