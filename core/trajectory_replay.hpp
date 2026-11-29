// Replays a recorded session through core/trajectory_model.hpp and measures how far the model's
// positions are from states.csv. This is how the model is fitted and checked.
//
// Per captured frame the replay needs: how many sub-steps the frame holds (chosen so the model's
// x matches the recorded x), and for a press, the sub-step inside the frame where the button went
// down. The capture timestamps cannot give that sub-step, so it is fitted: the one that makes the
// model's y match the recorded y at that frame. It is the only free number per press.
//
// The replay stops (and says why) at the first frame it cannot model: the end of the run (the
// last frame in which x moved, i.e. before the death), a landing while the button is down
// (`rejump`), or a launch at a speed without fitted jump constants (`unsupported`).
#pragma once

#include "trajectory_model.hpp"

#include <cstdint>
#include <cstdlib>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace geodan::core::trajectory {

struct RecordedFrame {
    double x = 0.0;
    double y = 0.0;
};

struct InputEvent {
    std::int64_t timeNs = 0;
    bool down = false;
};

struct ReplayFrame {
    int frame = 0;
    int substeps = 0;
    int pressAt = -1;
    double yError = 0.0;
    double xError = 0.0;
    Speed speed = Speed::Normal;
};

struct ReplayResult {
    std::vector<ReplayFrame> frames;   // one per compared frame, in order, starting at frame 1
    std::string stop;                  // "end", "rejump" or "unsupported"
    int stopFrame = 0;
    int pressesFitted = 0;
    double worstY = 0.0;
    double worstX = 0.0;
};

namespace detail {

inline std::vector<std::string> splitCsv(const std::string& line) {
    std::vector<std::string> out;
    std::string cell;
    std::stringstream ss(line);
    while (std::getline(ss, cell, ',')) out.push_back(cell);
    if (!line.empty() && line.back() == ',') out.push_back("");
    return out;
}

inline std::string trimCr(std::string s) {
    while (!s.empty() && (s.back() == '\r' || s.back() == '\n')) s.pop_back();
    return s;
}

// Reads a CSV text into rows of named cells; returns the column index of `name` or -1.
struct Table {
    std::vector<std::string> header;
    std::vector<std::vector<std::string>> rows;
    int column(const std::string& name) const {
        for (std::size_t i = 0; i < header.size(); ++i)
            if (header[i] == name) return static_cast<int>(i);
        return -1;
    }
};

inline Table readTable(const std::string& text) {
    Table t;
    std::stringstream ss(text);
    std::string line;
    bool first = true;
    while (std::getline(ss, line)) {
        line = trimCr(line);
        if (line.empty()) continue;
        if (first) { t.header = splitCsv(line); first = false; }
        else t.rows.push_back(splitCsv(line));
    }
    return t;
}

} // namespace detail

// states.csv: columns world_x and world_y (player 1).
inline std::optional<std::vector<RecordedFrame>> parseStates(const std::string& text) {
    const auto t = detail::readTable(text);
    const int cx = t.column("world_x"), cy = t.column("world_y");
    if (cx < 0 || cy < 0) return std::nullopt;
    std::vector<RecordedFrame> out;
    for (const auto& r : t.rows) {
        if (static_cast<int>(r.size()) <= std::max(cx, cy)) return std::nullopt;
        out.push_back({std::atof(r[cx].c_str()), std::atof(r[cy].c_str())});
    }
    return out;
}

// frames.csv: column timestamp_ns.
inline std::optional<std::vector<std::int64_t>> parseFrameTimes(const std::string& text) {
    const auto t = detail::readTable(text);
    const int c = t.column("timestamp_ns");
    if (c < 0) return std::nullopt;
    std::vector<std::int64_t> out;
    for (const auto& r : t.rows) {
        if (static_cast<int>(r.size()) <= c) return std::nullopt;
        out.push_back(std::strtoll(r[c].c_str(), nullptr, 10));
    }
    return out;
}

// inputs.csv: columns time_ns and down.
inline std::optional<std::vector<InputEvent>> parseInputs(const std::string& text) {
    const auto t = detail::readTable(text);
    const int ct = t.column("time_ns"), cd = t.column("down");
    if (ct < 0 || cd < 0) return std::nullopt;
    std::vector<InputEvent> out;
    for (const auto& r : t.rows) {
        if (static_cast<int>(r.size()) <= std::max(ct, cd)) return std::nullopt;
        out.push_back({std::strtoll(r[ct].c_str(), nullptr, 10), r[cd] == "1"});
    }
    return out;
}

inline ReplayResult replaySession(const std::vector<RecordedFrame>& recorded,
                                  const std::vector<std::int64_t>& frameTimes,
                                  const std::vector<InputEvent>& inputs, const Level& level) {
    ReplayResult result;
    result.stop = "end";
    if (recorded.size() < 2) return result;
    // Frame an input belongs to: the first frame whose timestamp is not before it.
    std::vector<int> pressesAt(recorded.size(), 0), releasesAt(recorded.size(), 0);
    for (const auto& in : inputs) {
        for (std::size_t f = 1; f < frameTimes.size() && f < recorded.size(); ++f) {
            if (frameTimes[f] >= in.timeNs) { (in.down ? pressesAt : releasesAt)[f]++; break; }
        }
    }
    int last = 0;
    for (std::size_t k = 1; k < recorded.size(); ++k)
        if (recorded[k].x != recorded[k - 1].x) last = static_cast<int>(k);
    Cube cube;
    cube.x = recorded[0].x;
    cube.y = recorded[0].y;
    for (int k = 1; k <= last; ++k) {
        // Sub-steps in this frame: the count that puts the model's x closest to the recorded x.
        int bestN = 8;
        double bestErr = 1e300;
        for (int n = 1; n <= 14; ++n) {
            Cube t = cube;
            FrameInput in;
            in.substeps = n;
            advanceFrame(t, level, in);
            const double e = std::fabs(t.x - recorded[k].x);
            if (e < bestErr - 1e-9) { bestErr = e; bestN = n; }
        }
        FrameInput in;
        in.substeps = bestN;
        if (releasesAt[k] > 0) in.releaseAt = 0;
        if (pressesAt[k] > 0) {
            double best = 1e300;
            for (int m = 0; m < bestN; ++m) {
                Cube t = cube;
                FrameInput trial = in;
                trial.pressAt = m;
                advanceFrame(t, level, trial);
                const double e = std::fabs(t.y - recorded[k].y);
                if (e < best - 1e-9) { best = e; in.pressAt = m; }
            }
            ++result.pressesFitted;
        }
        const FrameResult fr = advanceFrame(cube, level, in);
        if (fr.unsupported) { result.stop = "unsupported"; result.stopFrame = k; return result; }
        ReplayFrame rf;
        rf.frame = k;
        rf.substeps = bestN;
        rf.pressAt = in.pressAt;
        rf.yError = std::fabs(cube.y - recorded[k].y);
        rf.xError = std::fabs(cube.x - recorded[k].x);
        rf.speed = cube.speed;
        result.frames.push_back(rf);
        result.worstY = std::max(result.worstY, rf.yError);
        result.worstX = std::max(result.worstX, rf.xError);
        if (fr.rejump) { result.stop = "rejump"; result.stopFrame = k; return result; }
    }
    result.stopFrame = last;
    return result;
}

} // namespace geodan::core::trajectory
