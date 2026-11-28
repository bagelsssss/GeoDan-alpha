// A small JSON reader for GeoDan's own files (case files). Portable, no dependencies.
// It parses the full JSON grammar, rejects trailing text, limits nesting depth, and
// reports the first error. It is not a general-purpose library: numbers are doubles
// and object keys keep their order.
#pragma once

#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace geodan::core::json {

struct Value {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool boolean = false;
    double number = 0.0;
    std::string string;
    std::vector<Value> array;
    std::vector<std::pair<std::string, Value>> object;

    bool isNull() const { return type == Type::Null; }
    bool isBool() const { return type == Type::Bool; }
    bool isNumber() const { return type == Type::Number; }
    bool isString() const { return type == Type::String; }
    bool isArray() const { return type == Type::Array; }
    bool isObject() const { return type == Type::Object; }

    // First member with this key, or nullptr. Duplicate keys are rejected by the parser.
    const Value* find(const std::string& key) const {
        if (type != Type::Object) return nullptr;
        for (const auto& member : object) if (member.first == key) return &member.second;
        return nullptr;
    }
};

inline constexpr int kMaxDepth = 64;

class Parser {
public:
    explicit Parser(const std::string& text) : m_text(text) {}

    bool parse(Value& out, std::string& error) {
        skipSpace();
        if (!value(out, 0)) { error = m_error; return false; }
        skipSpace();
        if (m_pos != m_text.size()) { error = fail("trailing_text"); return false; }
        return true;
    }

private:
    const std::string& m_text;
    std::size_t m_pos = 0;
    std::string m_error;

    std::string fail(const std::string& what) {
        m_error = what + "_at_" + std::to_string(m_pos);
        return m_error;
    }
    bool bad(const std::string& what) { fail(what); return false; }

    void skipSpace() {
        while (m_pos < m_text.size()) {
            const char c = m_text[m_pos];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') ++m_pos; else break;
        }
    }
    bool literal(const char* word) {
        const std::string w(word);
        if (m_text.compare(m_pos, w.size(), w) != 0) return false;
        m_pos += w.size();
        return true;
    }

    bool value(Value& out, int depth) {
        if (depth > kMaxDepth) return bad("too_deep");
        if (m_pos >= m_text.size()) return bad("unexpected_end");
        const char c = m_text[m_pos];
        if (c == '{') return object(out, depth);
        if (c == '[') return array(out, depth);
        if (c == '"') { out.type = Value::Type::String; return str(out.string); }
        if (c == 't') { if (!literal("true")) return bad("bad_literal"); out.type = Value::Type::Bool; out.boolean = true; return true; }
        if (c == 'f') { if (!literal("false")) return bad("bad_literal"); out.type = Value::Type::Bool; out.boolean = false; return true; }
        if (c == 'n') { if (!literal("null")) return bad("bad_literal"); out.type = Value::Type::Null; return true; }
        return num(out);
    }

    bool num(Value& out) {
        const std::size_t start = m_pos;
        if (m_pos < m_text.size() && m_text[m_pos] == '-') ++m_pos;
        std::size_t digits = 0;
        if (m_pos < m_text.size() && m_text[m_pos] == '0') { ++m_pos; ++digits; }
        else while (m_pos < m_text.size() && m_text[m_pos] >= '0' && m_text[m_pos] <= '9') { ++m_pos; ++digits; }
        if (digits == 0) { m_pos = start; return bad("bad_number"); }
        if (m_pos < m_text.size() && m_text[m_pos] == '.') {
            ++m_pos;
            std::size_t frac = 0;
            while (m_pos < m_text.size() && m_text[m_pos] >= '0' && m_text[m_pos] <= '9') { ++m_pos; ++frac; }
            if (frac == 0) return bad("bad_number");
        }
        if (m_pos < m_text.size() && (m_text[m_pos] == 'e' || m_text[m_pos] == 'E')) {
            ++m_pos;
            if (m_pos < m_text.size() && (m_text[m_pos] == '+' || m_text[m_pos] == '-')) ++m_pos;
            std::size_t exp = 0;
            while (m_pos < m_text.size() && m_text[m_pos] >= '0' && m_text[m_pos] <= '9') { ++m_pos; ++exp; }
            if (exp == 0) return bad("bad_number");
        }
        const std::string token = m_text.substr(start, m_pos - start);
        char* endPtr = nullptr;
        const double v = std::strtod(token.c_str(), &endPtr);
        if (endPtr != token.c_str() + token.size() || !std::isfinite(v)) { m_pos = start; return bad("bad_number"); }
        out.type = Value::Type::Number;
        out.number = v;
        return true;
    }

    static void appendUtf8(std::string& out, unsigned code) {
        if (code < 0x80) out += static_cast<char>(code);
        else if (code < 0x800) { out += static_cast<char>(0xC0 | (code >> 6)); out += static_cast<char>(0x80 | (code & 0x3F)); }
        else { out += static_cast<char>(0xE0 | (code >> 12)); out += static_cast<char>(0x80 | ((code >> 6) & 0x3F)); out += static_cast<char>(0x80 | (code & 0x3F)); }
    }

    bool str(std::string& out) {
        out.clear();
        ++m_pos; // opening quote
        while (true) {
            if (m_pos >= m_text.size()) return bad("unterminated_string");
            const unsigned char c = static_cast<unsigned char>(m_text[m_pos++]);
            if (c == '"') return true;
            if (c < 0x20) return bad("control_in_string");
            if (c != '\\') { out += static_cast<char>(c); continue; }
            if (m_pos >= m_text.size()) return bad("unterminated_string");
            const char e = m_text[m_pos++];
            switch (e) {
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                case '/': out += '/'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u': {
                    if (m_pos + 4 > m_text.size()) return bad("bad_escape");
                    unsigned code = 0;
                    for (int i = 0; i < 4; ++i) {
                        const char h = m_text[m_pos++];
                        code <<= 4;
                        if (h >= '0' && h <= '9') code |= static_cast<unsigned>(h - '0');
                        else if (h >= 'a' && h <= 'f') code |= static_cast<unsigned>(h - 'a' + 10);
                        else if (h >= 'A' && h <= 'F') code |= static_cast<unsigned>(h - 'A' + 10);
                        else return bad("bad_escape");
                    }
                    // Surrogate halves are not combined; they become the replacement character.
                    if (code >= 0xD800 && code <= 0xDFFF) code = 0xFFFD;
                    appendUtf8(out, code);
                    break;
                }
                default: return bad("bad_escape");
            }
        }
    }

    bool array(Value& out, int depth) {
        out.type = Value::Type::Array;
        ++m_pos; // [
        skipSpace();
        if (m_pos < m_text.size() && m_text[m_pos] == ']') { ++m_pos; return true; }
        while (true) {
            skipSpace();
            Value item;
            if (!value(item, depth + 1)) return false;
            out.array.push_back(std::move(item));
            skipSpace();
            if (m_pos >= m_text.size()) return bad("unterminated_array");
            if (m_text[m_pos] == ',') { ++m_pos; continue; }
            if (m_text[m_pos] == ']') { ++m_pos; return true; }
            return bad("bad_array");
        }
    }

    bool object(Value& out, int depth) {
        out.type = Value::Type::Object;
        ++m_pos; // {
        skipSpace();
        if (m_pos < m_text.size() && m_text[m_pos] == '}') { ++m_pos; return true; }
        while (true) {
            skipSpace();
            if (m_pos >= m_text.size() || m_text[m_pos] != '"') return bad("bad_key");
            std::string key;
            if (!str(key)) return false;
            for (const auto& member : out.object) if (member.first == key) return bad("duplicate_key");
            skipSpace();
            if (m_pos >= m_text.size() || m_text[m_pos] != ':') return bad("missing_colon");
            ++m_pos;
            skipSpace();
            Value item;
            if (!value(item, depth + 1)) return false;
            out.object.emplace_back(std::move(key), std::move(item));
            skipSpace();
            if (m_pos >= m_text.size()) return bad("unterminated_object");
            if (m_text[m_pos] == ',') { ++m_pos; continue; }
            if (m_text[m_pos] == '}') { ++m_pos; return true; }
            return bad("bad_object");
        }
    }
};

inline bool parse(const std::string& text, Value& out, std::string& error) {
    Parser parser(text);
    return parser.parse(out, error);
}

} // namespace geodan::core::json
