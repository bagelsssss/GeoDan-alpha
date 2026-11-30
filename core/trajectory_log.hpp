// GeoDan Level Recorder - trajectory.csv (portable, no Geode).
// What the game's own physics says would happen next, written once per captured frame while
// the recorder runs: if the jump button is held from now on, and if it is released now.
// The tools mod steps two hidden copies of the player (tools/src/eclipse_trajectory.cpp) and
// hands this file the positions; nothing here asks the game.
//
// One row per sampled step of a path:
//   sequence,player,branch,step,dt,x,y,status
//   sequence  the captured frame this prediction was made at (frames.csv, states.csv)
//   player    1 or 2 (2 only in dual runs)
//   branch    held (button down from now on) or released (button up now)
//   step      steps simulated from the frame's own position. step 0 appears only as a death at
//             the very first step.
//   dt        length of one step in the game's own unit (1.0 = one 60 Hz frame; a real session reads 0.25, four steps a frame): the real player's update length divided by the time warp,
//             the same for every step of a path. step * dt is the time ahead. It is in the file
//             because it depends on the game's physics settings and cannot be assumed.
//   x, y      the hidden player's position after that many steps, level units, the same space
//             and the same member (PlayerObject::m_position) as world_x, world_y in states.csv
//   status    ok, or dead: the simulated player was destroyed at this position. Nothing follows
//             a dead row of the same path. A path with no dead row survived its whole horizon.
// Rows are thinned: every `stride` steps, plus the last step. A path that dies always ends on
// its exact death step. The reader is strict: it names the first problem and returns nothing.
// The file is optional: a session recorded without trajectory logging has none.
#pragma once

#include <charconv>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <limits>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace geodan::core::trajlog {

enum class Branch { Held, Released };
enum class Status { Ok, Dead };

inline const char* branchName(Branch b) { return b == Branch::Held ? "held" : "released"; }
inline const char* statusName(Status s) { return s == Status::Ok ? "ok" : "dead"; }

struct Point {
    double x = 0.0, y = 0.0;
    bool operator==(const Point&) const = default;
};

// One simulated path as the mod hands it over.
struct Path {
    int player = 1;
    Branch branch = Branch::Held;
    Point start;                    // the real player's position when the path began
    double stepSeconds = 0.0;       // dt: step length in game units, 1.0 = one 60 Hz frame (not seconds)
    std::vector<Point> positions;   // positions[i] is the position after i + 1 steps
    bool died = false;              // the simulated player was destroyed after positions.size() steps
};

struct Row {
    std::uint64_t sequence = 0;
    int player = 1;
    Branch branch = Branch::Held;
    std::uint32_t step = 0;
    double stepSeconds = 0.0;
    Point position;
    Status status = Status::Ok;
    bool operator==(const Row&) const = default;
};

inline constexpr const char* kHeader = "sequence,player,branch,step,dt,x,y,status";

// Thins a path to rows: steps stride, 2*stride, ... and the last step. A path that died ends
// on a dead row at step positions.size(), placed at the last position it reached (the start
// when it died on the first step). Nothing for a path that has no steps and did not die.
inline std::vector<Row> sampleRows(std::uint64_t sequence, const Path& path, std::uint32_t stride) {
    if (stride == 0) stride = 1;
    std::vector<Row> rows;
    const std::uint32_t last = static_cast<std::uint32_t>(path.positions.size());
    const auto make = [&](std::uint32_t step, const Point& at, Status status) {
        Row r;
        r.sequence = sequence;
        r.player = path.player;
        r.branch = path.branch;
        r.step = step;
        r.stepSeconds = path.stepSeconds;
        r.position = at;
        r.status = status;
        return r;
    };
    for (std::uint32_t step = stride; step < last; step += stride)
        rows.push_back(make(step, path.positions[step - 1], Status::Ok));
    if (path.died) {
        rows.push_back(make(last, last == 0 ? path.start : path.positions[last - 1], Status::Dead));
    } else if (last > 0) {
        rows.push_back(make(last, path.positions[last - 1], Status::Ok));
    }
    return rows;
}

// CSV text: the header, then the rows in the order given. A row the file could not read back
// (a bad player, a non-finite number, step 0 that is not a death) is refused with the reason
// in `error`; nothing is silently fixed.
inline std::optional<std::string> trajectoryCsv(const std::vector<Row>& rows, std::string& error) {
    std::ostringstream out;
    out << kHeader << '\n';
    out << std::setprecision(std::numeric_limits<double>::max_digits10);
    for (const auto& r : rows) {
        if (r.player != 1 && r.player != 2) { error = "bad_player"; return std::nullopt; }
        if (!std::isfinite(r.position.x) || !std::isfinite(r.position.y)) { error = "non_finite_position"; return std::nullopt; }
        if (!std::isfinite(r.stepSeconds) || r.stepSeconds <= 0.0) { error = "bad_step_seconds"; return std::nullopt; }
        if (r.step == 0 && r.status != Status::Dead) { error = "step_zero_not_dead"; return std::nullopt; }
        out << r.sequence << ',' << r.player << ',' << branchName(r.branch) << ',' << r.step << ',' << r.stepSeconds << ','
            << r.position.x << ',' << r.position.y << ',' << statusName(r.status) << '\n';
    }
    error.clear();
    return out.str();
}

namespace detail {

template <typename T>
inline bool parseWhole(const std::string& s, T& out) {
    if (s.empty()) return false;
    const auto result = std::from_chars(s.data(), s.data() + s.size(), out);
    return result.ec == std::errc() && result.ptr == s.data() + s.size();
}

inline bool parseDouble(const std::string& s, double& out) {
    if (s.empty()) return false;
    for (const char ch : s)
        if (!((ch >= '0' && ch <= '9') || ch == '-' || ch == '+' || ch == '.' || ch == 'e' || ch == 'E')) return false;
    const auto result = std::from_chars(s.data(), s.data() + s.size(), out);
    return result.ec == std::errc() && result.ptr == s.data() + s.size() && std::isfinite(out);
}

} // namespace detail

// Reads trajectory.csv text. On a problem returns nothing and sets `error` to
// "line <n>: <code>" (line 1 is the header). Beyond the field checks: sequences never go
// down; within one path (sequence, player, branch) steps strictly increase, and a dead row is
// the last row of its path; dt does not change inside a path.
inline std::optional<std::vector<Row>> parseTrajectoryCsv(const std::string& text, std::string& error) {
    const auto fail = [&](std::size_t lineNumber, const char* code) {
        error = "line " + std::to_string(lineNumber) + ": " + code;
        return std::optional<std::vector<Row>>{};
    };
    std::vector<std::string> lines;
    for (std::size_t start = 0; start < text.size();) {
        auto end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(start, end - start);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(std::move(line));
        start = end + 1;
    }
    if (lines.empty() || lines[0] != kHeader) return fail(1, "bad_header");

    std::vector<Row> rows;
    for (std::size_t n = 1; n < lines.size(); ++n) {
        const std::size_t lineNumber = n + 1;
        if (lines[n].empty()) return fail(lineNumber, "empty_line");
        std::vector<std::string> f;
        for (std::size_t start = 0;;) {
            const auto comma = lines[n].find(',', start);
            if (comma == std::string::npos) { f.push_back(lines[n].substr(start)); break; }
            f.push_back(lines[n].substr(start, comma - start));
            start = comma + 1;
        }
        if (f.size() != 8) return fail(lineNumber, "wrong_column_count");

        Row r;
        int player = 0;
        if (!detail::parseWhole(f[0], r.sequence)) return fail(lineNumber, "bad_sequence");
        if (!detail::parseWhole(f[1], player) || (player != 1 && player != 2)) return fail(lineNumber, "bad_player");
        r.player = player;
        if (f[2] == "held") r.branch = Branch::Held;
        else if (f[2] == "released") r.branch = Branch::Released;
        else return fail(lineNumber, "bad_branch");
        if (!detail::parseWhole(f[3], r.step)) return fail(lineNumber, "bad_step");
        if (!detail::parseDouble(f[4], r.stepSeconds) || r.stepSeconds <= 0.0) return fail(lineNumber, "bad_step_seconds");
        if (!detail::parseDouble(f[5], r.position.x) || !detail::parseDouble(f[6], r.position.y)) return fail(lineNumber, "bad_number");
        if (f[7] == "ok") r.status = Status::Ok;
        else if (f[7] == "dead") r.status = Status::Dead;
        else return fail(lineNumber, "bad_status");
        if (r.step == 0 && r.status != Status::Dead) return fail(lineNumber, "step_zero_not_dead");

        if (!rows.empty()) {
            const Row& prev = rows.back();
            if (r.sequence < prev.sequence) return fail(lineNumber, "sequence_decreasing");
            if (r.sequence == prev.sequence && r.player == prev.player && r.branch == prev.branch) {
                if (prev.status == Status::Dead) return fail(lineNumber, "row_after_dead");
                if (r.step <= prev.step) return fail(lineNumber, "step_not_increasing");
                if (r.stepSeconds != prev.stepSeconds) return fail(lineNumber, "step_seconds_changed");
            }
        }
        rows.push_back(r);
    }
    error.clear();
    return rows;
}

// How far each path got: the step it died at, or none if it survived its horizon.
struct Outcome {
    std::uint64_t sequence = 0;
    int player = 1;
    Branch branch = Branch::Held;
    std::uint32_t lastStep = 0;
    bool died = false;
};

inline std::vector<Outcome> outcomes(const std::vector<Row>& rows) {
    std::vector<Outcome> result;
    for (const auto& r : rows) {
        if (result.empty() || result.back().sequence != r.sequence || result.back().player != r.player ||
            result.back().branch != r.branch) {
            Outcome o;
            o.sequence = r.sequence;
            o.player = r.player;
            o.branch = r.branch;
            result.push_back(o);
        }
        result.back().lastStep = r.step;
        if (r.status == Status::Dead) result.back().died = true;
    }
    return result;
}

} // namespace geodan::core::trajlog
