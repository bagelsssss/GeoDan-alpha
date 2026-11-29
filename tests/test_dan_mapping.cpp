// Tests for core/dan_mapping.hpp (docs/skill-scorer-design.md, test 7 and the anchor rules).
#include "dan_mapping.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>

using namespace geodan::core;
using danmap::AnchorRun;

namespace {
bool near(double a, double b, double eps = 1e-9) { return std::abs(a - b) < eps * std::max(1.0, std::abs(b)); }

casefile::CaseFile jumperCase(const char* level, std::size_t bin, const char* stop = "level_complete") {
    casefile::CaseFile c;
    c.verdict = "trusted"; c.levelName = level; c.stopReason = stop;
    casefile::CaseSection s;
    s.firstFrame = 0; s.lastFrame = 299; s.histogramKnown = true; s.histogram[bin] = 300;
    s.mean = {50.0, 300, "measured"};
    c.sections.push_back(s);
    return c;
}
} // namespace

int main() {
    // The table: 22 unique levels, the values the user gave, lookup ignores case and spacing.
    {
        assert(danmap::kRobtopAnchors.size() == 22);
        for (std::size_t i = 0; i < 22; ++i)
            for (std::size_t j = i + 1; j < 22; ++j)
                assert(danmap::normalizeName(danmap::kRobtopAnchors[i].level) != danmap::normalizeName(danmap::kRobtopAnchors[j].level));
        assert(*danmap::robtopEstimate("Jumper") == 2.30 && *danmap::robtopEstimate("  deadlocked ") == 6.50);
        assert(*danmap::robtopEstimate("CLUBSTEP") == 5.50 && *danmap::robtopEstimate("Can't  Let Go") == 2.10);
        assert(*danmap::robtopEstimate("Theory of Everything") == 3.80);
        assert(*danmap::robtopEstimate("Theory of Everything 2") == 5.90);
        assert(!danmap::robtopEstimate("Some User Level") && !danmap::robtopEstimate("unknown"));
    }

    // No anchors: no mapping.
    {
        const auto m = danmap::fit({});
        assert(!m.valid && m.reason == "no_anchors" && m.toDan(1.0) == 0.0);
    }

    // One anchor: a power law through it, provisional, passes through the anchor exactly.
    {
        const auto m = danmap::fit({{"Jumper", 2.30, 0.6}});
        assert(m.valid && m.provisional && m.anchors.size() == 1);
        assert(near(m.toDan(0.6), 2.30));
        assert(near(m.toDan(1.2), 2.30 * std::pow(2.0, danmap::kDefaultSlope)));
        assert(m.toDan(0.0) == 0.0 && m.toDan(-1.0) == 0.0);
    }

    // Several anchors: passes through each exactly, monotone between, not provisional.
    {
        const std::vector<AnchorRun> runs = {{"Clubstep", 5.50, 3.0}, {"Stereo Madness", 1.20, 0.3}, {"Jumper", 2.30, 0.6}, {"Deadlocked", 6.50, 4.5}};
        const auto m = danmap::fit(runs);
        assert(m.valid && !m.provisional && m.anchors.size() == 4);
        assert(m.anchors[0].level == "Stereo Madness" && m.anchors[3].level == "Deadlocked");   // sorted by skill
        for (const auto& r : runs) assert(near(m.toDan(r.skill), r.estimateDan));
        double previous = 0.0;
        for (double s = 0.05; s < 20.0; s *= 1.07) { const double d = m.toDan(s); assert(d > previous); previous = d; }
        // Between two anchors the value lies between their Dans.
        assert(m.toDan(1.5) > 2.30 && m.toDan(1.5) < 5.50);
    }

    // Past the end anchors the slope continues, clamped to [kMinSlope, kMaxSlope].
    {
        // Steep end segment: 1.0 -> 1.0 and 2.0 -> 16.0 has slope 4, clamped to 2 above the top.
        const auto steep = danmap::fit({{"A", 1.0, 1.0}, {"B", 16.0, 2.0}});
        assert(near(steep.toDan(4.0), 16.0 * std::pow(2.0, danmap::kMaxSlope)));
        // Flat end segment: 1.0 -> 1.0 and 2.0 -> 1.1 has slope < 0.5, clamped to 0.5 below the bottom.
        const auto flat = danmap::fit({{"A", 1.0, 1.0}, {"B", 1.1, 2.0}});
        assert(near(flat.toDan(0.5), 1.0 * std::pow(0.5, danmap::kMinSlope)));
    }

    // Runs of one level are averaged; two estimates for one level are refused.
    {
        const auto m = danmap::fit({{"Jumper", 2.30, 0.5}, {"jumper", 2.30, 0.7}, {"Clubstep", 5.50, 3.0}});
        assert(m.valid && m.anchors.size() == 2 && m.anchors[0].runs == 2 && near(m.anchors[0].skill, 0.6));
        const auto bad = danmap::fit({{"Jumper", 2.30, 0.5}, {"Jumper", 2.40, 0.7}});
        assert(!bad.valid && bad.reason.rfind("conflicting_estimates_for_", 0) == 0);
    }

    // A harder level with an equal or lower skill: no monotone curve, and the levels are named.
    {
        const auto m = danmap::fit({{"Jumper", 2.30, 1.0}, {"Clubstep", 5.50, 0.8}});
        assert(!m.valid && m.reason == "anchors_not_monotone_Clubstep_and_Jumper" && m.anchors.empty());
        assert(!danmap::fit({{"Jumper", 2.30, 1.0}, {"Cycles", 3.20, 1.0}}).valid);
        assert(!danmap::fit({{"Jumper", 2.30, 0.0}}).valid);
    }

    // A case file becomes an anchor run only when whole, scorable and in the table.
    {
        std::string why;
        const auto run = danmap::anchorRunFrom(jumperCase("Jumper", 4), &why);
        assert(run && run->level == "Jumper" && run->estimateDan == 2.30 && run->skill > 0.0);
        assert(!danmap::anchorRunFrom(jumperCase("My Level", 4), &why) && why == "level_not_in_anchor_table");
        assert(!danmap::anchorRunFrom(jumperCase("Jumper", 4, "player_died"), &why) && why == "partial_run");
        auto rejected = jumperCase("Jumper", 4);
        rejected.verdict = "rejected";
        assert(!danmap::anchorRunFrom(rejected, &why) && why == "not_scorable");
    }

    std::puts("Dan mapping tests passed");
    return 0;
}
