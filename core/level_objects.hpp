// GeoDan level objects (portable, no Geode). The static geometry of one level, written once
// at the start of a recording as level_objects.csv. The trajectory simulator collides against
// it, because hitboxes.csv holds only the player and hazards (BUGLOG A27).
//
// One row per object:
//   index,object_id,type,category,status,vertex_count,vertices,edge,outer_box,inner_box
//   index         object-array index + 1. The same id hitboxes.csv uses for hazards, so the two
//                 files can be joined. Not an editor object id.
//   object_id     The editor object id (1705 is the saw, 8 the spike). Tells block kinds apart
//                 where GameObjectType does not.
//   type          GameObjectType number from the 2.2081 bindings.
//   category      hazard, solid, modifier or unclassified (core/hitbox_model.hpp).
//   status        ok, or a short reason the shape could not be taken (shape_failed,
//                 polygon_too_small, ...). A row that is not ok is still written: an object the
//                 model cannot represent is unsupported, never treated as empty.
//   vertex_count  number of polygon vertices (0 allowed only when status is not ok).
//   vertices      "x y x y ...", level units (the object layer's coordinates, the same space as
//                 the world_x/world_y columns of states.csv). Already rotated: no separate
//                 rotation is stored.
//   edge          "ax ay bx by": the lethal edge of a hazardous slope, else empty. The polygon is
//                 still the whole slope; only this edge kills.
//   outer_box     "minX minY maxX maxY": the game's own rect for the object, getObjectRect().
//   inner_box     the same rect taken with the 0.3 scale the player's inner box uses,
//                 getObjectRect(0.3, 0.3). Which one the game tests a given object against is
//                 BUGLOG A29 and is not settled; both are stored so the model can be fitted.
//                 Either box is empty when the mod could not take it.
// The reader is strict: it names the first problem and returns nothing rather than guess.
#pragma once

#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <limits>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace geodan::core::level {

enum class ObjectCategory { Hazard, Solid, Modifier, Unclassified };

inline const char* categoryName(ObjectCategory c) {
    switch (c) {
        case ObjectCategory::Hazard: return "hazard";
        case ObjectCategory::Solid: return "solid";
        case ObjectCategory::Modifier: return "modifier";
        case ObjectCategory::Unclassified: return "unclassified";
    }
    return "unclassified";
}

inline bool categoryFromName(const std::string& name, ObjectCategory& out) {
    for (const auto c : {ObjectCategory::Hazard, ObjectCategory::Solid, ObjectCategory::Modifier,
                         ObjectCategory::Unclassified}) {
        if (name == categoryName(c)) { out = c; return true; }
    }
    return false;
}

struct Vertex {
    double x = 0.0, y = 0.0;
    bool operator==(const Vertex&) const = default;
};

struct Box {
    double minX = 0.0, minY = 0.0, maxX = 0.0, maxY = 0.0;
    bool operator==(const Box&) const = default;
};

struct Edge {
    Vertex a, b;
    bool operator==(const Edge&) const = default;
};

struct LevelObject {
    std::uint64_t index = 0;   // object-array index + 1, matches hitboxes.csv entity ids
    int objectId = 0;          // editor object id
    int type = 0;              // GameObjectType
    ObjectCategory category = ObjectCategory::Unclassified;
    std::string status = "ok"; // "ok" or a reason code
    std::vector<Vertex> vertices;
    std::optional<Edge> edge;      // lethal edge of a hazardous slope
    std::optional<Box> outerBox;   // getObjectRect()
    std::optional<Box> innerBox;   // getObjectRect(0.3, 0.3)

    bool ok() const { return status == "ok"; }
    bool operator==(const LevelObject&) const = default;
};

inline constexpr const char* kLevelObjectsHeader = "index,object_id,type,category,status,vertex_count,vertices,edge,outer_box,inner_box";

// A reason code is lowercase letters, digits and underscores, so it never needs quoting.
inline bool validStatusToken(const std::string& s) {
    if (s.empty() || s.size() > 40) return false;
    for (const char ch : s)
        if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_')) return false;
    return true;
}

namespace detail {

inline bool finiteBox(const Box& b) {
    return std::isfinite(b.minX) && std::isfinite(b.minY) && std::isfinite(b.maxX) && std::isfinite(b.maxY);
}

} // namespace detail

// CSV text: the header, then one row per object in the order given. Coordinates are written
// with enough digits to read back exactly. Objects whose fields are not writable (a bad status
// token, a non-finite number, an inverted box) are refused with the reason in `error`; nothing
// is silently fixed.
inline std::optional<std::string> levelObjectsCsv(const std::vector<LevelObject>& objects,
                                                  std::string& error) {
    std::ostringstream out;
    out << kLevelObjectsHeader << '\n';
    out << std::setprecision(std::numeric_limits<double>::max_digits10);
    const auto writeBox = [&](const std::optional<Box>& box) {
        if (box) out << box->minX << ' ' << box->minY << ' ' << box->maxX << ' ' << box->maxY;
    };
    for (const auto& o : objects) {
        if (!validStatusToken(o.status)) { error = "bad_status_token"; return std::nullopt; }
        if (o.ok() && o.vertices.size() < 3) { error = "ok_object_needs_3_vertices"; return std::nullopt; }
        for (const auto& box : {o.outerBox, o.innerBox}) {
            if (!box) continue;
            if (!detail::finiteBox(*box)) { error = "non_finite_box"; return std::nullopt; }
            if (box->minX > box->maxX || box->minY > box->maxY) { error = "inverted_box"; return std::nullopt; }
        }
        if (o.edge && (!std::isfinite(o.edge->a.x) || !std::isfinite(o.edge->a.y) ||
                       !std::isfinite(o.edge->b.x) || !std::isfinite(o.edge->b.y))) {
            error = "non_finite_edge";
            return std::nullopt;
        }
        out << o.index << ',' << o.objectId << ',' << o.type << ',' << categoryName(o.category) << ','
            << o.status << ',' << o.vertices.size() << ',';
        for (std::size_t i = 0; i < o.vertices.size(); ++i) {
            if (!std::isfinite(o.vertices[i].x) || !std::isfinite(o.vertices[i].y)) {
                error = "non_finite_vertex";
                return std::nullopt;
            }
            out << (i ? " " : "") << o.vertices[i].x << ' ' << o.vertices[i].y;
        }
        out << ',';
        if (o.edge) out << o.edge->a.x << ' ' << o.edge->a.y << ' ' << o.edge->b.x << ' ' << o.edge->b.y;
        out << ',';
        writeBox(o.outerBox);
        out << ',';
        writeBox(o.innerBox);
        out << '\n';
    }
    error.clear();
    return out.str();
}

namespace detail {

inline std::vector<std::string> splitLines(const std::string& text) {
    std::vector<std::string> lines;
    std::size_t start = 0;
    while (start < text.size()) {
        auto end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(start, end - start);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(std::move(line));
        start = end + 1;
    }
    return lines;
}

template <typename T>
inline bool parseWhole(const std::string& s, T& out) {
    if (s.empty()) return false;
    const auto* first = s.data();
    const auto* last = s.data() + s.size();
    const auto result = std::from_chars(first, last, out);
    return result.ec == std::errc() && result.ptr == last;
}

inline bool parseDouble(const std::string& s, double& out) {
    if (s.empty()) return false;
    for (const char ch : s)
        if (!(std::isdigit(static_cast<unsigned char>(ch)) || ch == '-' || ch == '+' || ch == '.' ||
              ch == 'e' || ch == 'E'))
            return false;
    const auto result = std::from_chars(s.data(), s.data() + s.size(), out);
    return result.ec == std::errc() && result.ptr == s.data() + s.size() && std::isfinite(out);
}

} // namespace detail

// Reads level_objects.csv text. On a problem returns nothing and sets `error` to
// "line <n>: <code>" (line 1 is the header). Indices must be strictly increasing.
inline std::optional<std::vector<LevelObject>> parseLevelObjectsCsv(const std::string& text,
                                                                    std::string& error) {
    const auto lines = detail::splitLines(text);
    const auto fail = [&](std::size_t lineNumber, const char* code) {
        error = "line " + std::to_string(lineNumber) + ": " + code;
        return std::optional<std::vector<LevelObject>>{};
    };
    if (lines.empty() || lines[0] != kLevelObjectsHeader) return fail(1, "bad_header");

    std::vector<LevelObject> objects;
    for (std::size_t n = 1; n < lines.size(); ++n) {
        const auto& line = lines[n];
        const std::size_t lineNumber = n + 1;
        if (line.empty()) return fail(lineNumber, "empty_line");

        // Nine commas: ten fields. None of the list fields contains a comma.
        std::vector<std::string> fields;
        std::size_t start = 0;
        for (int i = 0; i < 9; ++i) {
            const auto comma = line.find(',', start);
            if (comma == std::string::npos) return fail(lineNumber, "wrong_column_count");
            fields.push_back(line.substr(start, comma - start));
            start = comma + 1;
        }
        fields.push_back(line.substr(start));
        if (fields[9].find(',') != std::string::npos) return fail(lineNumber, "wrong_column_count");

        LevelObject o;
        if (!detail::parseWhole(fields[0], o.index) || o.index == 0) return fail(lineNumber, "bad_index");
        if (!objects.empty() && o.index <= objects.back().index) return fail(lineNumber, "index_not_increasing");
        if (!detail::parseWhole(fields[1], o.objectId)) return fail(lineNumber, "bad_object_id");
        if (!detail::parseWhole(fields[2], o.type)) return fail(lineNumber, "bad_type");
        if (!categoryFromName(fields[3], o.category)) return fail(lineNumber, "bad_category");
        if (!validStatusToken(fields[4])) return fail(lineNumber, "bad_status");
        o.status = fields[4];
        std::uint64_t count = 0;
        if (!detail::parseWhole(fields[5], count) || count > 4096) return fail(lineNumber, "bad_vertex_count");

        const auto numbersOf = [&](const std::string& text, std::vector<double>& numbers) {
            std::istringstream list(text);
            std::string token;
            while (list >> token) {
                double value = 0.0;
                if (!detail::parseDouble(token, value)) return false;
                numbers.push_back(value);
            }
            return true;
        };

        std::vector<double> numbers;
        if (!numbersOf(fields[6], numbers)) return fail(lineNumber, "bad_number");
        if (numbers.size() != count * 2) return fail(lineNumber, "vertex_count_mismatch");
        if (o.ok() && count < 3) return fail(lineNumber, "ok_object_needs_3_vertices");
        for (std::size_t i = 0; i < numbers.size(); i += 2) o.vertices.push_back({numbers[i], numbers[i + 1]});

        std::vector<double> edge;
        if (!numbersOf(fields[7], edge)) return fail(lineNumber, "bad_number");
        if (!edge.empty()) {
            if (edge.size() != 4) return fail(lineNumber, "bad_edge");
            o.edge = Edge{{edge[0], edge[1]}, {edge[2], edge[3]}};
        }

        for (int which = 0; which < 2; ++which) {
            std::vector<double> box;
            if (!numbersOf(fields[8 + which], box)) return fail(lineNumber, "bad_number");
            if (box.empty()) continue;
            if (box.size() != 4) return fail(lineNumber, which == 0 ? "bad_outer_box" : "bad_inner_box");
            if (box[0] > box[2] || box[1] > box[3]) return fail(lineNumber, which == 0 ? "bad_outer_box" : "bad_inner_box");
            (which == 0 ? o.outerBox : o.innerBox) = Box{box[0], box[1], box[2], box[3]};
        }
        objects.push_back(std::move(o));
    }
    error.clear();
    return objects;
}

// Axis-aligned bounds of an object's polygon. Nothing for an object with no vertices.
struct Bounds {
    double minX = 0.0, minY = 0.0, maxX = 0.0, maxY = 0.0;
};

inline std::optional<Bounds> boundsOf(const LevelObject& o) {
    if (o.vertices.empty()) return std::nullopt;
    Bounds b{o.vertices[0].x, o.vertices[0].y, o.vertices[0].x, o.vertices[0].y};
    for (const auto& v : o.vertices) {
        b.minX = std::fmin(b.minX, v.x); b.maxX = std::fmax(b.maxX, v.x);
        b.minY = std::fmin(b.minY, v.y); b.maxY = std::fmax(b.maxY, v.y);
    }
    return b;
}

struct Summary {
    std::size_t total = 0, ok = 0, unsupported = 0;
    std::size_t hazards = 0, solids = 0, modifiers = 0, unclassified = 0;
    std::size_t withEdge = 0, withOuterBox = 0, withInnerBox = 0;
};

inline Summary summarize(const std::vector<LevelObject>& objects) {
    Summary s;
    for (const auto& o : objects) {
        ++s.total;
        (o.ok() ? s.ok : s.unsupported) += 1;
        if (o.edge) ++s.withEdge;
        if (o.outerBox) ++s.withOuterBox;
        if (o.innerBox) ++s.withInnerBox;
        switch (o.category) {
            case ObjectCategory::Hazard: ++s.hazards; break;
            case ObjectCategory::Solid: ++s.solids; break;
            case ObjectCategory::Modifier: ++s.modifiers; break;
            case ObjectCategory::Unclassified: ++s.unclassified; break;
        }
    }
    return s;
}

} // namespace geodan::core::level
