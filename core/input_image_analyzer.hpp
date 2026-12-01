// GeoDan Input/Image Analyzer (I/I Analyzer) - portable core, schema v2.
// Reads one MP4-storage recorder session (manifest v2, frames.csv, hitboxes.csv,
// inputs.csv, video.mp4) and produces 100 blocks of evidence: the player's
// clearance to the nearest hazard while in active gameplay, and the presses that
// fell in each block. The video file is checked to exist; pixels are not decoded here.
#pragma once

#include "image_parser.hpp"
#include "input_motion_check.hpp"
#include "input_session.hpp"
#include "level_objects.hpp"
#include "recorder_drops.hpp"
#include "solid_clearance.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <optional>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace geodan::core::ii_analyzer {

inline constexpr std::size_t kBlockCount = 100;

struct Block {
    std::uint32_t index = 0;
    std::uint64_t firstFrame = 0; // inclusive frame ordinal
    std::uint64_t lastFrame = 0;  // inclusive frame ordinal
    image_parser::ClearanceStatistics clearance;
    std::uint32_t presses = 0, releases = 0;
    // Index 0 is player 1, index 1 is player 2. Single-player runs count everything as player 1.
    std::array<std::uint32_t, 2> playerPresses{}, playerReleases{};
    image_parser::Metric pressClearanceMeanPx;
};

// Close-approach thresholds in reference pixels (360 px wide). Provisional values.
inline constexpr std::array<double, 3> kCloseThresholdsPx = {5.0, 10.0, 20.0};

// An episode that starts within this many frames of the previous episode's last frame
// (same threshold) is the same pass, not a new one: clearance wobbling across the line
// for a few frames must not count several times (BUGLOG A20). 3 frames merged the
// keyboard Deadlocked wobble (frames 240, 243, 245) without merging separate passes.
inline constexpr std::size_t kEpisodeMergeFrames = 3;

// Clearance histogram (schema v2 of the case file): frame counts in bins with these upper
// edges in reference pixels, plus one open-ended last bin. A sample c goes into the bin
// numbered by how many edges are <= c, so 5.0 is in bin 1 (the same "below" rule as the
// close-approach thresholds). The Dan Analyzer's skill solver reads it.
inline constexpr std::array<double, 6> kClearanceEdgesPx = {5.0, 10.0, 20.0, 40.0, 80.0, 160.0};
inline constexpr std::size_t kClearanceBins = kClearanceEdgesPx.size() + 1;

inline std::size_t clearanceBin(double clearancePx) {
    std::size_t bin = 0;
    while (bin < kClearanceEdgesPx.size() && clearancePx >= kClearanceEdgesPx[bin]) ++bin;
    return bin;
}

// A section is about 5 seconds of frames (fps * 5). Close approaches are counted as
// episodes: a run of frames below a threshold counts once, when it starts.
struct Section {
    std::uint32_t index = 0;
    std::uint64_t firstFrame = 0; // inclusive frame ordinal
    std::uint64_t lastFrame = 0;  // inclusive frame ordinal
    std::uint32_t presses = 0, releases = 0;
    std::array<std::uint32_t, 2> playerPresses{}, playerReleases{};
    image_parser::ClearanceStatistics clearance;
    std::array<std::uint32_t, kCloseThresholdsPx.size()> closeApproaches{};
    // Frames with a measured clearance, by bin (see kClearanceEdgesPx). Sums to clearance.meanPx.sampleCount.
    std::array<std::uint32_t, kClearanceBins> clearanceHistogram{};
    // Frames with a player on screen, and how many of them had no hazard at all (A15).
    std::uint32_t playerFrames = 0, hazardFreeFrames = 0;
    // A stretch with the player on screen and no hazard in any of those frames has no
    // clearance because there was nothing to clear. That is measured, not missing.
    bool noHazards() const { return playerFrames > 0 && hazardFreeFrames == playerFrames; }
};

struct Result {
    std::string levelName = "unknown";     // from the manifest; "unknown" when null or absent
    std::uint64_t frameCount = 0;          // every recorded frame
    // The end screen: trailing frames where no player moved (found from states.csv).
    // Everything below is counted over analyzedFrames only; a session without
    // states.csv has no end screen found and analyzedFrames == frameCount.
    std::uint64_t analyzedFrames = 0;
    std::uint64_t endScreenFrames = 0;
    std::uint64_t endScreenInputs = 0;     // presses and releases made on the end screen, not counted
    std::uint64_t unsupportedFrames = 0;   // hitbox frames with no usable geometry
    std::uint64_t inactiveFrames = 0;      // frames outside active gameplay
    std::uint64_t pressCount = 0, releaseCount = 0;
    bool dualMode = false;                 // from the manifest; players are split only when true
    std::array<std::uint64_t, 2> playerPressCount{}, playerReleaseCount{};
    std::uint64_t unmatchedInputs = 0;     // events that could not be given a frame (always 0 since A9)
    // Capture losses from capture_drops.csv. A session without the file predates it:
    // dropsReported is false and the counts are unknown (zero).
    bool dropsReported = false;
    bool lossy = false;                    // any input, touch or frame was dropped
    std::uint64_t inputsDropped = 0, touchesDropped = 0, noBufferDrops = 0;
    // Substage 2: presses and trajectory deviations per player, from states.csv and
    // touches.csv. motionKnown is false when states.csv is missing or has no height column.
    bool motionKnown = false;
    std::array<motion::PlayerMotion, 2> motion;
    // A21: hazards that touch the player on the first valid frame. In a completed run no
    // lethal hazard can do that, so it is the spawn spike (the level's cheat check). Their
    // entity ids (object-array index + 1, stable for the session) are ignored for the whole run.
    std::vector<std::uint64_t> ignoredSpawnHazardIds;
    // A27: solid blocks are measured when level_objects.csv, the player's states and a pixel
    // scale are all available. "measured", or "missing" (no usable level_objects.csv or states) or
    // "unsupported" (level_objects.csv holds no solid, or no scale could be fitted).
    // A29: which player box hazard clearance was measured from. Frames with hazards are counted
    // by whether every player had a recorded outer box. hazardBox() names the result.
    std::uint64_t hazardBoxOuterFrames = 0, hazardBoxInnerFrames = 0;
    std::string hazardBox() const {
        if (hazardBoxOuterFrames == 0) return "inner";
        return hazardBoxInnerFrames == 0 ? "outer" : "mixed";
    }
    std::string solidStatus = "missing";
    std::uint64_t solidBindingFrames = 0;   // frames whose clearance came from a solid, not a hazard
    std::uint64_t solidSolids = 0;          // solids taken from level_objects.csv
    image_parser::ClearanceStatistics clearance;
    std::vector<Block> blocks;
    std::vector<Section> sections;
};

// Hazard ids that touch or overlap a player on the first valid frame with a player and a
// hazard set. Only the first such frame is looked at; it never ignores a hazard that first
// meets the player later.
inline std::vector<std::uint64_t> spawnOverlapHazardIds(
        const std::vector<const image_parser::GeometryFrame*>& frames, std::size_t count) {
    for (std::size_t i = 0; i < count; ++i) {
        const auto& g = *frames[i];
        if (g.status == image_parser::GeometryStatus::Unsupported) continue;
        std::vector<const image_parser::Rect*> players;
        for (const auto& e : g.entities)
            if (e.kind == image_parser::EntityKind::Player) players.push_back(&e.bounds);
        if (players.empty()) continue;
        std::vector<std::uint64_t> ids;
        for (const auto& e : g.entities) {
            if (e.kind != image_parser::EntityKind::Hazard) continue;
            for (const auto* p : players)
                if (image_parser::rectangleClearance(*p, e.bounds) <= 0.0) { ids.push_back(e.id); break; }
        }
        return ids;
    }
    return {};
}

inline bool readText(const std::filesystem::path& path, std::string& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream buffer;
    buffer << in.rdbuf();
    out = buffer.str();
    return true;
}

inline std::vector<std::string> splitCsvLine(const std::string& line) {
    std::vector<std::string> fields;
    std::string cell;
    std::istringstream cells(line);
    while (std::getline(cells, cell, ',')) fields.push_back(cell);
    if (!line.empty() && line.back() == ',') fields.emplace_back(); // trailing empty cell
    return fields;
}

// True when states.csv has a row with player 2 values (the world_x_p2 column is
// non-empty). The column is found by its header name, so column order can change.
inline bool statesHavePlayer2(const std::filesystem::path& path) {
    std::string text;
    if (!readText(path, text)) return false;
    std::istringstream lines(text);
    std::string line;
    if (!std::getline(lines, line)) return false;
    const auto header = splitCsvLine(line);
    const auto column = std::find(header.begin(), header.end(), "world_x_p2");
    if (column == header.end()) return false;
    const auto index = static_cast<std::size_t>(std::distance(header.begin(), column));
    while (std::getline(lines, line)) {
        const auto fields = splitCsvLine(line);
        if (index < fields.size() && !fields[index].empty()) return true;
    }
    return false;
}

// Player positions by sequence from states.csv (world_x, world_y, upside_down; player 2 from
// world_x_p2 and world_y_p2). Empty when the file or its position columns are missing.
inline std::unordered_map<std::uint64_t, std::array<solids::Pose, 2>> readStatePoses(
        const std::filesystem::path& path) {
    std::unordered_map<std::uint64_t, std::array<solids::Pose, 2>> out;
    std::string text;
    if (!readText(path, text)) return out;
    std::istringstream lines(text);
    std::string line;
    if (!std::getline(lines, line)) return out;
    const auto header = splitCsvLine(line);
    const auto columnOf = [&](const char* name) -> std::optional<std::size_t> {
        const auto it = std::find(header.begin(), header.end(), name);
        if (it == header.end()) return std::nullopt;
        return static_cast<std::size_t>(std::distance(header.begin(), it));
    };
    const auto sequence = columnOf("sequence");
    const auto x1 = columnOf("world_x"), y1 = columnOf("world_y");
    if (!sequence || !x1 || !y1) return out;
    const auto flipped = columnOf("upside_down");
    const auto x2 = columnOf("world_x_p2"), y2 = columnOf("world_y_p2");
    const auto number = [](const std::vector<std::string>& f, std::size_t i, double& v) {
        if (i >= f.size() || f[i].empty()) return false;
        char* end = nullptr;
        v = std::strtod(f[i].c_str(), &end);
        return end != f[i].c_str() && std::isfinite(v);
    };
    while (std::getline(lines, line)) {
        const auto f = splitCsvLine(line);
        double seq = 0.0;
        if (!number(f, *sequence, seq) || seq < 0.0) continue;
        std::array<solids::Pose, 2> poses;
        double v = 0.0;
        const bool flip = flipped && *flipped < f.size() && f[*flipped] == "1";
        if (number(f, *x1, poses[0].x) && number(f, *y1, poses[0].y)) { poses[0].valid = true; poses[0].upsideDown = flip; }
        if (x2 && y2 && number(f, *x2, poses[1].x) && number(f, *y2, poses[1].y)) { poses[1].valid = true; poses[1].upsideDown = flip; }
        (void)v;
        out[static_cast<std::uint64_t>(seq)] = poses;
    }
    return out;
}

// Checks the v2 manifest contract and returns the frame rate and size it declares.
inline bool checkManifestV2(const std::filesystem::path& session, std::uint32_t& width,
                            std::uint32_t& height, std::uint32_t& fps, std::uint64_t& framesWritten,
                            std::string& error) {
    std::string json;
    if (!readText(session / "manifest.json", json)) { error = "cannot_open_manifest"; return false; }
    const auto version = image_parser::jsonUnsignedField(json, "schema_version");
    if (!version || *version != 2) { error = "manifest_not_schema_v2"; return false; }
    const auto status = image_parser::jsonStringField(json, "status");
    if (!status || *status != "complete") { error = "session_not_complete"; return false; }
    const auto storage = image_parser::jsonStringField(json, "frame_storage");
    const auto video = image_parser::jsonStringField(json, "video_file");
    const auto inputs = image_parser::jsonStringField(json, "input_file");
    const auto metadata = image_parser::jsonStringField(json, "frames_metadata");
    if (!storage || *storage != "mp4" || !video || *video != "video.mp4" ||
        !inputs || *inputs != "inputs.csv" || !metadata || *metadata != "frames.csv") {
        error = "manifest_paths_invalid"; return false;
    }
    const auto w = image_parser::jsonUnsignedField(json, "width");
    const auto h = image_parser::jsonUnsignedField(json, "height");
    const auto f = image_parser::jsonUnsignedField(json, "target_fps");
    const auto written = image_parser::jsonUnsignedField(json, "frames_written");
    if (!w || !h || !f || !written || *w == 0 || *h == 0 || *f == 0) {
        error = "manifest_missing_or_invalid_field"; return false;
    }
    width = static_cast<std::uint32_t>(*w);
    height = static_cast<std::uint32_t>(*h);
    fps = static_cast<std::uint32_t>(*f);
    framesWritten = *written;
    std::error_code ec;
    const auto size = std::filesystem::file_size(session / "video.mp4", ec);
    if (ec || size == 0) { error = "missing_or_empty_video"; return false; }
    return true;
}

// The frame that first shows an input made at time t: the first frame stamped at or
// after t. A frame is stamped when it is captured, and an input handled after that
// stamp appears in the next frame. An input after the last stamp (still inside the
// session) belongs to the last frame. Frames must not be empty.
inline std::size_t frameShowingEvent(const std::vector<image_parser::FrameStamp>& frames,
                                     std::uint64_t t) {
    const auto it = std::lower_bound(frames.begin(), frames.end(), t,
        [](const image_parser::FrameStamp& s, std::uint64_t value) { return s.timestampNs < value; });
    if (it == frames.end()) return frames.size() - 1;
    return static_cast<std::size_t>(std::distance(frames.begin(), it));
}

// How many leading frames are gameplay. The end screen (or a death screen) is a tail
// of frames where no player's world position changes. A tail shorter than half a
// second is ignored, and so is a session where nothing ever moved. Returns the frame
// count when states.csv is missing or has no position columns.
inline std::size_t activeFrameCount(const std::filesystem::path& statesPath,
                                    const std::vector<image_parser::FrameStamp>& frames,
                                    std::uint32_t fps) {
    const std::size_t total = frames.size();
    std::string text;
    if (!readText(statesPath, text)) return total;
    std::istringstream lines(text);
    std::string line;
    if (!std::getline(lines, line)) return total;
    const auto header = splitCsvLine(line);
    const auto columnOf = [&](const std::string& name) -> std::optional<std::size_t> {
        const auto it = std::find(header.begin(), header.end(), name);
        if (it == header.end()) return std::nullopt;
        return static_cast<std::size_t>(std::distance(header.begin(), it));
    };
    const auto sequenceColumn = columnOf("sequence");
    const auto xColumn = columnOf("world_x");
    const auto yColumn = columnOf("world_y");
    if (!sequenceColumn || !xColumn || !yColumn) return total;
    std::vector<std::size_t> positionColumns = {*xColumn, *yColumn};
    if (const auto x2 = columnOf("world_x_p2")) positionColumns.push_back(*x2);
    if (const auto y2 = columnOf("world_y_p2")) positionColumns.push_back(*y2);

    std::unordered_map<std::uint64_t, std::size_t> indexOfSequence;
    indexOfSequence.reserve(total);
    for (std::size_t i = 0; i < total; ++i) indexOfSequence.emplace(frames[i].sequence, i);

    std::vector<std::string> previous;
    bool havePrevious = false;
    std::optional<std::size_t> lastMove;
    while (std::getline(lines, line)) {
        const auto fields = splitCsvLine(line);
        if (*sequenceColumn >= fields.size()) continue;
        char* endPtr = nullptr;
        const auto sequence = std::strtoull(fields[*sequenceColumn].c_str(), &endPtr, 10);
        if (endPtr == fields[*sequenceColumn].c_str() || *endPtr != '\0') continue;
        const auto found = indexOfSequence.find(sequence);
        if (found == indexOfSequence.end()) continue;
        std::vector<std::string> current;
        for (const auto column : positionColumns)
            current.push_back(column < fields.size() ? fields[column] : std::string());
        if (havePrevious && current != previous) lastMove = found->second;
        previous = std::move(current);
        havePrevious = true;
    }
    if (!lastMove) return total;
    const std::size_t tail = total - 1 - *lastMove;
    return tail >= static_cast<std::size_t>(fps / 2) ? *lastMove + 1 : total;
}

inline std::optional<Result> analyzeSession(const std::filesystem::path& session, std::string& error) {
    std::uint32_t width = 0, height = 0, fps = 0;
    std::uint64_t framesWritten = 0;
    if (!checkManifestV2(session, width, height, fps, framesWritten, error)) return std::nullopt;
    std::string manifestJson;
    readText(session / "manifest.json", manifestJson);
    const auto levelName = image_parser::jsonStringField(manifestJson, "level_name");

    const auto frames = image_parser::readFrameCsv(session / "frames.csv", error);
    if (!frames) return std::nullopt;
    if (frames->empty() || frames->size() != framesWritten) { error = "frames_written_count_mismatch"; return std::nullopt; }

    const auto geometry = image_parser::readGeometryCsv(session / "hitboxes.csv", error);
    if (!geometry) return std::nullopt;
    if (geometry->size() != frames->size()) { error = "geometry_frame_count_mismatch"; return std::nullopt; }
    // Geometry is looked up by sequence number (one hash lookup per frame).
    std::unordered_map<std::uint64_t, const image_parser::GeometryFrame*> geometryBySequence;
    geometryBySequence.reserve(geometry->size());
    for (const auto& g : *geometry) geometryBySequence.emplace(g.sequence, &g);
    if (geometryBySequence.size() != geometry->size()) { error = "duplicate_frame_geometry"; return std::nullopt; }
    std::vector<const image_parser::GeometryFrame*> byIndex;
    byIndex.reserve(frames->size());
    for (const auto& stamp : *frames) {
        const auto match = geometryBySequence.find(stamp.sequence);
        if (match == geometryBySequence.end()) { error = "missing_frame_geometry"; return std::nullopt; }
        byIndex.push_back(match->second);
    }

    const std::uint64_t frameIntervalNs = 1'000'000'000ull / fps;
    const std::uint64_t sessionEndNs = frames->back().timestampNs + frameIntervalNs;
    const auto events = input_session::readInputCsv(session / "inputs.csv", error);
    if (!events) return std::nullopt;
    // The manifest flag is read when recording starts, so a level that turns on
    // dual mode later shows only in states.csv (player 2 values on those frames).
    const bool dualMode = manifestJson.find("\"dual_mode\": true") != std::string::npos
                          || statesHavePlayer2(session / "states.csv");
    if (!input_session::checkInputs(*events, sessionEndNs, error, dualMode)) return std::nullopt;

    // Clearance per frame, in reference pixels (360 px wide). Frames without a
    // usable player or hazard set have no sample.
    const double scale = image_parser::kReferenceCaptureWidth / static_cast<double>(width);
    Result result;
    {
        std::string dropsText;
        if (readText(session / "capture_drops.csv", dropsText)) {
            recorder::DropCounts drops;
            if (!recorder::parseDropsCsv(dropsText, drops)) { error = "capture_drops_invalid"; return std::nullopt; }
            result.dropsReported = true;
            result.inputsDropped = drops.inputsDropped;
            result.touchesDropped = drops.touchesDropped;
            result.noBufferDrops = drops.noBufferDrops;
            result.lossy = drops.any();
        }
    }
    result.dualMode = dualMode;
    result.levelName = levelName ? *levelName : std::string("unknown");
    result.frameCount = frames->size();
    // Frames after the last movement are the end screen; they are not gameplay.
    const std::size_t active = activeFrameCount(session / "states.csv", *frames, fps);
    result.analyzedFrames = active;
    result.endScreenFrames = frames->size() - active;
    std::vector<std::optional<double>> frameClearance(frames->size());
    std::vector<bool> framePlayerOnly(frames->size(), false);   // player present, no hazard (A15)
    std::vector<double> allClearances;
    // A21: the spike under the player at spawn is not a hazard to the run; ignore it throughout.
    result.ignoredSpawnHazardIds = spawnOverlapHazardIds(byIndex, active);
    const auto ignoredSpawnHazard = [&](std::uint64_t id) {
        return std::find(result.ignoredSpawnHazardIds.begin(), result.ignoredSpawnHazardIds.end(), id)
               != result.ignoredSpawnHazardIds.end();
    };
    // A27: solid blocks from level_objects.csv, with the pixel scale fitted from the hazards that
    // are in both files.
    std::vector<solids::Solid> solidList;
    std::optional<double> pixelsPerUnit;
    std::unordered_map<std::uint64_t, std::array<solids::Pose, 2>> poseBySequence;
    {
        std::string objectsText, objectsError;
        auto objects = readText(session / "level_objects.csv", objectsText)
            ? level::parseLevelObjectsCsv(objectsText, objectsError) : std::nullopt;
        poseBySequence = readStatePoses(session / "states.csv");
        if (objects && !poseBySequence.empty()) {
            solidList = solids::collectSolids(*objects);
            result.solidSolids = solidList.size();
            std::unordered_map<std::uint64_t, const level::LevelObject*> byId;
            for (const auto& o : *objects) byId[o.index] = &o;
            std::vector<solids::ScalePair> pairs;
            for (std::size_t i = 0; i < active && pairs.size() < 400; ++i) {
                if (byIndex[i]->status == image_parser::GeometryStatus::Unsupported) continue;
                for (const auto& e : byIndex[i]->entities) {
                    if (e.kind != image_parser::EntityKind::Hazard) continue;
                    const auto it = byId.find(e.id);
                    if (it == byId.end() || !it->second->outerBox) continue;
                    pairs.push_back({e.bounds.right - e.bounds.left, it->second->outerBox->maxX - it->second->outerBox->minX});
                }
            }
            pixelsPerUnit = solids::fitPixelsPerUnit(std::move(pairs));
            result.solidStatus = (!solidList.empty() && pixelsPerUnit) ? "measured" : "unsupported";
        }
    }
    const bool solidsOn = result.solidStatus == "measured";

    for (std::size_t i = 0; i < active; ++i) {
        const auto& g = *byIndex[i];
        if (g.status == image_parser::GeometryStatus::Unsupported) { ++result.unsupportedFrames; continue; }
        if (g.phase != image_parser::Phase::ActiveGameplay) { ++result.inactiveFrames; continue; }
        std::vector<const image_parser::Rect*> players, hazards;
        std::vector<const image_parser::Rect*> hazardBoxes;   // A29: outer box per player when recorded
        std::vector<std::uint64_t> playerIds;
        for (const auto& e : g.entities) {
            if (e.kind == image_parser::EntityKind::Player) { players.push_back(&e.bounds); playerIds.push_back(e.id); }
            if (e.kind == image_parser::EntityKind::Hazard && !ignoredSpawnHazard(e.id))
                hazards.push_back(&e.bounds);
        }
        if (players.empty()) continue;
        bool allOuter = true;
        for (std::size_t k = 0; k < players.size(); ++k) {
            const image_parser::Rect* box = players[k];
            bool outer = false;
            for (const auto& e : g.entities)
                if (e.kind == image_parser::EntityKind::PlayerOuter && e.id == playerIds[k]) { box = &e.bounds; outer = true; break; }
            hazardBoxes.push_back(box);
            allOuter = allOuter && outer;
        }
        if (!hazards.empty()) { if (allOuter) ++result.hazardBoxOuterFrames; else ++result.hazardBoxInnerFrames; }
        double closest = std::numeric_limits<double>::infinity();
        for (const auto* p : hazardBoxes)
            for (const auto* h : hazards)
                closest = std::min(closest, image_parser::rectangleClearance(*p, *h) * scale);
        // A27: the nearest solid that can kill the player, in the same reference pixels.
        bool solidBinds = false;
        if (solidsOn) {
            const auto poses = poseBySequence.find((*frames)[i].sequence);
            if (poses != poseBySequence.end()) {
                for (std::size_t k = 0; k < players.size() && k < 2; ++k) {
                    const auto& r = *players[k];
                    const auto gap = solids::nearestThreatGap(solidList, poses->second[k],
                                                              (r.right - r.left) / 2.0 / *pixelsPerUnit,
                                                              (r.bottom - r.top) / 2.0 / *pixelsPerUnit);
                    if (gap && *gap * *pixelsPerUnit * scale < closest) {
                        closest = *gap * *pixelsPerUnit * scale;
                        solidBinds = true;
                    }
                }
            }
        }
        if (!std::isfinite(closest)) { if (hazards.empty()) framePlayerOnly[i] = true; continue; }
        frameClearance[i] = closest;
        allClearances.push_back(closest);
        if (solidBinds) ++result.solidBindingFrames;
    }
    result.clearance = image_parser::clearanceStatistics(allClearances,
                                                         result.unsupportedFrames > 0);

    // 100 blocks of frames (fewer if the session has fewer frames).
    const std::size_t blockCount = std::min<std::size_t>(kBlockCount, active);
    const auto blockOf = [&](std::size_t frameIndex) {
        return frameIndex * blockCount / active;
    };
    result.blocks.resize(blockCount);
    std::vector<std::vector<double>> blockClearances(blockCount);
    std::vector<std::vector<double>> blockPressClearances(blockCount);
    for (std::size_t b = 0; b < blockCount; ++b) {
        result.blocks[b].index = static_cast<std::uint32_t>(b);
    }
    for (std::size_t i = 0; i < active; ++i) {
        const auto b = blockOf(i);
        if (i == 0 || blockOf(i - 1) != b) result.blocks[b].firstFrame = i;
        result.blocks[b].lastFrame = i;
        if (frameClearance[i]) blockClearances[b].push_back(*frameClearance[i]);
    }

    // Sections of about 5 seconds, counted in frames at the declared fps.
    const std::size_t sectionFrames = static_cast<std::size_t>(fps) * 5;
    const std::size_t sectionCount = (active + sectionFrames - 1) / sectionFrames;
    result.sections.resize(sectionCount);
    std::vector<std::vector<double>> sectionClearances(sectionCount);
    for (std::size_t s = 0; s < sectionCount; ++s) result.sections[s].index = static_cast<std::uint32_t>(s);
    for (std::size_t i = 0; i < active; ++i) {
        auto& section = result.sections[i / sectionFrames];
        if (i % sectionFrames == 0) section.firstFrame = i;
        section.lastFrame = i;
        if (frameClearance[i]) sectionClearances[i / sectionFrames].push_back(*frameClearance[i]);
        if (frameClearance[i] || framePlayerOnly[i]) ++section.playerFrames;
        if (framePlayerOnly[i]) ++section.hazardFreeFrames;
    }

    for (const auto& e : *events) {
        const std::size_t frame = frameShowingEvent(*frames, e.timeNs);
        if (frame >= active) { ++result.endScreenInputs; continue; }
        auto& block = result.blocks[blockOf(frame)];
        auto& section = result.sections[frame / sectionFrames];
        const std::size_t player = (dualMode && !e.player1) ? 1 : 0;
        if (e.down) {
            ++block.presses;
            ++section.presses;
            ++block.playerPresses[player];
            ++section.playerPresses[player];
            ++result.playerPressCount[player];
            ++result.pressCount;
            if (frameClearance[frame]) blockPressClearances[blockOf(frame)].push_back(*frameClearance[frame]);
        } else {
            ++block.releases;
            ++section.releases;
            ++block.playerReleases[player];
            ++section.playerReleases[player];
            ++result.playerReleaseCount[player];
            ++result.releaseCount;
        }
    }

    // Substage 2: check presses against the recorded motion.
    {
        std::string statesText;
        std::vector<std::uint64_t> sequences;
        sequences.reserve(frames->size());
        for (const auto& stamp : *frames) sequences.push_back(stamp.sequence);
        if (readText(session / "states.csv", statesText)) {
            if (const auto tracks = motion::readStateSamples(statesText, sequences)) {
                std::array<std::vector<std::size_t>, 2> pressFrames, touchFrames;
                for (const auto& e : *events) {
                    if (!e.down) continue;
                    pressFrames[(dualMode && !e.player1) ? 1 : 0].push_back(frameShowingEvent(*frames, e.timeNs));
                }
                std::string touchText;
                if (readText(session / "touches.csv", touchText)) {
                    // The player recorded on a touch is not reliable (R3, and an orb in session e
                    // is logged for player 2 while player 1 bounces), so a touch may explain a
                    // deviation on either player.
                    for (const auto& t : motion::readTouchTimes(touchText)) {
                        const auto frame = frameShowingEvent(*frames, t.timeNs);
                        touchFrames[0].push_back(frame);
                        touchFrames[1].push_back(frame);
                    }
                }
                for (std::size_t p = 0; p < 2; ++p)
                    result.motion[p] = motion::analyzePlayer((*tracks)[p], pressFrames[p], touchFrames[p], active);
                result.motionKnown = true;
            }
        }
    }

    for (std::size_t b = 0; b < blockCount; ++b) {
        auto& block = result.blocks[b];
        block.clearance = image_parser::clearanceStatistics(blockClearances[b]);
        const auto press = image_parser::clearanceStatistics(blockPressClearances[b]);
        block.pressClearanceMeanPx = press.meanPx;
    }

    for (std::size_t s = 0; s < sectionCount; ++s) {
        result.sections[s].clearance = image_parser::clearanceStatistics(sectionClearances[s]);
        for (const double c : sectionClearances[s]) ++result.sections[s].clearanceHistogram[clearanceBin(c)];
    }

    // Close-approach episodes per section and threshold.
    std::array<bool, kCloseThresholdsPx.size()> inside{};
    std::array<std::size_t, kCloseThresholdsPx.size()> lastInside{};
    std::array<bool, kCloseThresholdsPx.size()> hasLast{};
    for (std::size_t i = 0; i < active; ++i) {
        auto& section = result.sections[i / sectionFrames];
        for (std::size_t t = 0; t < kCloseThresholdsPx.size(); ++t) {
            const bool now = frameClearance[i] && *frameClearance[i] < kCloseThresholdsPx[t];
            if (now && !inside[t]) {
                const bool sameAsPrevious = hasLast[t] && i - lastInside[t] <= kEpisodeMergeFrames;
                if (!sameAsPrevious) ++section.closeApproaches[t];
            }
            if (now) { lastInside[t] = i; hasLast[t] = true; }
            inside[t] = now;
        }
    }
    error.clear();
    return result;
}

} // namespace geodan::core::ii_analyzer
