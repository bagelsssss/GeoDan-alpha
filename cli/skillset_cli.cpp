// GeoDan skillset tagging CLI: prints carries and AREDL-style tags for a session folder.
//   skillset_cli <session_folder> [--xxl SECONDS] [--json]
// Needs frames.csv, states.csv and inputs.csv in the folder. Thresholds are provisional (core/skillset_tags.hpp).
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>

#include "skillset_tags.hpp"

using namespace geodan::core;

static bool readFile(const std::string& path, std::string& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
}

int main(int argc, char** argv) {
    std::string folder;
    bool json = false;
    skillset::Thresholds th;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--json") json = true;
        else if (a == "--xxl" && i + 1 < argc) th.xxlSeconds = std::strtod(argv[++i], nullptr);
        else if (!a.empty() && a[0] != '-' && folder.empty()) folder = a;
        else { std::fprintf(stderr, "usage: skillset_cli <session_folder> [--xxl SECONDS] [--json]\n"); return 2; }
    }
    if (folder.empty()) { std::fprintf(stderr, "usage: skillset_cli <session_folder> [--xxl SECONDS] [--json]\n"); return 2; }

    std::string frames, states, inputs, error;
    if (!readFile(folder + "/frames.csv", frames) || !readFile(folder + "/states.csv", states) ||
        !readFile(folder + "/inputs.csv", inputs)) {
        std::fprintf(stderr, "need frames.csv, states.csv and inputs.csv in %s\n", folder.c_str());
        return 2;
    }
    skillset::Facts facts;
    if (!skillset::loadFacts(frames, states, inputs, facts, error)) { std::fprintf(stderr, "error: %s\n", error.c_str()); return 2; }
    const auto r = skillset::classify(facts, th);

    if (json) {
        std::printf("{\"duration_seconds\":%.3f,\"primary_carry\":\"%s\",\"peak_presses_per_second\":%.0f,\"carries\":[", r.durationSeconds,
                    r.primaryCarry.c_str(), r.peakPressesPerSecond);
        for (std::size_t i = 0; i < r.carries.size(); ++i)
            std::printf("%s{\"name\":\"%s\",\"share\":%.4f}", i ? "," : "", r.carries[i].name.c_str(), r.carries[i].share);
        std::printf("],\"tags\":[");
        for (std::size_t i = 0; i < r.tags.size(); ++i)
            std::printf("%s{\"tag\":\"%s\",\"present\":%s,\"basis\":\"%s\",\"value\":%.4f}", i ? "," : "", skillset::tagName(r.tags[i].tag),
                        r.tags[i].present ? "true" : "false", skillset::basisName(r.tags[i].basis), r.tags[i].value);
        std::printf("]}\n");
        return 0;
    }
    std::printf("active play %.1f s, peak %.0f presses in 1 s\n", r.durationSeconds, r.peakPressesPerSecond);
    std::printf("carries:");
    for (const auto& c : r.carries) std::printf("  %s %.0f%%", c.name.c_str(), c.share * 100.0);
    std::printf("\nprimary carry: %s\ntags present:", r.primaryCarry.empty() ? "(none)" : r.primaryCarry.c_str());
    bool any = false;
    for (const auto& t : r.tags)
        if (t.present) { std::printf("  %s(%s)", skillset::tagName(t.tag), skillset::basisName(t.basis)); any = true; }
    if (!any) std::printf("  (none)");
    std::printf("\nnot measured:");
    for (const auto& t : r.tags)
        if (t.basis == skillset::Basis::NotMeasured) std::printf(" %s,", skillset::tagName(t.tag));
    std::printf("\n");
    return 0;
}
