// The GeoDan hub: the Dan badge, the Dan estimate, the overall difficulty and Analyze, with a
// "+" that opens the stats panel (skillsets and carries). Header-only; included by main.cpp.
//
// What it shows comes from core/hub_model.hpp. There is no analysis result inside the game yet
// (the analyzers run outside it), so for now the badge is a placeholder, the numbers are "-"
// and Analyze is disabled. When a result exists, set m_dan and m_overall in HubPopup::initPopup.
#pragma once

#include "tools_popup.hpp"

#include <algorithm>
#include <optional>

#include "core/hub_model.hpp"

namespace {

namespace hubmodel = geodan::core::hub;

constexpr float kHubWidth = 300.f;
constexpr float kHubHeight = 250.f;

// Points of a rounded rectangle centred on the origin.
std::vector<CCPoint> roundedRectPoints(float w, float h, float r) {
    std::vector<CCPoint> pts;
    const float x = w / 2.f - r;
    const float y = h / 2.f - r;
    appendArc(pts, ccp(-x, -y), r, M_PI, 3.f * M_PI / 2.f);
    appendArc(pts, ccp(x, -y), r, 3.f * M_PI / 2.f, 2.f * M_PI);
    appendArc(pts, ccp(x, y), r, 0.f, M_PI / 2.f);
    appendArc(pts, ccp(-x, y), r, M_PI / 2.f, M_PI);
    return pts;
}

// A rounded dark card of the given size, centred on the node's middle.
CCNode* makeCard(float w, float h, float r, ccColor4F fill, ccColor4F border) {
    auto* node = CCNode::create();
    node->setContentSize(CCSize(w, h));
    auto* draw = CCDrawNode::create();
    auto pts = roundedRectPoints(w, h, r);
    draw->drawPolygon(pts.data(), static_cast<unsigned int>(pts.size()), fill, 1.f, border);
    draw->setPosition(ccp(w / 2.f, h / 2.f));
    node->addChild(draw);
    return node;
}

// A button face: a rounded card with a centred label. Dimmed when not enabled.
CCNode* makeButtonFace(float w, float h, const char* text, const char* font, float textScale,
                       bool enabled) {
    auto* face = makeCard(w, h, 6.f,
                          enabled ? ccc4f(0.11f, 0.10f, 0.15f, 1.f) : ccc4f(0.13f, 0.12f, 0.15f, 1.f),
                          enabled ? ccc4f(0.62f, 0.50f, 0.28f, 1.f) : ccc4f(0.26f, 0.25f, 0.30f, 1.f));
    if (auto* label = CCLabelBMFont::create(text, font)) {
        label->setScale(textScale);
        label->setPosition(ccp(w / 2.f, h / 2.f));
        if (!enabled) label->setColor(ccc3(110, 110, 118));
        face->addChild(label);
    }
    return face;
}

// A badge image by resource name (flat file in the mod's resources), or nullptr when it
// cannot be loaded. The caller shows a placeholder instead.
CCSprite* loadBadgeSprite(const std::string& file) {
    if (file.empty()) return nullptr;
    const std::string path = Mod::get()->getID() + "/" + file;
    return CCSprite::create(path.c_str());
}

class HubPopup : public geode::Popup {
    CCNode* m_content = nullptr;
    bool m_showStats = false;
    // Filled in when an analysis result exists. Empty means not analysed yet.
    std::optional<double> m_dan;
    std::optional<double> m_overall;

public:
    static HubPopup* create() {
        auto* popup = new HubPopup();
        if (popup && popup->initPopup()) {
            popup->autorelease();
            return popup;
        }
        CC_SAFE_DELETE(popup);
        return nullptr;
    }

private:
    bool initPopup() {
        if (!Popup::init(kHubWidth, kHubHeight)) return false;
        this->setTitle("GeoDan", "goldFont.fnt", 0.6f, 14.f);
        this->rebuild();
        // Same place as the tools panel: against the right edge.
        const auto win = CCDirector::get()->getWinSize();
        m_mainLayer->setPosition(ccp(win.width - kHubWidth / 2.f - kEdgeGap, win.height / 2.f));
        return true;
    }

    void rebuild() {
        if (m_content) m_content->removeFromParent();
        m_content = CCNode::create();
        m_mainLayer->addChild(m_content, 5);
        if (m_showStats) buildStats();
        else buildHome();
    }

    CCLabelBMFont* addLabel(const char* text, const char* font, float scale, CCPoint pos,
                            ccColor3B color, CCPoint anchor = ccp(0.5f, 0.5f)) {
        auto* label = CCLabelBMFont::create(text, font);
        label->setScale(scale);
        label->setAnchorPoint(anchor);
        label->setPosition(pos);
        label->setColor(color);
        m_content->addChild(label);
        return label;
    }

    // The "+" (home) or "x" (stats) button in the top-right corner of the panel.
    void addCornerButton(const char* text, SEL_MenuHandler handler) {
        auto* menu = CCMenu::create();
        menu->setPosition(ccp(0.f, 0.f));
        auto* button = CCMenuItemSpriteExtra::create(
            makeButtonFace(24.f, 24.f, text, "bigFont.fnt", 0.5f, true), this, handler);
        button->setPosition(ccp(kHubWidth - 24.f, kHubHeight - 24.f));
        menu->addChild(button);
        m_content->addChild(menu);
    }

    void buildHome() {
        const float cx = 78.f;

        // Badge, or a placeholder card while there is no result.
        const auto file = m_dan ? hubmodel::badgeFile(*m_dan) : std::string();
        if (auto* badge = loadBadgeSprite(file)) {
            const float box = 100.f;
            const auto size = badge->getContentSize();
            badge->setScale(std::min(box / size.width, box / size.height));
            badge->setPosition(ccp(cx, 150.f));
            m_content->addChild(badge);
        } else {
            auto* card = makeCard(84.f, 84.f, 10.f, ccc4f(0.11f, 0.10f, 0.15f, 1.f),
                                  ccc4f(0.26f, 0.25f, 0.30f, 1.f));
            card->setPosition(ccp(cx - 42.f, 150.f - 42.f));
            m_content->addChild(card);
            addLabel("?", "bigFont.fnt", 0.9f, ccp(cx, 150.f), ccc3(110, 110, 118));
        }
        addLabel(hubmodel::badgeCaption(m_dan).c_str(), "chatFont.fnt", 0.5f, ccp(cx, 92.f),
                 ccc3(190, 190, 190));

        // The two numbers.
        const float rx = 150.f;
        addLabel("Dan estimate", "chatFont.fnt", 0.5f, ccp(rx, 186.f), ccc3(165, 165, 165), ccp(0.f, 0.5f));
        addLabel(hubmodel::formatScore(m_dan).c_str(), "bigFont.fnt", 0.7f, ccp(rx, 164.f),
                 ccc3(255, 255, 255), ccp(0.f, 0.5f));
        addLabel("Overall difficulty", "chatFont.fnt", 0.5f, ccp(rx, 132.f), ccc3(165, 165, 165), ccp(0.f, 0.5f));
        addLabel(hubmodel::formatScore(m_overall).c_str(), "bigFont.fnt", 0.7f, ccp(rx, 110.f),
                 ccc3(255, 255, 255), ccp(0.f, 0.5f));

        addCornerButton("+", menu_selector(HubPopup::onToggleStats));

        auto* menu = CCMenu::create();
        menu->setPosition(ccp(0.f, 0.f));
        m_content->addChild(menu);

        // Tools: opens the switch panel.
        auto* tools = CCMenuItemSpriteExtra::create(
            makeButtonFace(70.f, 22.f, "Tools", "bigFont.fnt", 0.32f, true), this,
            menu_selector(HubPopup::onTools));
        tools->setPosition(ccp(cx, 64.f));
        menu->addChild(tools);

        // Analyze: disabled until the analyzer can run from here.
        auto* analyze = CCMenuItemSpriteExtra::create(
            makeButtonFace(260.f, 28.f, "Analyze this level", "bigFont.fnt", 0.36f, false), this,
            menu_selector(HubPopup::onAnalyze));
        analyze->setEnabled(false);
        analyze->setPosition(ccp(kHubWidth / 2.f, 32.f));
        menu->addChild(analyze);
        addLabel("The analyzers run outside the game for now.", "chatFont.fnt", 0.4f,
                 ccp(kHubWidth / 2.f, 10.f), ccc3(120, 120, 128));
    }

    void buildStats() {
        addCornerButton("x", menu_selector(HubPopup::onToggleStats));

        // Skillsets on the left, carries on the right. Values show "-" until a result exists.
        const float leftX = 18.f;
        const float rightX = 164.f;
        const float valueDx = 118.f;
        const float rowGap = 19.f;
        float y = kHubHeight - 48.f;

        addLabel("SKILLSETS", "goldFont.fnt", 0.4f, ccp(leftX, y), ccc3(255, 255, 255), ccp(0.f, 0.5f));
        addLabel("CARRIES", "goldFont.fnt", 0.4f, ccp(rightX, y), ccc3(255, 255, 255), ccp(0.f, 0.5f));
        y -= 22.f;

        float ly = y;
        for (const auto& row : hubmodel::kSkillsetRows) {
            addLabel(row.name, "chatFont.fnt", 0.5f, ccp(leftX, ly), ccc3(210, 210, 210), ccp(0.f, 0.5f));
            addLabel(hubmodel::formatScore(std::nullopt).c_str(), "chatFont.fnt", 0.5f,
                     ccp(leftX + valueDx - 12.f, ly), ccc3(150, 150, 150), ccp(1.f, 0.5f));
            ly -= rowGap;
        }
        float ry = y;
        for (const auto& row : hubmodel::kCarryRows) {
            addLabel(row.name, "chatFont.fnt", 0.5f, ccp(rightX, ry), ccc3(210, 210, 210), ccp(0.f, 0.5f));
            addLabel(hubmodel::formatScore(std::nullopt).c_str(), "chatFont.fnt", 0.5f,
                     ccp(rightX + valueDx - 12.f, ry), ccc3(150, 150, 150), ccp(1.f, 0.5f));
            ry -= rowGap;
        }
        addLabel("Overall difficulty is on the main panel, not here.", "chatFont.fnt", 0.4f,
                 ccp(kHubWidth / 2.f, 12.f), ccc3(120, 120, 128));
    }

    void onToggleStats(CCObject*) {
        m_showStats = !m_showStats;
        this->rebuild();
    }

    void onTools(CCObject*) {
        if (auto* popup = ToolsPopup::create()) popup->show();
    }

    void onAnalyze(CCObject*) {}
};

// The GeoDan button in the bottom-right corner of a screen. The caller gives the handler that
// opens the hub (a member of its own hook class).
void addGeoDanButton(CCLayer* layer, CCObject* target, SEL_MenuHandler handler) {
    auto* button = CCMenuItemSpriteExtra::create(
        makeButtonFace(78.f, 24.f, "GeoDan", "goldFont.fnt", 0.42f, true), target, handler);
    if (!button) return;
    button->setTag(kToolsButtonTag);
    auto* menu = CCMenu::create();
    if (!menu) return;
    menu->addChild(button);
    const auto win = CCDirector::get()->getWinSize();
    menu->setPosition(ccp(win.width - 50.f, 26.f));
    menu->setZOrder(1000);
    layer->addChild(menu);
}

}  // namespace
