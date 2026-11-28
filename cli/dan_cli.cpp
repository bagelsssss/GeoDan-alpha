// Scores recorded sessions through the case file and the interim scorer.
//   dan_cli <session>[:video frames] [<session>[:video frames] ...]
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
    if (argc < 2) { std::fprintf(stderr, "usage: dan_cli <session>[:video frames] ...\n"); return 1; }
    using namespace geodan::core;
    std::map<std::string, std::vector<double>> byLevel;
    bool anyRejected = false;
    for (int i = 1; i < argc; ++i) {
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
    }
    for (const auto& entry : byLevel) {
        if (entry.second.size() < 2) continue;
        const auto [lo, hi] = std::minmax_element(entry.second.begin(), entry.second.end());
        std::printf("%s: %zu runs, scores %.2f to %.2f, spread %.2f\n", entry.first.c_str(), entry.second.size(), *lo, *hi, *hi - *lo);
    }
    return anyRejected ? 2 : 0;
}
