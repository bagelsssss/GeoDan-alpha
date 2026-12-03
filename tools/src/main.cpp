// GeoDan Tools - Geode layer. The GeoDan button on the pause screen and the level page opens the
// hub (hub_popup.hpp); the hub's Tools button opens the switch panel (tools_popup.hpp). The tool
// list and its rules live in core/tool_registry.hpp; what the hub shows lives in core/hub_model.hpp.
#include <Geode/Geode.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/LevelInfoLayer.hpp>
#include <Geode/ui/Popup.hpp>

#include "hub_popup.hpp"

class $modify(GeoDanToolsPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        auto* playLayer = PlayLayer::get();
        if (!playLayer || !playLayer->m_level) return;
        // Own menu in the bottom-right corner, above the pause content, so the button does not
        // depend on another menu's layout.
        addGeoDanButton(this, this, menu_selector(GeoDanToolsPauseLayer::onGeoDan));
    }

    void onGeoDan(CCObject*) {
        if (auto* popup = HubPopup::create()) popup->show();
    }
};

// The same button on the level page, next to the level's play controls.
class $modify(GeoDanToolsLevelInfo, LevelInfoLayer) {
    bool init(GJGameLevel* level, bool challenge) {
        if (!LevelInfoLayer::init(level, challenge)) return false;
        addGeoDanButton(this, this, menu_selector(GeoDanToolsLevelInfo::onGeoDan));
        return true;
    }

    void onGeoDan(CCObject*) {
        if (auto* popup = HubPopup::create()) popup->show();
    }
};
