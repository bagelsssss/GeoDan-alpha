// Scores recorded sessions: case file -> skill -> Dan through the anchor curve (core/dan_scorer.hpp).
//   dan_cli <session folder>[:video frames] | <case file .json> ...
// A saved case file (case_file_cli output) can be used instead of the session folder, so the
// raw recording can be deleted once its case file is kept. Whole-level runs of the Robtop anchor levels (docs/dan-analyzer-design.md) build the curve;
// include them in the same call as the levels to score. Presses are not an input (A22).
// Output: one line per run (level, verdict, judge, skill, Dan, label, flags), one line per
// level (whole runs only: mean skill, Dan, spread between runs), and, with three or more
// anchor levels, a leave-one-out check that predicts each anchor from the others.
// Exit code: 0 on success, 1 on bad usage, 2 if any session was rejected or not scorable.
#include "core/dan_scorer.hpp"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    if (argc < 2) { std::fprintf(stderr, "usage: dan_cli <session folder>[:video frames] | <case file .json> ...\n"); return 1; }
    using namespace geodan::core;
    std::vector<casefile::CaseFile> cases;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        verdict::Options options;
        const auto colon = arg.rfind(':');
        if (colon != std::string::npos && colon + 1 < arg.size() &&
            arg.find_first_not_of("0123456789", colon + 1) == std::string::npos) {
            options.videoFrames = std::strtoull(arg.c_str() + colon + 1, nullptr, 10);
            arg.resize(colon);
        }
        cases.push_back(casefile::loadCaseInput(arg, options));
    }

    const auto report = dan_score::scoreRuns(cases);
    bool anyFailed = false;

    std::printf("anchors: %zu level(s)%s\n", report.mapping.anchors.size(),
                report.mapping.valid ? (report.mapping.provisional ? " (provisional: one anchor)" : "")
                                     : (" (no mapping: " + report.mapping.reason + ")").c_str());
    for (const auto& r : report.runs) {
        if (!r.scored) {
            anyFailed = true;
            std::printf("%-22s %-9s judge=%-22s not scored (%s)\n", r.level.c_str(), r.verdict.c_str(),
                        r.judgeStatus.c_str(), r.reasons.empty() ? "" : r.reasons[0].c_str());
            continue;
        }
        std::printf("%-22s %-9s judge=%-22s skill %7.4f  Dan %6.2f  %-16s", r.level.c_str(), r.verdict.c_str(),
                    r.judgeStatus.c_str(), r.skill, r.dan, r.label.c_str());
        for (const auto& reason : r.reasons) std::printf("  [%s]", reason.substr(0, reason.find(':')).c_str());
        std::printf("\n");
    }

    if (!report.levels.empty()) std::printf("levels (whole runs only):\n");
    for (const auto& l : report.levels) {
        std::printf("  %-22s %zu run(s)  skill %7.4f  Dan %6.2f  %-16s", l.level.c_str(), l.runs, l.skill, l.dan, l.label.c_str());
        if (l.runs > 1) std::printf("  spread %.2f", l.spread);
        if (l.isAnchor) std::printf("  anchor (estimate %.2f)", l.estimate);
        std::printf("\n");
    }

    if (!report.leaveOneOut.empty()) std::printf("leave-one-out (each anchor predicted from the others):\n");
    for (const auto& o : report.leaveOneOut) {
        if (o.predicted)
            std::printf("  %-22s estimate %5.2f  predicted %6.2f  difference %+.2f\n", o.level.c_str(), o.estimate, o.dan, o.dan - o.estimate);
        else
            std::printf("  %-22s estimate %5.2f  cannot be predicted (%s)\n", o.level.c_str(), o.estimate, o.reason.c_str());
    }
    return anyFailed ? 2 : 0;
}
