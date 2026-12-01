// The case file: what the I/I Analyzer (the lawyer) hands to the Dan Analyzer (the judge).
//
// One versioned JSON file per session. It carries the verdict on the evidence (trusted,
// degraded or rejected, with reasons), the session facts, per-section measurements and
// the substage 2 motion counts. Every measurement says how it was obtained: `measured`,
// `unsupported` or `missing`. A value that was not measured is null and is never filled
// in with a zero.
//
// buildCaseFile reads a session folder. caseFileJson writes the file. parseCaseFile reads
// it back and validates the shape and the numbers, so the judge never sees a file that
// contradicts itself.
#pragma once

#include "input_image_analyzer.hpp"
#include "mini_json.hpp"
#include "session_verdict.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <limits>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace geodan::core::casefile {

// Version 2 adds the per-section clearance histogram. Version 3 adds the session's solid
// clearance record (A27): whether the gaps to solid blocks were measured, how many frames they
// decided, and how many solids were used. Older files still read; they report solids as not
// recorded (solidsKnown is false) and a section's histogram as absent in version 1.
// Version 4 adds session.hazard_box: which player box hazard clearance was measured from (A29).
// outer: every frame with hazards used the recorded outer box; inner: the inner box (a recording
// from before A29); mixed: both. Older files read as inner with hazardBoxKnown false.
inline constexpr std::uint32_t kSchemaVersion = 4;
inline constexpr std::uint32_t kOldestReadableSchemaVersion = 1;
inline constexpr const char* kKind = "geodan_case_file";

struct MetricValue {
    double value = 0.0;
    std::uint32_t samples = 0;
    std::string status = "missing";   // measured, unsupported or missing
};

struct CaseSection {
    std::uint32_t index = 0;
    std::uint64_t firstFrame = 0, lastFrame = 0;
    std::array<std::uint32_t, 2> presses{}, releases{};
    std::array<std::uint32_t, ii_analyzer::kCloseThresholdsPx.size()> closeApproaches{};
    MetricValue mean, median, minimum, percentile10;   // clearance in reference pixels
    // Frames by clearance bin, edges in ii_analyzer::kClearanceEdgesPx. Sums to the samples of the
    // clearance metrics. Present from schema version 2.
    bool histogramKnown = false;
    std::array<std::uint32_t, ii_analyzer::kClearanceBins> histogram{};
    bool noHazards = false;   // player on screen, no hazard on screen: no clearance to measure (A15)
};

struct MotionPlayer {
    std::uint64_t takeoff = 0, noTakeoff = 0, unknown = 0, deviations = 0;
    std::array<std::uint64_t, 4> byCause{};            // press, touch, contact, unexplained
};

struct Finding {
    std::string severity;   // note, degraded or rejected
    std::string code;
    std::string detail;
};

struct CaseFile {
    std::uint32_t schemaVersion = kSchemaVersion;
    // Session facts.
    std::string levelName = "unknown";
    std::string stopReason;
    std::uint32_t fps = 0, width = 0, height = 0;
    bool dualMode = false;
    std::uint64_t framesTotal = 0, framesAnalyzed = 0, endScreenFrames = 0, endScreenInputs = 0;
    std::uint64_t framesUnsupported = 0;               // frames with no usable hitbox geometry
    // Solid-block clearance (version 3). Status is measured, unsupported or missing. A file from
    // before version 3 has solidsKnown false: its clearance came from hazards alone.
    bool solidsKnown = false;
    bool hazardBoxKnown = false;                       // version 4
    std::string hazardBox = "inner";                  // outer, inner or mixed
    std::string solidStatus = "missing";
    std::uint64_t solidBindingFrames = 0;              // frames whose clearance a solid decided
    std::uint64_t solidCount = 0;                      // solids read from level_objects.csv
    // Verdict on the evidence.
    std::string verdict = "rejected";                  // trusted, degraded or rejected
    std::vector<Finding> findings;
    // Totals over the analyzed frames.
    std::array<std::uint64_t, 2> presses{}, releases{};
    std::array<std::uint64_t, ii_analyzer::kCloseThresholdsPx.size()> closeApproaches{};
    bool motionKnown = false;
    std::array<MotionPlayer, 2> motion;
    std::vector<CaseSection> sections;
};

inline const char* severityName(verdict::Severity s) {
    switch (s) {
        case verdict::Severity::Note: return "note";
        case verdict::Severity::Degraded: return "degraded";
        case verdict::Severity::Rejected: return "rejected";
    }
    return "rejected";
}

inline MetricValue toMetric(const image_parser::Metric& m) {
    MetricValue out;
    out.samples = m.sampleCount;
    switch (m.status) {
        case image_parser::EvidenceStatus::Measured: out.status = "measured"; out.value = m.value; break;
        case image_parser::EvidenceStatus::Unsupported: out.status = "unsupported"; break;
        case image_parser::EvidenceStatus::Missing: out.status = "missing"; break;
    }
    return out;
}

// Builds the case file for a session folder. A session the analyzer cannot read still gets
// a case file: verdict "rejected", the reason in the findings, and no sections.
inline CaseFile buildCaseFile(const std::filesystem::path& session, const verdict::Options& options = {}) {
    CaseFile out;
    const auto v = verdict::verifySession(session, options);
    out.verdict = verdict::levelName(v.level);
    for (const auto& f : v.findings) out.findings.push_back({severityName(f.severity), f.code, f.detail});

    std::string manifest;
    if (ii_analyzer::readText(session / "manifest.json", manifest)) {
        out.fps = static_cast<std::uint32_t>(image_parser::jsonUnsignedField(manifest, "target_fps").value_or(0));
        out.width = static_cast<std::uint32_t>(image_parser::jsonUnsignedField(manifest, "width").value_or(0));
        out.height = static_cast<std::uint32_t>(image_parser::jsonUnsignedField(manifest, "height").value_or(0));
        out.stopReason = image_parser::jsonStringField(manifest, "stop_reason").value_or("");
    }
    if (v.level == verdict::Level::Rejected) return out;

    std::string error;
    const auto result = ii_analyzer::analyzeSession(session, error);
    if (!result) return out;   // verifySession already rejected this case; kept for safety
    out.levelName = result->levelName;
    out.dualMode = result->dualMode;
    out.framesTotal = result->frameCount;
    out.framesAnalyzed = result->analyzedFrames;
    out.endScreenFrames = result->endScreenFrames;
    out.endScreenInputs = result->endScreenInputs;
    out.framesUnsupported = result->unsupportedFrames;
    out.solidsKnown = true;
    out.hazardBoxKnown = true;
    out.hazardBox = result->hazardBox();
    out.solidStatus = result->solidStatus;
    out.solidBindingFrames = result->solidBindingFrames;
    out.solidCount = result->solidSolids;
    out.presses = result->playerPressCount;
    out.releases = result->playerReleaseCount;
    out.motionKnown = result->motionKnown;
    for (std::size_t p = 0; p < 2; ++p) {
        const auto& m = result->motion[p];
        out.motion[p] = {m.takeoffPresses, m.noTakeoffPresses, m.unknownPresses, m.deviations, m.deviationsByCause};
    }
    for (const auto& s : result->sections) {
        // Sections past the analyzed frames (the end screen) have no frames and are left out.
        if (s.lastFrame < s.firstFrame || s.firstFrame >= result->analyzedFrames) continue;
        CaseSection c;
        c.index = s.index;
        c.firstFrame = s.firstFrame;
        c.lastFrame = s.lastFrame;
        c.presses = s.playerPresses;
        c.releases = s.playerReleases;
        c.closeApproaches = s.closeApproaches;
        c.noHazards = s.noHazards();
        c.histogramKnown = true;
        c.histogram = s.clearanceHistogram;
        c.mean = toMetric(s.clearance.meanPx);
        c.median = toMetric(s.clearance.medianPx);
        c.minimum = toMetric(s.clearance.minimumPx);
        c.percentile10 = toMetric(s.clearance.percentile10Px);
        for (std::size_t t = 0; t < c.closeApproaches.size(); ++t) out.closeApproaches[t] += c.closeApproaches[t];
        out.sections.push_back(c);
    }
    return out;
}

// ---- writing ----------------------------------------------------------------

inline std::string escape(const std::string& text) {
    std::string out;
    for (const unsigned char c : text) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) { char buf[8]; std::snprintf(buf, sizeof buf, "\\u%04x", c); out += buf; }
                else out += static_cast<char>(c);
        }
    }
    return out;
}

inline std::string number(double v) {
    std::ostringstream s;
    s << std::setprecision(std::numeric_limits<double>::max_digits10) << v;
    return s.str();
}

inline std::string metricJson(const MetricValue& m) {
    std::string out = "{\"status\": \"" + m.status + "\", \"samples\": " + std::to_string(m.samples) + ", \"value\": ";
    out += (m.status == "measured") ? number(m.value) : std::string("null");
    return out + "}";
}

template <typename T, std::size_t N>
inline std::string arrayJson(const std::array<T, N>& values) {
    std::string out = "[";
    for (std::size_t i = 0; i < N; ++i) out += (i ? ", " : "") + std::to_string(values[i]);
    return out + "]";
}

inline std::string caseFileJson(const CaseFile& c) {
    std::ostringstream o;
    o << "{\n";
    o << "  \"schema_version\": " << c.schemaVersion << ",\n";
    o << "  \"kind\": \"" << kKind << "\",\n";
    o << "  \"session\": {\n"
      << "    \"level_name\": \"" << escape(c.levelName) << "\",\n"
      << "    \"stop_reason\": \"" << escape(c.stopReason) << "\",\n"
      << "    \"fps\": " << c.fps << ",\n"
      << "    \"width\": " << c.width << ",\n"
      << "    \"height\": " << c.height << ",\n"
      << "    \"dual_mode\": " << (c.dualMode ? "true" : "false") << ",\n"
      << "    \"frames_total\": " << c.framesTotal << ",\n"
      << "    \"frames_analyzed\": " << c.framesAnalyzed << ",\n"
      << "    \"frames_unsupported\": " << c.framesUnsupported << ",\n"
      << "    \"end_screen_frames\": " << c.endScreenFrames << ",\n"
      << "    \"end_screen_inputs\": " << c.endScreenInputs;
    if (c.schemaVersion >= 3)
        o << ",\n    \"solid_clearance\": {\"status\": \"" << c.solidStatus << "\", \"binding_frames\": "
          << c.solidBindingFrames << ", \"solids\": " << c.solidCount << "}";
    if (c.schemaVersion >= 4) o << ",\n    \"hazard_box\": \"" << c.hazardBox << "\"";
    o << "\n  },\n";
    o << "  \"verdict\": {\n    \"level\": \"" << c.verdict << "\",\n    \"findings\": [";
    for (std::size_t i = 0; i < c.findings.size(); ++i) {
        const auto& f = c.findings[i];
        o << (i ? ",\n      " : "\n      ") << "{\"severity\": \"" << f.severity << "\", \"code\": \"" << escape(f.code)
          << "\", \"detail\": \"" << escape(f.detail) << "\"}";
    }
    o << (c.findings.empty() ? "]\n  },\n" : "\n    ]\n  },\n");
    o << "  \"totals\": {\n"
      << "    \"presses\": " << arrayJson(c.presses) << ",\n"
      << "    \"releases\": " << arrayJson(c.releases) << ",\n"
      << "    \"close_approaches\": " << arrayJson(c.closeApproaches) << "\n  },\n";
    o << "  \"motion\": {\n    \"known\": " << (c.motionKnown ? "true" : "false") << ",\n    \"players\": [";
    for (std::size_t p = 0; p < 2; ++p) {
        const auto& m = c.motion[p];
        o << (p ? ",\n      " : "\n      ") << "{\"takeoff\": " << m.takeoff << ", \"no_takeoff\": " << m.noTakeoff
          << ", \"unknown\": " << m.unknown << ", \"deviations\": " << m.deviations
          << ", \"deviations_by_cause\": " << arrayJson(m.byCause) << "}";
    }
    o << "\n    ]\n  },\n";
    o << "  \"sections\": [";
    for (std::size_t i = 0; i < c.sections.size(); ++i) {
        const auto& s = c.sections[i];
        o << (i ? ",\n    " : "\n    ") << "{\"index\": " << s.index << ", \"first_frame\": " << s.firstFrame
          << ", \"last_frame\": " << s.lastFrame << ", \"presses\": " << arrayJson(s.presses)
          << ", \"releases\": " << arrayJson(s.releases) << ", \"close_approaches\": " << arrayJson(s.closeApproaches)
          << ", \"no_hazards\": " << (s.noHazards ? "true" : "false")
          << ", \"clearance\": {\"mean\": " << metricJson(s.mean) << ", \"median\": " << metricJson(s.median)
          << ", \"minimum\": " << metricJson(s.minimum) << ", \"percentile10\": " << metricJson(s.percentile10);
        if (c.schemaVersion >= 2) o << ", \"histogram\": " << arrayJson(s.histogram);
        o << "}}";
    }
    o << (c.sections.empty() ? "]\n}\n" : "\n  ]\n}\n");
    return o.str();
}

// ---- reading and validation ---------------------------------------------------

namespace detail {

inline bool getObject(const json::Value& parent, const char* key, const json::Value*& out) {
    out = parent.find(key);
    return out && out->isObject();
}
inline bool getU64(const json::Value& parent, const char* key, std::uint64_t& out) {
    const auto* v = parent.find(key);
    if (!v || !v->isNumber() || v->number < 0.0 || v->number != std::floor(v->number) || v->number > 9.0e15) return false;
    out = static_cast<std::uint64_t>(v->number);
    return true;
}
inline bool getU32(const json::Value& parent, const char* key, std::uint32_t& out) {
    std::uint64_t v = 0;
    if (!getU64(parent, key, v) || v > std::numeric_limits<std::uint32_t>::max()) return false;
    out = static_cast<std::uint32_t>(v);
    return true;
}
inline bool getString(const json::Value& parent, const char* key, std::string& out) {
    const auto* v = parent.find(key);
    if (!v || !v->isString()) return false;
    out = v->string;
    return true;
}
inline bool getBool(const json::Value& parent, const char* key, bool& out) {
    const auto* v = parent.find(key);
    if (!v || !v->isBool()) return false;
    out = v->boolean;
    return true;
}
template <typename T, std::size_t N>
inline bool getArray(const json::Value& parent, const char* key, std::array<T, N>& out) {
    const auto* v = parent.find(key);
    if (!v || !v->isArray() || v->array.size() != N) return false;
    for (std::size_t i = 0; i < N; ++i) {
        const auto& item = v->array[i];
        if (!item.isNumber() || item.number < 0.0 || item.number != std::floor(item.number) || item.number > 9.0e15) return false;
        out[i] = static_cast<T>(item.number);
        if (static_cast<double>(out[i]) != item.number) return false;
    }
    return true;
}
inline bool getMetric(const json::Value& parent, const char* key, MetricValue& out) {
    const auto* v = parent.find(key);
    if (!v || !v->isObject()) return false;
    if (!getString(*v, "status", out.status) || !getU32(*v, "samples", out.samples)) return false;
    const auto* value = v->find("value");
    if (!value) return false;
    if (out.status == "measured") {
        if (!value->isNumber() || !std::isfinite(value->number) || value->number < 0.0) return false;
        out.value = value->number;
    } else if (out.status == "unsupported" || out.status == "missing") {
        if (!value->isNull()) return false;   // an unmeasured value must be null, never a zero
        out.value = 0.0;
    } else {
        return false;
    }
    return true;
}
inline bool oneOf(const std::string& s, std::initializer_list<const char*> options) {
    for (const auto* o : options) if (s == o) return true;
    return false;
}

} // namespace detail

// Parses and validates a case file. Returns nothing and sets `error` on any problem.
inline std::optional<CaseFile> parseCaseFile(const std::string& text, std::string& error) {
    using namespace detail;
    json::Value root;
    if (!json::parse(text, root, error)) { error = "json_" + error; return std::nullopt; }
    const auto fail = [&](const char* what) -> std::optional<CaseFile> { error = what; return std::nullopt; };
    if (!root.isObject()) return fail("not_an_object");

    CaseFile c;
    if (!getU32(root, "schema_version", c.schemaVersion)) return fail("missing_schema_version");
    if (c.schemaVersion < kOldestReadableSchemaVersion || c.schemaVersion > kSchemaVersion)
        return fail("unsupported_schema_version");
    std::string kind;
    if (!getString(root, "kind", kind) || kind != kKind) return fail("wrong_kind");

    const json::Value* session = nullptr;
    if (!getObject(root, "session", session)) return fail("missing_session");
    if (!getString(*session, "level_name", c.levelName) || !getString(*session, "stop_reason", c.stopReason) ||
        !getU32(*session, "fps", c.fps) || !getU32(*session, "width", c.width) || !getU32(*session, "height", c.height) ||
        !getBool(*session, "dual_mode", c.dualMode) || !getU64(*session, "frames_total", c.framesTotal) ||
        !getU64(*session, "frames_analyzed", c.framesAnalyzed) || !getU64(*session, "frames_unsupported", c.framesUnsupported) || !getU64(*session, "end_screen_frames", c.endScreenFrames) ||
        !getU64(*session, "end_screen_inputs", c.endScreenInputs))
        return fail("bad_session_field");
    // The solid clearance record is required from version 3 on and absent before.
    if (c.schemaVersion >= 3) {
        const json::Value* solid = nullptr;
        if (!getObject(*session, "solid_clearance", solid) || !getString(*solid, "status", c.solidStatus) ||
            !oneOf(c.solidStatus, {"measured", "unsupported", "missing"}) ||
            !getU64(*solid, "binding_frames", c.solidBindingFrames) || !getU64(*solid, "solids", c.solidCount))
            return fail("bad_solid_clearance");
        if (c.solidStatus != "measured" && c.solidBindingFrames != 0) return fail("solid_frames_without_measurement");
        if (c.solidStatus == "measured" && c.solidCount == 0) return fail("solid_measured_without_solids");
        if (c.solidBindingFrames > c.framesAnalyzed) return fail("solid_frames_exceed_analyzed");
        c.solidsKnown = true;
    } else if (session->find("solid_clearance")) {
        return fail("solid_clearance_in_old_schema");
    }
    if (c.schemaVersion >= 4) {
        if (!getString(*session, "hazard_box", c.hazardBox) || !oneOf(c.hazardBox, {"outer", "inner", "mixed"}))
            return fail("bad_hazard_box");
        c.hazardBoxKnown = true;
    } else if (session->find("hazard_box")) {
        return fail("hazard_box_in_old_schema");
    }

    const json::Value* verdictObj = nullptr;
    if (!getObject(root, "verdict", verdictObj)) return fail("missing_verdict");
    if (!getString(*verdictObj, "level", c.verdict) || !oneOf(c.verdict, {"trusted", "degraded", "rejected"}))
        return fail("bad_verdict_level");
    const auto* findings = verdictObj->find("findings");
    if (!findings || !findings->isArray()) return fail("bad_findings");
    bool anyRejected = false, anyDegraded = false;
    for (const auto& item : findings->array) {
        Finding f;
        if (!item.isObject() || !getString(item, "severity", f.severity) || !getString(item, "code", f.code) ||
            !getString(item, "detail", f.detail) || !oneOf(f.severity, {"note", "degraded", "rejected"}))
            return fail("bad_finding");
        anyRejected |= f.severity == "rejected";
        anyDegraded |= f.severity == "degraded";
        c.findings.push_back(f);
    }
    // The verdict must follow from the findings, so a file cannot claim more trust than it earned.
    const char* expected = anyRejected ? "rejected" : (anyDegraded ? "degraded" : "trusted");
    if (c.verdict != expected) return fail("verdict_contradicts_findings");

    const json::Value* totals = nullptr;
    if (!getObject(root, "totals", totals) || !getArray(*totals, "presses", c.presses) ||
        !getArray(*totals, "releases", c.releases) || !getArray(*totals, "close_approaches", c.closeApproaches))
        return fail("bad_totals");

    const json::Value* motionObj = nullptr;
    if (!getObject(root, "motion", motionObj) || !getBool(*motionObj, "known", c.motionKnown)) return fail("bad_motion");
    const auto* players = motionObj->find("players");
    if (!players || !players->isArray() || players->array.size() != 2) return fail("bad_motion_players");
    for (std::size_t p = 0; p < 2; ++p) {
        const auto& item = players->array[p];
        if (!item.isObject() || !getU64(item, "takeoff", c.motion[p].takeoff) || !getU64(item, "no_takeoff", c.motion[p].noTakeoff) ||
            !getU64(item, "unknown", c.motion[p].unknown) || !getU64(item, "deviations", c.motion[p].deviations) ||
            !getArray(item, "deviations_by_cause", c.motion[p].byCause))
            return fail("bad_motion_player");
        std::uint64_t causes = 0;
        for (const auto n : c.motion[p].byCause) causes += n;
        if (causes != c.motion[p].deviations) return fail("deviation_causes_do_not_add_up");
    }

    const auto* sections = root.find("sections");
    if (!sections || !sections->isArray()) return fail("bad_sections");
    for (const auto& item : sections->array) {
        CaseSection s;
        const json::Value* clearance = nullptr;
        if (!item.isObject() || !getU32(item, "index", s.index) || !getU64(item, "first_frame", s.firstFrame) ||
            !getU64(item, "last_frame", s.lastFrame) || !getArray(item, "presses", s.presses) ||
            !getArray(item, "releases", s.releases) || !getArray(item, "close_approaches", s.closeApproaches) ||
            !getObject(item, "clearance", clearance) || !getMetric(*clearance, "mean", s.mean) ||
            !getMetric(*clearance, "median", s.median) || !getMetric(*clearance, "minimum", s.minimum) ||
            !getMetric(*clearance, "percentile10", s.percentile10))
            return fail("bad_section");
        // no_hazards is optional so case files written before A15 still read (false).
        if (const auto* nh = item.find("no_hazards")) {
            if (!nh->isBool()) return fail("bad_section");
            s.noHazards = nh->boolean;
        }
        if (s.noHazards) {
            const MetricValue* all[] = {&s.mean, &s.median, &s.minimum, &s.percentile10};
            for (const auto* m : all) if (m->status == "measured") return fail("no_hazards_with_clearance");
            for (const auto n : s.closeApproaches) if (n != 0) return fail("no_hazards_with_close_approaches");
        }
        // The histogram is required from version 2 on and absent before. Its counts are the frames
        // with a measured clearance, so they must add up to the metric samples.
        if (c.schemaVersion >= 2) {
            if (!getArray(*clearance, "histogram", s.histogram)) return fail("bad_histogram");
            s.histogramKnown = true;
            std::uint64_t counted = 0;
            for (const auto n : s.histogram) counted += n;
            const std::uint64_t expected = s.mean.status == "measured" ? s.mean.samples : 0;
            if (counted != expected) return fail("histogram_does_not_match_samples");
        } else if (clearance->find("histogram")) {
            return fail("histogram_in_old_schema");
        }
        if (s.lastFrame < s.firstFrame) return fail("section_range_reversed");
        if (!c.sections.empty() && s.firstFrame <= c.sections.back().lastFrame) return fail("sections_out_of_order");
        if (s.lastFrame >= c.framesAnalyzed) return fail("section_beyond_analyzed_frames");
        // Clearance statistics, when measured, must be ordered: minimum <= p10 <= median.
        if (s.minimum.status == "measured" && s.percentile10.status == "measured" && s.minimum.value > s.percentile10.value + 1e-9)
            return fail("clearance_not_ordered");
        if (s.percentile10.status == "measured" && s.median.status == "measured" && s.percentile10.value > s.median.value + 1e-9)
            return fail("clearance_not_ordered");
        c.sections.push_back(s);
    }

    // Session-level consistency.
    if (c.framesAnalyzed > c.framesTotal) return fail("analyzed_exceeds_total");
    if (c.framesUnsupported > c.framesTotal) return fail("unsupported_exceeds_total");
    if (c.endScreenFrames != c.framesTotal - c.framesAnalyzed) return fail("end_screen_frames_do_not_add_up");
    if (c.verdict == "rejected") {
        if (!c.sections.empty()) return fail("rejected_case_has_sections");
        return c;
    }
    if (c.fps == 0 || c.width == 0 || c.height == 0) return fail("missing_session_size");
    if (c.framesTotal == 0) return fail("no_frames");
    std::array<std::uint64_t, 2> sumPresses{}, sumReleases{};
    std::array<std::uint64_t, ii_analyzer::kCloseThresholdsPx.size()> sumClose{};
    for (const auto& s : c.sections) {
        for (std::size_t p = 0; p < 2; ++p) { sumPresses[p] += s.presses[p]; sumReleases[p] += s.releases[p]; }
        for (std::size_t t = 0; t < sumClose.size(); ++t) sumClose[t] += s.closeApproaches[t];
    }
    if (sumPresses != c.presses || sumReleases != c.releases) return fail("totals_do_not_match_sections");
    if (sumClose != c.closeApproaches) return fail("close_approach_totals_do_not_match_sections");
    if (!c.dualMode && (c.presses[1] != 0 || c.releases[1] != 0)) return fail("player_two_inputs_in_single_player");
    return c;
}

// One input for a scorer: a saved case file (a regular file ending in .json) or a session folder.
// A case file that cannot be read or parsed becomes a rejected case with the reason, so a bad
// input is reported like a bad session instead of stopping the run. The case file is the
// durable evidence: the raw session can be deleted once its case file is saved.
inline CaseFile loadCaseInput(const std::filesystem::path& input, const verdict::Options& options = {}) {
    std::error_code ec;
    if (input.extension() == ".json" && std::filesystem::is_regular_file(input, ec)) {
        std::string text;
        std::string error;
        if (ii_analyzer::readText(input, text)) {
            if (auto parsed = parseCaseFile(text, error)) return *parsed;
        } else {
            error = "cannot_read_case_file";
        }
        CaseFile bad;
        bad.verdict = "rejected";
        bad.findings.push_back({"rejected", "bad_case_file", error});
        return bad;
    }
    return buildCaseFile(input, options);
}

} // namespace geodan::core::casefile
