// Scores recorded sessions through the case file and the interim scorer.
//   dan_cli [--fit <score>] <session>[:video frames] [<session>[:video frames] ...]
// --fit prints, for each level with several runs, the scale that puts the mean of the runs'
// raw totals on <score> and what each run would score with it (A18). It changes nothing.
// Each session gives one line: level, verdict, judge status, raw total, score and label.
// When several sessions are runs of the same level, the spread between them is printed,
// because a stable model should score them close together.
// Exit code: 0 on success, 1 on bad usage, 2 if any session was rejected.
#include "core/case_scorer.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    if (argc < 2) { std::fprintf(stderr, "usage: dan_cli [--fit <score>] <session>[:video frames] ...\n"); return 1; }
    using namespace geodan::core;
    std::map<std::string, std::vector<double>> byLevel, rawByLevel;
    bool anyRejected = false;
    double fitTarget = 0.0;
    int first = 1;
    if (std::string(argv[1]) == "--fit") {
        if (argc < 4) { std::fprintf(stderr, "usage: dan_cli --fit <score> <session> ...\n"); return 1; }
        char* end = nullptr;
        fitTarget = std::strtod(argv[2], &end);
        if (end == argv[2] || *end != '\0' || !(fitTarget > 0.0)) { std::fprintf(stderr, "bad --fit score\n"); return 1; }
        first = 3;
    }
    for (int i = first; i < argc; ++i) {
        std::string arg = argv[i];
        verdict::Options options;
        const auto colon = arg.rfind(':');
        if (colon != std::string::npos && colon + 1 < arg.size() &&
            arg.find_first_not_of("0123456789", colon + 1) == std::string::npos) {
            options.videoFrames = std::strtoull(arg.c_str() + colon + 1, nullptr, 10);
            arg.resize(colon);
        }
        const auto file = casefile::buildCaseFile(arg, options);
        const auto score = scoring::scoreCase(file);
        if (!score.scored) {
            anyRejected = true;
            std::printf("%-12s %-9s judge=%-22s not scored (%s)\n", file.levelName.c_str(), file.verdict.c_str(),
                        score.judgeStatus.c_str(), score.reasons.empty() ? "" : score.reasons[0].c_str());
            continue;
        }
        std::printf("%-12s %-9s judge=%-22s raw %7.3f  score %6.2f  %s%s\n", file.levelName.c_str(), file.verdict.c_str(),
                    score.judgeStatus.c_str(), score.rawTotal, score.value, score.label.c_str(),
                    score.provisional ? "  (provisional)" : "");
        byLevel[file.levelName].push_back(score.value);
        rawByLevel[file.levelName].push_back(score.rawTotal);
    }
    for (const auto& entry : byLevel) {
        if (entry.second.size() < 2) continue;
        const auto [lo, hi] = std::minmax_element(entry.second.begin(), entry.second.end());
        std::printf("%s: %zu runs, scores %.2f to %.2f, spread %.2f\n", entry.first.c_str(), entry.second.size(), *lo, *hi, *hi - *lo);
    }
    if (fitTarget > 0.0) {
        for (const auto& entry : rawByLevel) {
            const auto scale = scoring::fitScaleToMeanOfRuns(entry.second, fitTarget);
            if (!scale) { std::printf("%s: cannot fit (no runs or zero raw total)\n", entry.first.c_str()); continue; }
            std::printf("%s: fit to mean of %zu run(s) = %.2f: scale %.6f (current %.6f); runs would score", entry.first.c_str(),
                        entry.second.size(), fitTarget, *scale, difficulty::kScale);
            for (const double raw : entry.second) std::printf(" %.2f", raw * *scale);
            std::printf("\n");
        }
    }
    return anyRejected ? 2 : 0;
}
