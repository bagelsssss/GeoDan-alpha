// Tests for the small JSON reader.
#include "core/mini_json.hpp"

#include <cassert>
#include <cstdio>

using namespace geodan::core::json;

static bool ok(const std::string& text, Value& v) { std::string e; return parse(text, v, e); }
static bool bad(const std::string& text) { Value v; std::string e; return !parse(text, v, e) && !e.empty(); }

int main() {
    Value v;
    assert(ok("{\"a\": 1, \"b\": [true, false, null, \"x\"], \"c\": {\"d\": -2.5e1}}", v));
    assert(v.isObject() && v.find("a")->number == 1.0);
    assert(v.find("b")->array.size() == 4 && v.find("b")->array[0].boolean && v.find("b")->array[2].isNull());
    assert(v.find("c")->find("d")->number == -25.0);
    assert(v.find("missing") == nullptr);

    // Strings and escapes.
    assert(ok("\"a\\n\\t\\\"\\\\\\/\\u0041\\u00e9\"", v) && v.string == "a\n\t\"\\/A\xC3\xA9");
    assert(ok("  \n [ ] ", v) && v.isArray() && v.array.empty());
    assert(ok("{}", v) && v.isObject());
    assert(ok("0", v) && v.number == 0.0);
    assert(ok("-0.5", v) && v.number == -0.5);

    // Malformed input.
    assert(bad(""));
    assert(bad("{"));
    assert(bad("[1,]"));
    assert(bad("{\"a\": 1,}"));
    assert(bad("{\"a\" 1}"));
    assert(bad("{a: 1}"));
    assert(bad("[1 2]"));
    assert(bad("01"));
    assert(bad("1."));
    assert(bad(".5"));
    assert(bad("1e"));
    assert(bad("+1"));
    assert(bad("nul"));
    assert(bad("\"unterminated"));
    assert(bad("\"bad\\q\""));
    assert(bad("\"bad\\u12\""));
    assert(bad("\"tab\there\""));       // raw control character in a string
    assert(bad("{} extra"));
    assert(bad("1e999"));               // not finite
    assert(bad("{\"a\": 1, \"a\": 2}")); // duplicate key
    assert(bad("NaN"));

    // Nesting depth is limited.
    {
        std::string deep(200, '[');
        deep += std::string(200, ']');
        assert(bad(deep));
        std::string fine(60, '[');
        fine += std::string(60, ']');
        assert(ok(fine, v));
    }

    std::puts("Mini JSON tests passed");
    return 0;
}
