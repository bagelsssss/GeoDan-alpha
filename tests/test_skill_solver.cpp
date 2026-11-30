// Tests for core/skill_solver.hpp: the design's tests 1 to 6 (docs/skill-scorer-design.md).
#include "skill_solver.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>

using namespace geodan::core;
using casefile::CaseFile;
using casefile::CaseSection;
using Histogram = std::array<std::uint32_t, ii_analyzer::kClearanceBins>;

namespace {

CaseSection section(std::uint32_t index, const Histogram& histogram) {
    CaseSection s;
    s.index = index;
    s.firstFrame = static_cast<std::uint64_t>(index) * 300;
    s.lastFrame = s.firstFrame + 299;
    s.histogramKnown = true;
    s.histogram = histogram;
    std::uint32_t samples = 0;
    for (const auto n : histogram) samples += n;
    if (samples > 0) s.mean = {50.0, samples, "measured"};
    return s;
}

CaseFile makeCase(std::vector<CaseSection> sections, const char* stopReason = "level_complete") {
    CaseFile c;
    c.verdict = "trusted";
    c.stopReason = stopReason;
    c.sections = std::move(sections);
    return c;
}

// 300 frames, all in one bin.
Histogram allIn(std::size_t bin, std::uint32_t frames = 300) {
    Histogram h{};
    h[bin] = frames;
    return h;
}

bool near(double a, double b) { return std::abs(a - b) < 1e-9 * std::max(1.0, std::abs(b)); }

} // namespace

int main() {
    // Frame demand: 1 at the reference gap, doubling as the gap halves, floored at 1 px.
    assert(near(skill::frameDemand(40.0), 1.0) && near(skill::frameDemand(20.0), 2.0));
    assert(near(skill::frameDemand(0.0), skill::kReferencePx) && near(skill::frameDemand(0.3), skill::kReferencePx));

    // A uniform run has the skill of its single demand, whatever the number of sections.
    {
        const auto one = skill::solve(makeCase({section(0, allIn(4))}));
        assert(one.valid && near(one.skill, skill::frameDemand(60.0)));
        const auto many = skill::solve(makeCase({section(0, allIn(4)), section(1, allIn(4)), section(2, allIn(4))}));
        assert(near(many.skill, one.skill));
    }

    // Test 1: presses do not enter the score.
    {
        auto a = makeCase({section(0, allIn(5)), section(1, allIn(3))});
        auto b = a;
        for (auto& s : b.sections) { s.presses = {250, 0}; s.releases = {250, 0}; }
        b.presses = {500, 0};
        assert(near(skill::solve(a).skill, skill::solve(b).skill));
    }

    // Test 2: repeating the sections leaves the skill unchanged (weights are shares).
    {
        const auto base = makeCase({section(0, allIn(5)), section(1, allIn(3)), section(2, allIn(4, 150))});
        auto doubled = base;
        for (const auto& s : base.sections) { auto copy = s; copy.index += 3; doubled.sections.push_back(copy); }
        assert(near(skill::solve(base).skill, skill::solve(doubled).skill));
    }

    // Test 3: a tighter gap in one section raises the skill; a tighter gap raises it more.
    {
        const double easy = skill::solve(makeCase({section(0, allIn(5)), section(1, allIn(5))})).skill;
        const double tight = skill::solve(makeCase({section(0, allIn(5)), section(1, allIn(3))})).skill;
        const double tighter = skill::solve(makeCase({section(0, allIn(5)), section(1, allIn(1))})).skill;
        assert(easy < tight && tight < tighter);
    }

    // Test 4: a long easy run scores below a short run with a tight gap, and a few tight frames
    // among many open ones outweigh the open frames.
    {
        std::vector<CaseSection> longEasy;
        for (std::uint32_t i = 0; i < 40; ++i) longEasy.push_back(section(i, allIn(5)));
        const double easy = skill::solve(makeCase(longEasy)).skill;
        const double shortTight = skill::solve(makeCase({section(0, allIn(0))})).skill;
        assert(easy < shortTight);
        Histogram pinch = allIn(5, 290);
        pinch[0] = 10;
        const double pinched = skill::solve(makeCase({section(0, pinch)})).skill;
        assert(pinched > 5.0 * easy);
    }

    // Test 5: a hazard-free section adds no demand and is not an error; it dilutes the run.
    {
        auto withFree = makeCase({section(0, allIn(3)), section(1, Histogram{})});
        withFree.sections[1].noHazards = true;
        withFree.sections[1].mean = {};
        const auto r = skill::solve(withFree);
        assert(r.valid && r.sectionsUsed == 2 && r.sections[1].noHazards && r.sections[1].demand == 0.0);
        const double without = skill::solve(makeCase({section(0, allIn(3))})).skill;
        assert(r.skill < without);
        // Weighted by frames: one hazard-free section of equal length gives skill / 2^(1/k).
        assert(near(r.skill, without * std::pow(0.5, 1.0 / skill::kExponent)));
    }

    // A section with no measured clearance that is not hazard-free is skipped, and counted.
    {
        auto c = makeCase({section(0, allIn(3)), section(1, Histogram{})});
        const auto r = skill::solve(c);
        assert(r.valid && r.sectionsUsed == 1 && r.sectionsSkipped == 1);
        assert(near(r.skill, skill::solve(makeCase({section(0, allIn(3))})).skill));
    }

    // Test 6: a partial run is flagged; a finished one is not.
    {
        assert(!skill::solve(makeCase({section(0, allIn(3))})).partial);
        const auto quit = skill::solve(makeCase({section(0, allIn(3))}, "user_quit"));
        assert(quit.valid && quit.partial);
        const auto died = skill::solve(makeCase({section(0, allIn(3))}, "player_died"));
        assert(died.partial);
    }

    // Cases that cannot be scored say why.
    {
        auto rejected = makeCase({section(0, allIn(3))});
        rejected.verdict = "rejected";
        assert(!skill::solve(rejected).valid && skill::solve(rejected).reason == "case_rejected");
        auto old = makeCase({section(0, allIn(3))});
        old.sections[0].histogramKnown = false;
        assert(skill::solve(old).reason == "no_histogram");
        assert(skill::solve(makeCase({})).reason == "no_measured_sections");
        assert(skill::solve(makeCase({section(0, Histogram{})})).reason == "no_measured_sections");
    }

    // The exponent matters: a larger k lets one hard stretch count for more.
    {
        const auto c = makeCase({section(0, allIn(5)), section(1, allIn(2))});
        skill::Params low, high;
        low.exponent = low.withinSectionExponent = 2.0;
        high.exponent = high.withinSectionExponent = 8.0;
        assert(skill::solve(c, low).skill < skill::solve(c, high).skill);
    }

    std::puts("Skill solver tests passed");
    return 0;
}
