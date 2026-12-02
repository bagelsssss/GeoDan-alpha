// GeoDan macro bot: turns a recorded session's inputs.csv into a tick schedule.
//   macro_schedule_cli <session_folder> [--rate 240] [--out schedule.csv]
// Tick 0 is the timestamp of the first captured frame (frames.csv). Prints a summary; --out writes the CSV.
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>

#include "macro_schedule.hpp"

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
    std::string folder, outPath;
    double rate = macro::kDefaultTickRate;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--rate" && i + 1 < argc) rate = std::strtod(argv[++i], nullptr);
        else if (a == "--out" && i + 1 < argc) outPath = argv[++i];
        else if (!a.empty() && a[0] != '-' && folder.empty()) folder = a;
        else { std::fprintf(stderr, "usage: macro_schedule_cli <session_folder> [--rate 240] [--out schedule.csv]\n"); return 2; }
    }
    if (folder.empty()) { std::fprintf(stderr, "usage: macro_schedule_cli <session_folder> [--rate 240] [--out schedule.csv]\n"); return 2; }

    std::string framesText, inputsText, error;
    if (!readFile(folder + "/frames.csv", framesText) || !readFile(folder + "/inputs.csv", inputsText)) {
        std::fprintf(stderr, "need frames.csv and inputs.csv in %s\n", folder.c_str());
        return 2;
    }
    // Origin: timestamp_ns of the first frame row.
    std::uint64_t origin = 0;
    {
        std::istringstream in(framesText);
        std::string line;
        std::getline(in, line);
        if (!std::getline(in, line)) { std::fprintf(stderr, "frames.csv has no rows\n"); return 2; }
        const auto c1 = line.find(',');
        const auto c2 = line.find(',', c1 + 1);
        if (c1 == std::string::npos || !input_session::parseU64(line.substr(c1 + 1, c2 == std::string::npos ? std::string::npos : c2 - c1 - 1), origin)) {
            std::fprintf(stderr, "frames.csv first row unreadable\n");
            return 2;
        }
    }
    auto inputs = input_session::parseInputCsv(inputsText, error);
    if (!inputs) { std::fprintf(stderr, "inputs.csv: %s\n", error.c_str()); return 2; }

    macro::Schedule schedule;
    macro::BuildReport report;
    if (!macro::fromInputs(*inputs, origin, rate, schedule, report, error)) { std::fprintf(stderr, "schedule: %s\n", error.c_str()); return 1; }

    std::size_t presses = 0;
    for (const auto& e : schedule.events) presses += e.down ? 1 : 0;
    const std::uint64_t lastTick = schedule.events.empty() ? 0 : schedule.events.back().tick;
    std::printf("%zu events (%zu presses), last tick %llu (%.2f s at %.0f Hz)\n", schedule.events.size(), presses,
                static_cast<unsigned long long>(lastTick), static_cast<double>(lastTick) / rate, rate);
    std::printf("dropped leading releases %zu, bumped releases %zu, max quantization %.2f ms\n", report.droppedLeadingReleases,
                report.bumpedReleases, report.maxQuantizationSeconds * 1000.0);
    if (!outPath.empty()) {
        std::ofstream out(outPath, std::ios::binary);
        out << macro::toCsv(schedule);
        if (!out) { std::fprintf(stderr, "cannot write %s\n", outPath.c_str()); return 1; }
        std::printf("wrote %s\n", outPath.c_str());
    }
    return 0;
}
