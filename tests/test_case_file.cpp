// Tests for the case file: building from a session folder, writing, reading and validation.
#include "core/case_file.hpp"

#include <cassert>
#include <cstdio>
#include <fstream>

using namespace geodan::core;
using namespace geodan::core::casefile;
namespace fs = std::filesystem;

namespace {

void writeSession(const fs::path& dir, const std::string& stop, bool states) {
    fs::create_directories(dir);
    const int frames = 200;
    const std::uint64_t interval = 1'000'000'000ull / 60;
    {
        std::ofstream m(dir / "manifest.json");
        m << "{\n  \"schema_version\": 2,\n  \"status\": \"complete\",\n  \"width\": 360,\n  \"height\": 1080,\n  \"target_fps\": 60,\n"
          << "  \"frames_written\": " << frames << ",\n  \"missed_capture_intervals\": 0,\n  \"writer_queue_drops\": 0,\n"
          << "  \"start_unix_ns\": 1000,\n  \"end_unix_ns\": 2000,\n  \"first_sequence\": 0,\n  \"last_sequence\": " << frames - 1 << ",\n"
          << "  \"stop_reason\": \"" << stop << "\",\n  \"frames_metadata\": \"frames.csv\",\n  \"frame_storage\": \"mp4\",\n"
          << "  \"video_file\": \"video.mp4\",\n  \"input_file\": \"inputs.csv\",\n  \"level_name\": \"Case T\",\n"
          << "  \"dual_mode\": false,\n  \"frames_directory\": null\n}\n";
    }
    {
        std::ofstream f(dir / "frames.csv");
        f << "sequence,timestamp_ns,delta_ns,missed_intervals,write_status\n";
        for (int i = 0; i < frames; ++i) f << i << ',' << i * interval << ',' << (i ? interval : 0) << ",0,written\n";
    }
    {
        std::ofstream g(dir / "hitboxes.csv");
        g << "sequence,phase,geometry_status,entity_type,entity_id,left,top,right,bottom\n";
        for (int i = 0; i < frames; ++i) {
            const bool hidden = i < 20;
            g << i << ",active_gameplay," << (hidden ? "unsupported" : "valid") << ",frame,,,,,\n";
            if (!hidden) {
                g << i << ",active_gameplay,valid,player,1,0,0,10,10\n";
                g << i << ",active_gameplay,valid,hazard,2,13,0,20,10\n";
            }
        }
    }
    { std::ofstream v(dir / "video.mp4", std::ios::binary); v << "x"; }
    {
        std::ofstream in(dir / "inputs.csv");
        in << "time_ns,down,button,player1\n" << 150 * interval << ",1,1,1\n" << 151 * interval << ",0,1,1\n";
    }
    { std::ofstream d(dir / "capture_drops.csv"); d << "kind,count\ninputs_dropped,0\ntouches_dropped,0\nno_buffer_drops,0\n"; }
    if (states) {
        std::ofstream st(dir / "states.csv");
        st << "sequence,mode,upside_down,gravity,world_x,world_y,mode_p2,world_x_p2,world_y_p2\n";
        for (int i = 0; i < frames; ++i) st << i << ",cube,0,0.9," << (i < 20 ? 0.0 : (i - 20) * 5.2) << ",105,,,\n";
    }
}

std::string replaceOnce(std::string text, const std::string& from, const std::string& to) {
    const auto pos = text.find(from);
    assert(pos != std::string::npos);
    return text.replace(pos, from.size(), to);
}

bool rejects(const std::string& text, const std::string& reason) {
    std::string error;
    const auto parsed = parseCaseFile(text, error);
    if (parsed) { std::printf("accepted, expected %s\n", reason.c_str()); return false; }
    if (error != reason) { std::printf("got %s, expected %s\n", error.c_str(), reason.c_str()); return false; }
    return true;
}

} // namespace

int main() {
    const fs::path root = fs::path(std::getenv("TMPDIR") ? std::getenv("TMPDIR") : "/tmp") / "geodan_case_file_test";
    std::error_code ec;
    fs::remove_all(root, ec);

    // Build from a session, write, read back.
    writeSession(root / "good", "level_complete", true);
    verdict::Options opts;
    opts.videoFrames = 200;
    const CaseFile built = buildCaseFile(root / "good", opts);
    assert(built.verdict == "trusted");
    assert(built.levelName == "Case T");
    assert(built.fps == 60 && built.framesTotal == 200 && built.framesAnalyzed == 200);
    assert(built.presses[0] == 1 && built.releases[0] == 1 && built.presses[1] == 0);
    assert(!built.sections.empty());
    const std::string text = caseFileJson(built);
    std::string error;
    const auto back = parseCaseFile(text, error);
    assert(back && error.empty());
    assert(back->levelName == built.levelName && back->sections.size() == built.sections.size());
    assert(back->presses == built.presses && back->closeApproaches == built.closeApproaches);
    assert(caseFileJson(*back) == text);          // the written form is stable

    // Text with quotes, backslashes and control characters survives writing and reading.
    {
        CaseFile c = built;
        c.levelName = "Odd \"name\" \\ \t end";
        c.findings.push_back({"note", "odd", "line one\nline \"two\""});
        const auto parsed = parseCaseFile(caseFileJson(c), error);
        assert(parsed && parsed->levelName == c.levelName && parsed->findings.back().detail == c.findings.back().detail);
    }

    // A15: a hazard-free section round-trips, an old file without the field reads as false,
    // and a hazard-free section may not carry a measured clearance or close approaches.
    {
        CaseFile c = built;
        c.sections[0].mean = c.sections[0].median = c.sections[0].minimum = c.sections[0].percentile10 = {};
        c.sections[0].closeApproaches = {};
        c.sections[0].histogram = {};
        c.closeApproaches = {};
        for (std::size_t i = 1; i < c.sections.size(); ++i)
            for (std::size_t t = 0; t < c.closeApproaches.size(); ++t) c.closeApproaches[t] += c.sections[i].closeApproaches[t];
        c.sections[0].noHazards = true;
        const auto t = caseFileJson(c);
        assert(t.find("\"no_hazards\": true") != std::string::npos);
        const auto parsed = parseCaseFile(t, error);
        assert(parsed && error.empty() && parsed->sections[0].noHazards);
        // A file written before A15 has no such field and reads as false.
        std::string old = text;
        const std::string field = ", \"no_hazards\": false";
        std::size_t removed = 0;
        for (std::size_t at; (at = old.find(field)) != std::string::npos; ++removed) old.erase(at, field.size());
        assert(removed == built.sections.size() && old.find("no_hazards") == std::string::npos);
        const auto legacy = parseCaseFile(old, error);
        assert(legacy && !legacy->sections[0].noHazards);
        c.sections[0].mean = {5.0, 10, "measured"};
        assert(!parseCaseFile(caseFileJson(c), error) && error == "no_hazards_with_clearance");
    }

    // Schema v2: the clearance histogram. The test session has one clearance, 3.0 px, on every
    // frame, so every frame is in bin 0; the bins add up to the measured samples.
    {
        for (const auto& sec : built.sections) {
            assert(sec.histogramKnown);
            std::uint32_t counted = 0;
            for (const auto n : sec.histogram) counted += n;
            assert(counted == sec.mean.samples);
            assert(sec.histogram[0] == counted);
        }
        assert(text.find("\"histogram\": [") != std::string::npos);
        assert(back->sections[0].histogramKnown && back->sections[0].histogram == built.sections[0].histogram);

        // A version 1 file has no histogram and still reads.
        CaseFile v1 = built;
        v1.schemaVersion = 1;
        const auto v1Text = caseFileJson(v1);
        assert(v1Text.find("histogram") == std::string::npos);
        const auto old = parseCaseFile(v1Text, error);
        assert(old && old->schemaVersion == 1 && !old->sections[0].histogramKnown);

        // Corruptions are each rejected for their own reason.
        const std::string good = "\"histogram\": " + std::string(text.substr(text.find("\"histogram\": ") + 13,
                                  text.find(']', text.find("\"histogram\": ")) - text.find("\"histogram\": ") - 12));
        assert(text.find(good) != std::string::npos);
        assert(rejects(replaceOnce(text, good, "\"histogram\": [0, 0, 0, 0, 0, 0, 0]"), "histogram_does_not_match_samples"));
        assert(rejects(replaceOnce(text, good, "\"histogram\": [1, 2]"), "bad_histogram"));
        assert(rejects(replaceOnce(text, good, "\"x\": 0"), "bad_histogram"));
        assert(rejects(replaceOnce(v1Text, "\"percentile10\": ", "\"histogram\": [0, 0, 0, 0, 0, 0, 0], \"percentile10\": "),
                       "histogram_in_old_schema"));
    }

    // Schema v3 (A27): the solid clearance record. The test session has no level_objects.csv, so
    // solids were not recorded as measured; a measured record round-trips; older files carry none.
    {
        assert(built.schemaVersion == 4 && built.solidsKnown && built.solidStatus == "missing");
        assert(built.solidBindingFrames == 0 && built.solidCount == 0);
        assert(text.find("\"solid_clearance\": {\"status\": \"missing\", \"binding_frames\": 0, \"solids\": 0}") != std::string::npos);
        assert(back->solidsKnown && back->solidStatus == "missing");

        CaseFile m = built;
        m.solidStatus = "measured"; m.solidBindingFrames = 12; m.solidCount = 340;
        const auto mt = caseFileJson(m);
        const auto mp = parseCaseFile(mt, error);
        assert(mp && mp->solidsKnown && mp->solidStatus == "measured" && mp->solidBindingFrames == 12 && mp->solidCount == 340);

        // Version 1 and 2 files have no record, read as not recorded, and may not carry one.
        for (std::uint32_t version : {1u, 2u}) {   // no solid record before version 3
            CaseFile old = built;
            old.schemaVersion = version;
            const auto oldText = caseFileJson(old);
            assert(oldText.find("solid_clearance") == std::string::npos);
            const auto parsed = parseCaseFile(oldText, error);
            assert(parsed && parsed->schemaVersion == version && !parsed->solidsKnown && parsed->solidStatus == "missing");
            assert(rejects(replaceOnce(oldText, "\"end_screen_inputs\": ", "\"solid_clearance\": {\"status\": \"missing\", \"binding_frames\": 0, \"solids\": 0}, \"end_screen_inputs\": "),
                           "solid_clearance_in_old_schema"));
        }

        // Corruptions are each rejected for their own reason.
        const std::string good = "\"solid_clearance\": {\"status\": \"missing\", \"binding_frames\": 0, \"solids\": 0}";
        assert(rejects(replaceOnce(text, good, "\"x\": 0"), "bad_solid_clearance"));
        assert(rejects(replaceOnce(text, good, "\"solid_clearance\": {\"status\": \"great\", \"binding_frames\": 0, \"solids\": 0}"), "bad_solid_clearance"));
        assert(rejects(replaceOnce(text, good, "\"solid_clearance\": {\"status\": \"missing\", \"binding_frames\": 0}"), "bad_solid_clearance"));
        assert(rejects(replaceOnce(text, good, "\"solid_clearance\": {\"status\": \"unsupported\", \"binding_frames\": 5, \"solids\": 0}"), "solid_frames_without_measurement"));
        assert(rejects(replaceOnce(text, good, "\"solid_clearance\": {\"status\": \"measured\", \"binding_frames\": 0, \"solids\": 0}"), "solid_measured_without_solids"));
        assert(rejects(replaceOnce(text, good, "\"solid_clearance\": {\"status\": \"measured\", \"binding_frames\": 9999, \"solids\": 3}"), "solid_frames_exceed_analyzed"));
    }

    // Schema v4 (A29): which player box hazard clearance came from.
    {
        assert(built.hazardBoxKnown && built.hazardBox == "inner");   // the test session has no outer rows
        assert(text.find("\"hazard_box\": \"inner\"") != std::string::npos);
        assert(back->hazardBoxKnown && back->hazardBox == "inner");
        for (const char* name : {"outer", "mixed"}) {
            CaseFile h = built;
            h.hazardBox = name;
            const auto parsed = parseCaseFile(caseFileJson(h), error);
            assert(parsed && parsed->hazardBoxKnown && parsed->hazardBox == name);
        }
        for (std::uint32_t version : {1u, 2u, 3u}) {
            CaseFile old = built;
            old.schemaVersion = version;
            const auto oldText = caseFileJson(old);
            assert(oldText.find("hazard_box") == std::string::npos);
            const auto parsed = parseCaseFile(oldText, error);
            assert(parsed && !parsed->hazardBoxKnown && parsed->hazardBox == "inner");
            assert(rejects(replaceOnce(oldText, "\"end_screen_inputs\": ", "\"hazard_box\": \"inner\", \"end_screen_inputs\": "),
                           "hazard_box_in_old_schema"));
        }
        assert(rejects(replaceOnce(text, "\"hazard_box\": \"inner\"", "\"hazard_box\": \"both\""), "bad_hazard_box"));
        assert(rejects(replaceOnce(text, ",\n    \"hazard_box\": \"inner\"", ""), "bad_hazard_box"));
    }

    // A metric that is not measured is null, and a measured value survives exactly.
    {
        CaseFile c = built;
        c.sections[0].mean = {};                  // status "missing"
        c.sections[0].histogram = {};             // no measured frames, so no counted frames
        const auto t = caseFileJson(c);
        assert(t.find("\"mean\": {\"status\": \"missing\", \"samples\": 0, \"value\": null}") != std::string::npos);
        const auto parsed = parseCaseFile(t, error);
        assert(parsed && parsed->sections[0].mean.status == "missing");
        for (std::size_t i = 0; i < built.sections.size(); ++i)
            if (built.sections[i].median.status == "measured")
                assert(back->sections[i].median.value == built.sections[i].median.value);
    }

    // A degraded session keeps its reasons.
    {
        writeSession(root / "quit", "user_quit", true);
        const auto c = buildCaseFile(root / "quit", opts);
        assert(c.verdict == "degraded" && c.stopReason == "user_quit");
        bool found = false;
        for (const auto& f : c.findings) found |= f.code == "level_not_finished";
        assert(found);
        assert(parseCaseFile(caseFileJson(c), error));
    }

    // A session the analyzer cannot read still gets a rejected case file with no sections.
    {
        const auto c = buildCaseFile(root / "missing", opts);
        assert(c.verdict == "rejected" && c.sections.empty());
        const auto parsed = parseCaseFile(caseFileJson(c), error);
        assert(parsed && parsed->verdict == "rejected");
    }

    // Validation: each corruption is rejected for its own reason.
    assert(rejects("not json", "json_bad_literal_at_0"));
    assert(rejects("[1]", "not_an_object"));
    assert(rejects(replaceOnce(text, "\"schema_version\": 4", "\"schema_version\": 5"), "unsupported_schema_version"));
    assert(rejects(replaceOnce(text, "geodan_case_file", "other"), "wrong_kind"));
    assert(rejects(replaceOnce(text, "\"level\": \"trusted\"", "\"level\": \"great\""), "bad_verdict_level"));
    assert(rejects(replaceOnce(text, "\"level\": \"trusted\"", "\"level\": \"rejected\""), "verdict_contradicts_findings"));
    assert(rejects(replaceOnce(text, "\"severity\": \"note\"", "\"severity\": \"degraded\""), "verdict_contradicts_findings"));
    assert(rejects(replaceOnce(text, "\"presses\": [1, 0],\n    \"releases\"", "\"presses\": [2, 0],\n    \"releases\""), "totals_do_not_match_sections"));
    assert(rejects(replaceOnce(text, "\"frames_analyzed\": 200", "\"frames_analyzed\": 250"), "analyzed_exceeds_total"));
    assert(rejects(replaceOnce(text, "\"frames_unsupported\": 20", "\"frames_unsupported\": 999"), "unsupported_exceeds_total"));
    assert(built.framesUnsupported == 20);
    assert(rejects(replaceOnce(text, "\"end_screen_frames\": 0", "\"end_screen_frames\": 3"), "end_screen_frames_do_not_add_up"));
    assert(rejects(replaceOnce(text, "\"fps\": 60", "\"fps\": 0"), "missing_session_size"));
    assert(rejects(replaceOnce(text, "\"dual_mode\": false", "\"dual_mode\": 0"), "bad_session_field"));
    assert(rejects(replaceOnce(text, "\"last_frame\": 199", "\"last_frame\": 5000"), "section_beyond_analyzed_frames"));
    assert(rejects(replaceOnce(text, "\"first_frame\": 0", "\"first_frame\": 300"), "section_range_reversed"));
    assert(rejects(replaceOnce(text, "\"deviations_by_cause\": [", "\"deviations_by_cause\": [7, "), "bad_motion_player"));
    {
        // An unmeasured value must be null: a zero hidden behind "missing" is rejected.
        CaseFile c = built;
        c.sections[0].mean = {};
        const auto t = replaceOnce(caseFileJson(c), "\"status\": \"missing\", \"samples\": 0, \"value\": null",
                                   "\"status\": \"missing\", \"samples\": 0, \"value\": 0");
        assert(rejects(t, "bad_section"));
    }
    {
        // Player 2 inputs in a single-player case are impossible.
        CaseFile c = built;
        c.presses[1] = 1;
        c.sections[0].presses[1] = 1;
        assert(rejects(caseFileJson(c), "player_two_inputs_in_single_player"));
    }
    {
        // Clearance statistics must be ordered.
        CaseFile c = built;
        c.sections[0].minimum = {50.0, 5, "measured"};
        c.sections[0].percentile10 = {10.0, 5, "measured"};
        assert(rejects(caseFileJson(c), "clearance_not_ordered"));
    }
    {
        // A rejected case file carries no sections.
        CaseFile c = built;
        c.verdict = "rejected";
        c.findings.push_back({"rejected", "x", "y"});
        assert(rejects(caseFileJson(c), "rejected_case_has_sections"));
    }

    // loadCaseInput: a saved case file stands in for the session folder.
    {
        const fs::path saved = root / "saved_case.json";
        { std::ofstream out(saved, std::ios::binary); out << text; }
        const auto loaded = loadCaseInput(saved);
        assert(loaded.levelName == built.levelName && loaded.verdict == built.verdict);
        assert(loaded.sections.size() == built.sections.size() && loaded.sections[0].histogram == built.sections[0].histogram);

        // A version 1 file loads too, without histograms.
        CaseFile v1 = built;
        v1.schemaVersion = 1;
        const fs::path savedV1 = root / "saved_case_v1.json";
        { std::ofstream out(savedV1, std::ios::binary); out << caseFileJson(v1); }
        const auto loadedV1 = loadCaseInput(savedV1);
        assert(loadedV1.schemaVersion == 1 && !loadedV1.sections[0].histogramKnown && !loadedV1.solidsKnown);

        // Unreadable content is a rejected case that says why; a missing .json file goes to the
        // session reader, which also rejects it.
        const fs::path broken = root / "broken_case.json";
        { std::ofstream out(broken, std::ios::binary); out << "{ not json"; }
        const auto bad = loadCaseInput(broken);
        assert(bad.verdict == "rejected" && bad.findings.size() == 1 && bad.findings[0].code == "bad_case_file");
        assert(bad.findings[0].detail.rfind("json_", 0) == 0);
        const auto missing = loadCaseInput(root / "does_not_exist.json");
        assert(missing.verdict == "rejected");

        // A session folder still works as before.
        const auto folder = loadCaseInput(root / "good");
        assert(folder.levelName == built.levelName);
    }

    std::puts("Case file tests passed");
    return 0;
}
