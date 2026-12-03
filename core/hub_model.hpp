// GeoDan hub model (portable, no Geode). What the hub shows, as plain data and strings:
// which badge image goes with a Dan score, how a score is printed, and the rows of the stats
// panel. The Geode layer (tools/src/hub_popup.hpp) only draws what this returns.
#pragma once

#include "dan_analyzer_model.hpp"

#include <array>
#include <cmath>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>

namespace geodan::core::hub {

// Image names are the symbol names of assets/badges, tier 1 to 20.
inline constexpr std::array<const char*, 20> kSymbolNames = {{
    "1", "2", "3", "4", "5", "6", "7", "8", "9", "10",
    "alpha", "beta", "gamma", "delta", "epsilon", "zeta", "eta", "theta", "iota", "kappa",
}};

// The sublevel mark: low "--", mid/low "-", mid none, mid/high "+", high "++".
inline const char* markSuffix(dan::DanSubdivision s) {
    switch (s) {
        case dan::DanSubdivision::Low: return "_mm";
        case dan::DanSubdivision::MidLow: return "_m";
        case dan::DanSubdivision::Mid: return "";
        case dan::DanSubdivision::MidHigh: return "_p";
        case dan::DanSubdivision::High: return "_pp";
    }
    return "";
}

// Resource file of the badge for a score, such as "badge_11_alpha_pp.png". Empty when the
// score is outside the scale. Kappa has no sublevels (it is everything above 20.00), so it
// always uses the plain badge.
inline std::string badgeFile(double score) {
    const auto band = dan::ratingBandForScore(score);
    if (!band.valid || band.tierIndex < 1 || band.tierIndex > 20) return {};
    char number[8];
    std::snprintf(number, sizeof number, "%02u", static_cast<unsigned>(band.tierIndex));
    std::string name = std::string("badge_") + number + "_" + kSymbolNames[band.tierIndex - 1];
    if (band.tierIndex != 20) name += markSuffix(band.subdivision);
    return name + ".png";
}

// "11.40", or an em dash when there is no value (not analysed yet).
inline std::string formatScore(std::optional<double> score) {
    if (!score || !std::isfinite(*score)) return "-";
    char buf[16];
    std::snprintf(buf, sizeof buf, "%.2f", *score);
    return buf;
}

// The text under the badge: the Dan label, or why there is none.
inline std::string badgeCaption(std::optional<double> score) {
    if (!score) return "Not analysed yet";
    return dan::danLabel(*score);
}

// Stats panel rows. Only things the analyzer measures are listed; values come from the result
// when there is one, and show "-" until then. Carries are the share of active time per gamemode.
struct StatRow { const char* name; };
inline constexpr std::array<StatRow, 5> kSkillsetRows = {{
    {"Duals"}, {"Fast-Paced"}, {"Slow-Paced"}, {"High CPS"}, {"Length (XL/XXL)"},
}};
inline constexpr std::array<StatRow, 8> kCarryRows = {{
    {"Cube"}, {"Ship"}, {"Ball"}, {"UFO"}, {"Wave"}, {"Robot"}, {"Spider"}, {"Swing"},
}};

}  // namespace geodan::core::hub
