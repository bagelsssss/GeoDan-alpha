// GeoDan Gmsd prototype CLI: runs MinaCalc on a recorded input log with several encodings.
// Outside the Geode mod. Build with cli/build_gmsd.sh (needs third_party/minacalc).
//
//   gmsd_cli <session_folder> [--encoding NAME|all] [--rate 1.0] [--goal 0.93] [--ssr] [--json]
//   gmsd_cli --synth HZ SECONDS [--hold-ms 40] [--encoding NAME|all] [--json]   (steady taps, sanity check)
//
// The session folder is the one with manifest.json; inputs.csv is required. frames.csv and states.csv
// (optional) give the gamemode timeline for the by_mode encoding.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "Guarded.h"
#include "gmsd_encoding.hpp"

using namespace geodan::core;

namespace {

bool readFile(const std::string& path, std::string& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
}

std::vector<std::string> splitCsv(const std::string& line) {
    std::vector<std::string> fields;
    std::size_t start = 0;
    while (true) {
        const auto comma = line.find(',', start);
        fields.push_back(line.substr(start, comma == std::string::npos ? std::string::npos : comma - start));
        if (comma == std::string::npos) break;
        start = comma + 1;
    }
    return fields;
}

// frames.csv: sequence,timestamp_ns,...   states.csv: sequence,mode,...
std::vector<gmsd::ModeSpan> loadModeTimeline(const std::string& folder) {
    std::vector<gmsd::ModeSpan> spans;
    std::string framesText, statesText;
    if (!readFile(folder + "/frames.csv", framesText) || !readFile(folder + "/states.csv", statesText)) return spans;

    std::map<std::uint64_t, std::uint64_t> timeOfSequence;
    {
        std::istringstream in(framesText);
        std::string line;
        std::getline(in, line);
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            auto f = splitCsv(line);
            std::uint64_t seq = 0, ns = 0;
            if (f.size() >= 2 && input_session::parseU64(f[0], seq) && input_session::parseU64(f[1], ns)) {
                timeOfSequence[seq] = ns;
            }
        }
    }
    std::istringstream in(statesText);
    std::string line;
    std::getline(in, line);
    std::string last;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        auto f = splitCsv(line);
        std::uint64_t seq = 0;
        if (f.size() < 2 || !input_session::parseU64(f[0], seq)) continue;
        auto it = timeOfSequence.find(seq);
        if (it == timeOfSequence.end()) continue;
        if (f[1] != last) {
            spans.push_back({it->second, f[1]});
            last = f[1];
        }
    }
    return spans;
}

std::vector<input_session::InputRecord> synthTaps(double hz, double seconds, double holdMs) {
    std::vector<input_session::InputRecord> out;
    const double period = 1.0 / hz;
    for (double t = 0.0; t < seconds; t += period) {
        input_session::InputRecord down;
        down.timeNs = static_cast<std::uint64_t>(t * 1e9) + 1000000000ull;
        down.down = true;
        down.button = 1;
        input_session::InputRecord up = down;
        up.down = false;
        up.timeNs += static_cast<std::uint64_t>(holdMs * 1e6);
        out.push_back(down);
        out.push_back(up);
    }
    return out;
}

struct Options {
    std::string folder;
    std::string encoding = "all";
    float rate = 1.0f;
    float goal = 0.93f;
    bool ssr = false;
    bool json = false;
    bool synth = false;
    double synthHz = 0, synthSeconds = 0, holdMs = 40;
};

bool parseArgs(int argc, char** argv, Options& o) {
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&](const char* what) -> const char* {
            if (i + 1 >= argc) { std::fprintf(stderr, "missing value for %s\n", what); return nullptr; }
            return argv[++i];
        };
        if (a == "--encoding") { auto v = next("--encoding"); if (!v) return false; o.encoding = v; }
        else if (a == "--rate") { auto v = next("--rate"); if (!v) return false; o.rate = std::strtof(v, nullptr); }
        else if (a == "--goal") { auto v = next("--goal"); if (!v) return false; o.goal = std::strtof(v, nullptr); }
        else if (a == "--hold-ms") { auto v = next("--hold-ms"); if (!v) return false; o.holdMs = std::strtod(v, nullptr); }
        else if (a == "--ssr") o.ssr = true;
        else if (a == "--json") o.json = true;
        else if (a == "--synth") {
            auto hz = next("--synth"); if (!hz) return false;
            auto sec = next("--synth"); if (!sec) return false;
            o.synth = true; o.synthHz = std::strtod(hz, nullptr); o.synthSeconds = std::strtod(sec, nullptr);
        }
        else if (!a.empty() && a[0] != '-' && o.folder.empty()) o.folder = a;
        else { std::fprintf(stderr, "unknown argument: %s\n", a.c_str()); return false; }
    }
    if (!o.synth && o.folder.empty()) { std::fprintf(stderr, "give a session folder or --synth HZ SECONDS\n"); return false; }
    if (o.synth && (o.synthHz <= 0 || o.synthSeconds <= 0)) { std::fprintf(stderr, "--synth needs positive HZ and SECONDS\n"); return false; }
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    Options opt;
    if (!parseArgs(argc, argv, opt)) return 2;

    std::vector<input_session::InputRecord> inputs;
    std::vector<gmsd::ModeSpan> modes;
    if (opt.synth) {
        inputs = synthTaps(opt.synthHz, opt.synthSeconds, opt.holdMs);
    } else {
        std::string text, error;
        if (!readFile(opt.folder + "/inputs.csv", text)) { std::fprintf(stderr, "cannot read %s/inputs.csv\n", opt.folder.c_str()); return 2; }
        auto parsed = input_session::parseInputCsv(text, error);
        if (!parsed) { std::fprintf(stderr, "inputs.csv: %s\n", error.c_str()); return 2; }
        inputs = *parsed;
        modes = loadModeTimeline(opt.folder);
    }

    std::vector<gmsd::Encoding> encodings;
    if (opt.encoding == "all") {
        encodings = {gmsd::Encoding::Single, gmsd::Encoding::PerPlayer, gmsd::Encoding::PressRelease,
                     gmsd::Encoding::Alternate};
        if (!modes.empty()) encodings.push_back(gmsd::Encoding::ByMode);
    } else {
        gmsd::Encoding e{};
        if (!gmsd::parseEncoding(opt.encoding, e)) { std::fprintf(stderr, "unknown encoding: %s\n", opt.encoding.c_str()); return 2; }
        if (e == gmsd::Encoding::ByMode && modes.empty()) { std::fprintf(stderr, "by_mode needs frames.csv and states.csv in the session folder\n"); return 2; }
        encodings = {e};
    }

    CalcHandle* calc = create_calc();
    const double density = gmsd::pressesPerSecond(inputs);
    if (!opt.json) {
        std::printf("presses/s %.2f, rate %.2f, mode %s%s\n", density, opt.rate, opt.ssr ? "ssr" : "msd",
                    opt.ssr ? " (goal applies)" : "");
        std::printf("%-14s %6s %8s %8s %8s %8s %8s %8s %8s %8s\n", "encoding", "rows", "overall", "stream", "jumpstr",
                    "handstr", "stamina", "jack", "chordjk", "tech");
    } else {
        std::printf("{\"presses_per_second\":%.4f,\"rate\":%.3f,\"results\":[", density, opt.rate);
    }
    int status = 0;
    bool first = true;
    for (auto e : encodings) {
        const auto rows = gmsd::encodeRows(inputs, e, modes);
        std::vector<NoteInfo> notes(rows.size());
        for (std::size_t i = 0; i < rows.size(); ++i) { notes[i].notes = rows[i].notes; notes[i].rowTime = rows[i].time; }
        Ssr out{};
        int code = 0;
        if (rows.size() >= 2) {
            code = guarded_calc_at_rate(calc, notes.data(), notes.size(), opt.rate, opt.goal, gmsd::keycountFor(e),
                                        opt.ssr ? CalcMode::SSR : CalcMode::MSD, &out);
        }
        if (code != 0) status = 1;
        if (opt.json) {
            std::printf("%s{\"encoding\":\"%s\",\"rows\":%zu,\"code\":%d,\"overall\":%.4f,\"stream\":%.4f,\"jumpstream\":%.4f,"
                        "\"handstream\":%.4f,\"stamina\":%.4f,\"jackspeed\":%.4f,\"chordjack\":%.4f,\"technical\":%.4f}",
                        first ? "" : ",", gmsd::encodingName(e), rows.size(), code, out.overall, out.stream, out.jumpstream,
                        out.handstream, out.stamina, out.jackspeed, out.chordjack, out.technical);
            first = false;
        } else {
            std::printf("%-14s %6zu %8.2f %8.2f %8.2f %8.2f %8.2f %8.2f %8.2f %8.2f%s\n", gmsd::encodingName(e), rows.size(),
                        out.overall, out.stream, out.jumpstream, out.handstream, out.stamina, out.jackspeed, out.chordjack,
                        out.technical, rows.size() < 2 ? "  (fewer than 2 rows, not rated)" : code ? "  (MinaCalc error)" : "");
        }
    }
    if (opt.json) std::printf("]}\n");
    destroy_calc(calc);
    return status;
}
