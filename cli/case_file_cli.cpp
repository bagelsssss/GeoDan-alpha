// Builds the case file for a recorded session folder.
//   case_file_cli <session folder> [video frame count] [output.json]
// Pass the container's video frame count (ffprobe nb_frames) to check it against the metadata.
// Without an output path the case file is printed. The exit code is 0 for trusted or
// degraded and 2 for rejected.
#include "core/case_file.hpp"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>

int main(int argc, char** argv) {
    if (argc < 2) { std::fprintf(stderr, "usage: case_file_cli <session folder> [video frame count] [output.json]\n"); return 1; }
    geodan::core::verdict::Options options;
    if (argc > 2 && argv[2][0] != '\0' && std::string(argv[2]) != "-") options.videoFrames = std::strtoull(argv[2], nullptr, 10);
    const auto file = geodan::core::casefile::buildCaseFile(argv[1], options);
    const auto text = geodan::core::casefile::caseFileJson(file);
    std::string error;
    if (!geodan::core::casefile::parseCaseFile(text, error)) {
        std::fprintf(stderr, "internal error: the case file did not validate: %s\n", error.c_str());
        return 1;
    }
    if (argc > 3) {
        std::ofstream out(argv[3], std::ios::binary | std::ios::trunc);
        out << text;
        out.close();
        if (out.fail()) { std::fprintf(stderr, "could not write %s\n", argv[3]); return 1; }
        std::printf("%s: %s (%zu findings, %zu sections) -> %s\n", file.levelName.c_str(), file.verdict.c_str(),
                    file.findings.size(), file.sections.size(), argv[3]);
    } else {
        std::cout << text;
    }
    return file.verdict == "rejected" ? 2 : 0;
}
