// Portable test for the skillset tag classifier. Build:
// g++ -std=c++20 -Wall -Wextra -Werror -pthread -Icore -I. tests/test_skillset_tags.cpp
#include "skillset_tags.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <sstream>

using namespace geodan::core::skillset;

static const TagResult& get(const Result& r, Tag t) { return r.tags[static_cast<std::size_t>(t)]; }
static bool near(double a, double b) { return std::fabs(a - b) < 1e-6; }

static Facts framesOf(const std::vector<std::pair<std::string, double>>& modes, SpeedClass speed = SpeedClass::Normal, bool dual = false) {
    Facts f;
    for (const auto& m : modes) {
        Frame fr;
        fr.mode = m.first;
        fr.dtSeconds = m.second;
        fr.speed = speed;
        fr.dual = dual;
        f.frames.push_back(fr);
    }
    return f;
}

int main() {
    assert(kTagCount == 29);
    assert(std::string(tagName(Tag::Xl)) == "XL" && std::string(tagName(Tag::Overall)) == "Overall");
    assert(std::string(tagName(Tag::NerveControl)) == "Nerve Control" && std::string(tagName(Tag::Ufo)) == "UFO");

    // Carries and gamemode tags: 60 s cube, 30 s wave, 5 s ship (5.3% of 95 s, under the 10% rule).
    {
        auto r = classify(framesOf({{"cube", 60}, {"wave", 30}, {"ship", 5}}));
        assert(r.tags.size() == kTagCount);
        assert(near(r.durationSeconds, 95));
        assert(r.primaryCarry == "Cube" && r.carries.size() == 3 && r.carries[1].name == "Wave");
        assert(near(r.carries[0].share, 60.0 / 95.0));
        assert(get(r, Tag::Cube).present && get(r, Tag::Cube).basis == Basis::Measured);
        assert(get(r, Tag::Wave).present);
        assert(!get(r, Tag::Ship).present && near(get(r, Tag::Ship).value, 5.0 / 95.0));
        assert(!get(r, Tag::Duals).present);
        assert(!get(r, Tag::Overall).present);   // another tag is present
    }

    // Length (owner, 2026-12-02): XL from 2 minutes, XXL from 3 minutes, one class per level.
    {
        auto r = classify(framesOf({{"cube", 130}}));
        assert(get(r, Tag::Xl).present && get(r, Tag::Xl).basis == Basis::Provisional);
        assert(!get(r, Tag::Xxl).present && get(r, Tag::Xxl).basis == Basis::Provisional);
        assert(!get(classify(framesOf({{"cube", 119}})), Tag::Xl).present);
        auto x = classify(framesOf({{"cube", 200}}));
        assert(get(x, Tag::Xxl).present && !get(x, Tag::Xl).present);
        auto edge = classify(framesOf({{"cube", 180}}));
        assert(get(edge, Tag::Xxl).present && !get(edge, Tag::Xl).present);
        // With no XXL length configured the tag is not measured and XL has no upper end.
        Thresholds th;
        th.xxlSeconds.reset();
        auto n = classify(framesOf({{"cube", 200}}), th);
        assert(get(n, Tag::Xl).present && !get(n, Tag::Xxl).present && get(n, Tag::Xxl).basis == Basis::NotMeasured);
    }

    // Speed: all time at 4x is Fast-Paced, not Slow-Paced; all at 1x is the reverse.
    {
        auto fast = classify(framesOf({{"cube", 20}}, SpeedClass::Quadruple));
        assert(get(fast, Tag::FastPaced).present && !get(fast, Tag::SlowPaced).present);
        auto slow = classify(framesOf({{"cube", 20}}, SpeedClass::Normal));
        assert(get(slow, Tag::SlowPaced).present && !get(slow, Tag::FastPaced).present);
        auto mid = classify(framesOf({{"cube", 20}}, SpeedClass::Double));
        assert(!get(mid, Tag::FastPaced).present && !get(mid, Tag::SlowPaced).present);
    }

    // Duals: share of frames with a second player.
    {
        auto r = classify(framesOf({{"cube", 10}}, SpeedClass::Double, true));
        assert(get(r, Tag::Duals).present && near(get(r, Tag::Duals).value, 1.0));
    }

    // High CPS: 10 presses per second for 10 s is present; 2 per second is not.
    {
        Facts busy = framesOf({{"cube", 10}});
        for (int i = 0; i < 100; ++i) busy.pressSeconds.push_back(i * 0.1);
        auto r = classify(busy);
        assert(get(r, Tag::HighCps).present && r.peakPressesPerSecond >= 10);
        Facts calm = framesOf({{"cube", 10}});
        for (int i = 0; i < 20; ++i) calm.pressSeconds.push_back(i * 0.5);
        auto r2 = classify(calm);
        assert(!get(r2, Tag::HighCps).present && r2.peakPressesPerSecond <= 3);
    }

    // Tags with no evidence stay NotMeasured and absent.
    {
        auto r = classify(framesOf({{"cube", 30}}));
        for (Tag t : {Tag::Learny, Tag::Memory, Tag::Gimmicky, Tag::Mirror, Tag::Bossfight, Tag::Flow, Tag::Timings,
                      Tag::Chokepoints, Tag::NerveControl, Tag::Unbalanced, Tag::Clicksync, Tag::Circles,
                      Tag::OldSwing, Tag::NewSwing, Tag::TwoP}) {
            assert(!get(r, t).present && get(r, t).basis == Basis::NotMeasured);
        }
    }

    // No active time: Overall only.
    {
        auto r = classify(Facts{});
        assert(r.primaryCarry.empty() && get(r, Tag::Overall).present && r.secondary.empty());
    }

    // Speed classes.
    assert(nearestSpeed(250) == SpeedClass::Slow && nearestSpeed(311) == SpeedClass::Normal);
    assert(nearestSpeed(390) == SpeedClass::Double && nearestSpeed(470) == SpeedClass::Triple);
    assert(nearestSpeed(580) == SpeedClass::Quadruple);

    // Loader: 3 s of cube at 1x (idle first, then moving 311.58 units/s), one press while moving.
    {
        std::ostringstream frames, states, inputs;
        frames << "sequence,timestamp_ns,delta_ns,missed_intervals,write_status\n";
        states << "sequence,mode,upside_down,gravity,world_x,world_y,mode_p2,world_x_p2,world_y_p2\n";
        const double step = 1.0 / 60.0;
        double x = 4000;
        for (int i = 0; i < 240; ++i) {
            const double t = i * step;
            frames << i << "," << static_cast<std::uint64_t>(t * 1e9) << ",0,0,written\n";
            if (i >= 30) x += 311.58 * step;   // idle for the first half second
            states << i << ",cube,0,0.958,"<< x << ",105,,,\n";
        }
        inputs << "time_ns,down,button,player1\n" << 1500000000ull << ",1,1,1\n" << 1600000000ull << ",0,1,1\n";
        Facts f;
        std::string err;
        assert(loadFacts(frames.str(), states.str(), inputs.str(), f, err));
        assert(f.frames.size() > 150 && f.frames.size() < 215);   // idle frames dropped
        for (const auto& fr : f.frames) assert(fr.speed == SpeedClass::Normal && fr.mode == "cube" && !fr.dual);
        assert(f.pressSeconds.size() == 1);
        assert(f.pressSeconds[0] > 0.9 && f.pressSeconds[0] < 1.1);   // 1.5 s minus the 0.5 s idle start
        auto r = classify(f);
        assert(r.durationSeconds > 2.5 && r.durationSeconds < 3.6 && r.primaryCarry == "Cube");
    }

    // Loader errors.
    {
        Facts f;
        std::string err;
        assert(!loadFacts("bad\n", "sequence,mode,\n", "time_ns,down,button,player1\n", f, err) && err == "frames_header_invalid");
        assert(!loadFacts("sequence,timestamp_ns\n", "bad\n", "time_ns,down,button,player1\n", f, err) && err == "states_header_invalid");
        assert(!loadFacts("sequence,timestamp_ns\n", "sequence,mode,\n", "nope\n", f, err) && err == "inputs_header_invalid");
        assert(loadFacts("sequence,timestamp_ns\n", "sequence,mode,\n", "time_ns,down,button,player1\n", f, err) && f.frames.empty());
    }

    std::puts("Skillset tag tests passed");
    return 0;
}
