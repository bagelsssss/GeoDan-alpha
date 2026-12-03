// Portable test for core/hub_model.hpp. Build (from the repo root):
// g++ -std=c++20 -Wall -Wextra -Werror -pthread -Icore -I. tests/test_hub_model.cpp
#include "hub_model.hpp"

#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

using namespace geodan::core;

static std::uintmax_t sizeOf(const std::string& path) {
    std::error_code ec;
    const auto n = std::filesystem::file_size(path, ec);
    return ec ? 0 : n;
}

static bool sameBytes(const std::string& a, const std::string& b) {
    std::ifstream fa(a, std::ios::binary), fb(b, std::ios::binary);
    if (!fa || !fb) return false;
    std::string sa((std::istreambuf_iterator<char>(fa)), {}), sb((std::istreambuf_iterator<char>(fb)), {});
    return sa == sb;
}

int main() {
    // Sublevels inside a tier: each 0.20 wide, lower bound inclusive.
    assert(hub::badgeFile(1.00) == "badge_01_1_mm.png");
    assert(hub::badgeFile(1.19) == "badge_01_1_mm.png");
    assert(hub::badgeFile(1.20) == "badge_01_1_m.png");
    assert(hub::badgeFile(1.40) == "badge_01_1.png");
    assert(hub::badgeFile(1.60) == "badge_01_1_p.png");
    assert(hub::badgeFile(1.99) == "badge_01_1_pp.png");

    // The numbered tiers and the Greek letters.
    assert(hub::badgeFile(10.50) == "badge_10_10.png");
    assert(hub::badgeFile(11.85) == "badge_11_alpha_pp.png");
    assert(hub::badgeFile(14.45) == "badge_14_delta.png");
    assert(hub::badgeFile(19.20) == "badge_19_iota_m.png");
    assert(hub::badgeFile(20.00) == "badge_19_iota_pp.png");   // 20.00 is still Iota High

    // Kappa has no sublevel marks.
    assert(hub::badgeFile(20.01) == "badge_20_kappa.png");
    assert(hub::badgeFile(50.00) == "badge_20_kappa.png");

    // Outside the scale there is no badge.
    assert(hub::badgeFile(0.99).empty());
    assert(hub::badgeFile(50.01).empty());
    assert(hub::badgeFile(-3.0).empty());
    assert(hub::badgeFile(std::nan("")).empty());

    // Printing.
    assert(hub::formatScore(11.4) == "11.40");
    assert(hub::formatScore(std::nullopt) == "-");
    assert(hub::formatScore(std::nan("")) == "-");
    assert(hub::badgeCaption(std::nullopt) == "Not analysed yet");
    assert(hub::badgeCaption(6.50) == "6th Dan Mid");
    assert(hub::badgeCaption(11.85) == "Alpha Dan High");

    // Every badge the picker can return exists in the mod's resources and is the same file as
    // the one in assets/badges (the source of truth). Run from the repo root.
    int checked = 0;
    for (std::size_t tier = 1; tier <= 20; ++tier) {
        for (const char* sfx : {"_mm", "_m", "", "_p", "_pp"}) {
            if (tier == 20 && std::string(sfx) != "") continue;   // kappa has only the plain badge
            char nn[8];
            std::snprintf(nn, sizeof nn, "%02zu", tier);
            const std::string stem = std::string(nn) + "_" + hub::kSymbolNames[tier - 1] + sfx + ".png";
            const std::string res = "tools/resources/badge_" + stem;
            const std::string src = "assets/badges/" + stem;
            assert(sizeOf(res) > 0 && "badge missing from tools/resources (run tools/badges/install_resources.py)");
            assert(sameBytes(res, src) && "tools/resources badge differs from assets/badges");
            ++checked;
        }
    }
    assert(checked == 96);

    std::puts("Hub model tests passed");
    return 0;
}
