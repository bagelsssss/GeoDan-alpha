// Tests for the interim case scorer.
#include "core/case_scorer.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>

using namespace geodan::core;
using namespace geodan::core::scoring;
namespace dm = geodan::core::difficulty;

namespace {

casefile::CaseFile makeCase(const std::string& verdict) {
    casefile::CaseFile c;
    c.levelName = "T";
    c.stopReason = "level_complete";
    c.fps = 60; c.width = 360; c.height = 1080;
    c.framesTotal = c.framesAnalyzed = 600;
    c.verdict = verdict;
    casefile::CaseSection a, b;
    a.index = 0; a.firstFrame = 0; a.lastFrame = 299;
    a.presses = {30, 0}; a.closeApproaches = {1, 1, 1};
    b.index = 1; b.firstFrame = 300; b.lastFrame = 599;
    b.presses = {20, 13}; b.closeApproaches = {0, 1, 1};
    c.sections = {a, b};
    return c;
}

bool has(const Score& s, const std::string& prefix) {
    for (const auto& r : s.reasons) if (r.rfind(prefix, 0) == 0) return true;
    return false;
}

} // namespace

int main() {
    // The anchor's own totals (1/2/2 close approaches, 63 presses) land on 6.50 by construction.
    {
        const auto s = scoreCase(makeCase("trusted"));
        assert(s.scored && std::abs(s.value - 6.50) < 1e-9);
        assert(s.label == "6th Dan Mid" && s.provisional && s.verdict == "trusted");
        assert(has(s, "provisional_calibration"));
        assert(!has(s, "degraded_evidence"));
        // Section contributions are additive and add up to the score.
        double sum = 0.0;
        for (const auto& p : s.sections) sum += p.contribution;
        assert(s.sections.size() == 2 && std::abs(sum - s.value) < 1e-9);
        assert(std::abs(s.rawTotal * s.scale - s.value) < 1e-9);
        // Both players' presses count.
        assert(s.sections[1].raw == dm::kPressWeight * 33 + 2.0 + 1.0);
    }

    // Degraded keeps its reasons; the number is the same as for trusted evidence.
    {
        auto c = makeCase("degraded");
        c.findings.push_back({"degraded", "level_not_finished", "x"});
        c.findings.push_back({"degraded", "no_states", "y"});
        c.findings.push_back({"note", "start_delay", "z"});
        const auto s = scoreCase(c);
        assert(s.scored && std::abs(s.value - 6.50) < 1e-9);
        assert(has(s, "degraded_evidence: level_not_finished,no_states"));
    }

    // Rejected gets no score and says why.
    {
        casefile::CaseFile c;
        c.verdict = "rejected";
        c.findings.push_back({"rejected", "video_frame_mismatch", "x"});
        const auto s = scoreCase(c);
        assert(!s.scored && s.label.empty() && s.judgeStatus == "Rejected");
        assert(has(s, "rejected: video_frame_mismatch"));
    }

    // No sections means no score.
    {
        auto c = makeCase("trusted");
        c.sections.clear();
        const auto s = scoreCase(c);
        assert(!s.scored && has(s, "no_sections"));
    }

    // Mutation: removing a section, a press or a close approach changes the score.
    {
        const auto base = scoreCase(makeCase("trusted")).value;
        auto fewer = makeCase("trusted");
        fewer.sections.pop_back();
        assert(scoreCase(fewer).value < base);
        auto fewerPress = makeCase("trusted");
        fewerPress.sections[0].presses[0] -= 10;
        assert(scoreCase(fewerPress).value < base);
        auto moreClose = makeCase("trusted");
        moreClose.sections[0].closeApproaches[0] += 1;
        assert(scoreCase(moreClose).value > base);
    }

    // A custom scale, and fitting one to an anchor.
    {
        const auto c = makeCase("trusted");
        const auto s = scoreCase(c);
        const auto fit = fitScale(s.rawTotal, 9.0);
        assert(fit && std::abs(scoreCase(c, *fit).value - 9.0) < 1e-9);
        assert(!fitScale(0.0, 6.5) && !fitScale(-1.0, 6.5));
        // A18: the mean of runs lands on the target; the runs land above and below it.
        const auto mean = fitScaleToMeanOfRuns({34.0, 40.25}, 6.50);
        assert(mean && std::abs(*mean * (34.0 + 40.25) / 2.0 - 6.50) < 1e-9);
        assert(*mean * 40.25 > 6.50 && *mean * 34.0 < 6.50);
        assert(!fitScaleToMeanOfRuns({}, 6.5) && !fitScaleToMeanOfRuns({0.0, 0.0}, 6.5));
        assert(!fitScaleToMeanOfRuns({-1.0, 5.0}, 6.5));
    }

    // Labels follow the five sublevels (see test_dan_analyzer_model for the full set).
    assert(danLabelFor(6.50) == "6th Dan Mid");
    assert(danLabelFor(6.00) == "6th Dan Low" && danLabelFor(6.19) == "6th Dan Low");
    assert(danLabelFor(6.20) == "6th Dan Mid/Low");
    assert(danLabelFor(6.65) == "6th Dan Mid/High");
    assert(danLabelFor(1.00) == "1st Dan Low" && danLabelFor(10.50) == "10th Dan Mid");
    assert(danLabelFor(11.50) == "Alpha Dan Mid" && danLabelFor(19.50) == "Iota Dan Mid");
    assert(danLabelFor(20.01) == "Kappa" && danLabelFor(50.0) == "Kappa");
    assert(danLabelFor(0.99) == "Below 1st Dan" && danLabelFor(50.01) == "Above 50.00");

    // The judge's view travels with the score: nothing here can pass it yet.
    assert(scoreCase(makeCase("trusted")).judgeStatus == "InsufficientEvidence");

    std::puts("Case scorer tests passed");
    return 0;
}
