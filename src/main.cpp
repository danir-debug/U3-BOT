#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/ui/Popup.hpp>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <vector>

using namespace geode::prelude;

// --- СТРУКТУРЫ ДАННЫХ ---

struct MacroAction {
    int frame;
    bool down;
    int button;
    bool isPlayer1;
};

struct BotState {
    enum Mode { OFF, RECORD, PLAY } mode = OFF;
    int currentFrame = 0;
    std::vector<MacroAction> actions;
    size_t playbackIndex = 0;

    // Настройки в правой панели (без рендера)
    float speedhackValue = 0.50f;
    bool speedhackActive = false;
    int targetFps = 120;
    bool autoSafeMode = true;
    bool autoReleaseOnStop = true;
} g_bot;

// --- ПРИМЕНЕНИЕ СПИДХАКА И FPS ---

void applySpeedhackState() {
    auto scheduler = CCDirector::sharedDirector()->getScheduler();
    if (!scheduler) return;

    if (g_bot.mode == BotState::RECORD && g_bot.speedhackActive) {
        scheduler->setTimeScale(g_bot.speedhackValue);
    } else {
        scheduler->setTimeScale(1.0f);
    }
}

void applyFpsSetting() {
    if (g_bot.targetFps < 30) g_bot.targetFps = 30;
    if (g_bot.targetFps > 360) g_bot.targetFps = 360;

    if (auto app = CCApplication::sharedApplication()) {
        app->setAnimationInterval(1.0f / static_cast<float>(g_bot.targetFps));
    }
}

std::string formatSpeed(float v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.2fx", v);
    return std::string(buf);
}

// --- СОХРАНЕНИЕ И ЗАГРУЗКА (JSON) ---

std::filesystem::path getMacroPath() {
    return Mod::get()->getSaveDir() / "u2_macro.json";
}

void saveMacro() {
    auto arr = matjson::Value::array();
    for (const auto& act : g_bot.actions) {
        auto obj = matjson::Value::object();
        obj["f"] = act.frame;
        obj["d"] = act.down;
        obj["b"] = act.button;
        obj["p1"] = act.isPlayer1;
        arr.push(obj);
    }

    std::ofstream file(getMacroPath());
    if (file.is_open()) {
        file << arr.dump();
        file.close();
        Notification::create("U2 BOT: Макрос сохранен!", NotificationIcon::Success)->show();
    } else {
        Notification::create("U2 BOT: Ошибка сохранения!", NotificationIcon::Error)->show();
    }
}

void loadMacro() {
    auto path = getMacroPath();
    if (!std::filesystem::exists(path)) {
        Notification::create("U2 BOT: Файл u2_macro.json не найден!", NotificationIcon::Warning)->show();
        return;
    }

    std::ifstream file(path);
    auto res = matjson::parse(file);
    if (!res) {
        Notification::create("U2 BOT: Ошибка чтения файла!", NotificationIcon::Error)->show();
        return;
    }

    g_bot.actions.clear();
    auto val = res.unwrap();
    if (val.isArray()) {
        for (const auto& item : val.asArray().unwrap()) {
            MacroAction act;
            act.frame = item["f"].asInt().unwrapOr(0);
            act.down = item["d"].asBool().unwrapOr(false);
            act.button = item["b"].asInt().unwrapOr(1);
            act.isPlayer1 = item["p1"].asBool().unwrapOr(true);
            g_bot.actions.push_back(act);
        }
        Notification::create("U2 BOT: Загружено действий: " + std::to_string(g_bot.actions.size()), NotificationIcon::Success)->show();
    }
}

// --- ВСПОМОГАТЕЛЬНЫЕ ПАНЕЛИ В СТИЛЕ СКРИНШОТА ---

CCLayerGradient* createPanelBox(CCSize size, ccColor4B topColor, ccColor4B bottomColor, ccColor4B borderColor = {170, 195, 255, 190}) {
    auto panel = CCLayerGradient::create(topColor, bottomColor);
    panel->setContentSize(size);
    panel->ignoreAnchorPointForPosition(false);
    panel->setAnchorPoint({0.5f, 0.5f});

    float t = 1.5f;
    auto topLine = CCLayerColor::create(borderColor, size.width, t);
    topLine->setPosition({0.f, size.height - t});
    panel->addChild(topLine);

    auto botLine = CCLayerColor::create(borderColor, size.width, t);
    botLine->setPosition({0.f, 0.f});
    panel->addChild(botLine);

    auto leftLine = CCLayerColor::create(borderColor, t, size.height);
    leftLine->setPosition({0.f, 0.f});
    panel->addChild(leftLine);

    auto rightLine = CCLayerColor::create(borderColor, t, size.height);
    rightLine->setPosition({size.width - t, 0.f});
    panel->addChild(rightLine);

    return panel;
}

// --- МЕНЮ U2 BOT (ЛЕВАЯ ПАНЕЛЬ MACRO + ПРАВАЯ ПАНЕЛЬ SETTINGS, БЕЗ RENDER) ---

class U2BotPopup : public geode::Popup {
protected:
    CCLabelBMFont* m_actionsLabel = nullptr;
    CCLabelBMFont* m_modeLabel = nullptr;
    CCLabelBMFont* m_speedValueLabel = nullptr;
    CCLabelBMFont* m_fpsValueLabel = nullptr;
    CCLabelBMFont* m_safeModeLabel = nullptr;
    CCLabelBMFont* m_releaseLabel = nullptr;

    bool setup() {
        this->setTitle("U2 BOT");
        auto winSize = m_mainLayer->getContentSize();

        // Тёмный градиентный фон всего окна
        auto bgGrad = CCLayerGradient::create({22, 27, 68, 245}, {45, 28, 86, 245});
        bgGrad->setContentSize({winSize.width - 14.f, winSize.height - 14.f});
        bgGrad->ignoreAnchorPointForPosition(false);
        bgGrad->setAnchorPoint({0.5f, 0.5f});
        bgGrad->setPosition({winSize.width / 2.f, winSize.height / 2.f - 4.f});
        m_mainLayer->addChild(bgGrad, -1);

        float panelW = (winSize.width - 36.f) / 2.f;
        float panelH = winSize.height - 46.f;
        float centerY = winSize.height / 2.f - 10.f;
        float leftX = winSize.width / 2.f - panelW / 2.f - 5.f;
        float rightX = winSize.width / 2.f + panelW / 2.f + 5.f;

        // --- ЛЕВАЯ ПАНЕЛЬ: MACRO ---
        auto leftPanel = createPanelBox({panelW, panelH}, {62, 56, 152, 225}, {38, 34, 105, 225});
        leftPanel->setPosition({leftX, centerY});
        m_mainLayer->addChild(leftPanel);

        auto macroTitle = CCLabelBMFont::create("Macro", "goldFont.fnt");
        macroTitle->setScale(0.62f);
        macroTitle->setColor({255, 165, 90});
        macroTitle->setPosition({panelW / 2.f, panelH - 16.f});
        leftPanel->addChild(macroTitle);

        m_actionsLabel = CCLabelBMFont::create("", "chatFont.fnt");
        m_actionsLabel->setScale(0.62f);
        m_actionsLabel->setAnchorPoint({0.f, 0.5f});
        m_actionsLabel->setPosition({12.f, panelH - 18.f});
        leftPanel->addChild(m_actionsLabel);

        m_modeLabel = CCLabelBMFont::create("", "chatFont.fnt");
        m_modeLabel->setScale(0.58f);
        m_modeLabel->setAnchorPoint({1.f, 0.5f});
        m_modeLabel->setColor({180, 220, 255});
        m_modeLabel->setPosition({panelW - 12.f, panelH - 18.f});
        leftPanel->addChild(m_modeLabel);

        auto leftMenu = CCMenu::create();
        leftMenu->setPosition({0.f, 0.f});
        leftPanel->addChild(leftMenu);

        // Индикаторы-квадратики над Record и Play как на референсе
        auto recBox = createPanelBox({24.f, 24.f}, {55, 55, 75, 220}, {35, 35, 50, 220}, {210, 215, 235, 220});
        recBox->setPosition({panelW * 0.28f, panelH * 0.64f});
        leftPanel->addChild(recBox);

        auto playBox = createPanelBox({24.f, 24.f}, {55, 55, 75, 220}, {35, 35, 50, 220}, {210, 215, 235, 220});
        playBox->setPosition({panelW * 0.72f, panelH * 0.64f});
        leftPanel->addChild(playBox);

        auto addLeftBtn = [&](const char* text, CCPoint pos, float scale, SEL_MenuHandler cb) {
            auto spr = ButtonSprite::create(text, "goldFont.fnt", "GJ_button_01.png", 0.8f);
            spr->setScale(scale);
            auto btn = CCMenuItemSpriteExtra::create(spr, this, cb);
            btn->setPosition(pos);
            leftMenu->addChild(btn);
        };

        addLeftBtn("Record", {panelW * 0.28f, panelH * 0.44f}, 0.55f, menu_selector(U2BotPopup::onRecord));
        addLeftBtn("Play",   {panelW * 0.72f, panelH * 0.44f}, 0.55f, menu_selector(U2BotPopup::onPlay));

        addLeftBtn("Save",  {panelW * 0.22f, panelH * 0.20f}, 0.50f, menu_selector(U2BotPopup::onSave));
        addLeftBtn("Load",  {panelW * 0.50f, panelH * 0.20f}, 0.50f, menu_selector(U2BotPopup::onLoad));
        addLeftBtn("Clear", {panelW * 0.78f, panelH * 0.20f}, 0.50f, menu_selector(U2BotPopup::onClear));

        // --- ПРАВАЯ ПАНЕЛЬ: SETTINGS ---
        auto rightPanel = createPanelBox({panelW, panelH}, {38, 52, 118, 225}, {24, 34, 84, 225});
        rightPanel->setPosition({rightX, centerY});
        m_mainLayer->addChild(rightPanel);

        auto setTitle = CCLabelBMFont::create("Settings", "goldFont.fnt");
        setTitle->setScale(0.62f);
        setTitle->setColor({255, 165, 90});
        setTitle->setPosition({panelW / 2.f, panelH - 16.f});
        rightPanel->addChild(setTitle);

        auto rightMenu = CCMenu::create();
        rightMenu->setPosition({0.f, 0.f});
        rightPanel->addChild(rightMenu);

        // Строка 1: Speedhack (- / значение / +)
        auto spdTitle = CCLabelBMFont::create("Speedhack:", "chatFont.fnt");
        spdTitle->setScale(0.60f);
        spdTitle->setAnchorPoint({0.f, 0.5f});
        spdTitle->setPosition({14.f, panelH * 0.70f});
        rightPanel->addChild(spdTitle);

        m_speedValueLabel = CCLabelBMFont::create("", "goldFont.fnt");
        m_speedValueLabel->setScale(0.46f);
        m_speedValueLabel->setPosition({panelW * 0.66f, panelH * 0.70f});
        rightPanel->addChild(m_speedValueLabel);

        auto spdMinusSpr = ButtonSprite::create("-", "goldFont.fnt", "GJ_button_01.png", 0.8f);
        spdMinusSpr->setScale(0.46f);
        auto spdMinusBtn = CCMenuItemSpriteExtra::create(spdMinusSpr, this, menu_selector(U2BotPopup::onSpeedDown));
        spdMinusBtn->setPosition({panelW * 0.53f, panelH * 0.70f});
        rightMenu->addChild(spdMinusBtn);

        auto spdPlusSpr = ButtonSprite::create("+", "goldFont.fnt", "GJ_button_01.png", 0.8f);
        spdPlusSpr->setScale(0.46f);
        auto spdPlusBtn = CCMenuItemSpriteExtra::create(spdPlusSpr, this, menu_selector(U2BotPopup::onSpeedUp));
        spdPlusBtn->setPosition({panelW * 0.82f, panelH * 0.70f});
        rightMenu->addChild(spdPlusBtn);

        // Строка 2: FPS (- / значение / +)
        auto fpsTitle = CCLabelBMFont::create("Target FPS:", "chatFont.fnt");
        fpsTitle->setScale(0.60f);
        fpsTitle->setAnchorPoint({0.f, 0.5f});
        fpsTitle->setPosition({14.f, panelH * 0.50f});
        rightPanel->addChild(fpsTitle);

        m_fpsValueLabel = CCLabelBMFont::create("", "goldFont.fnt");
        m_fpsValueLabel->setScale(0.46f);
        m_fpsValueLabel->setPosition({panelW * 0.66f, panelH * 0.50f});
        rightPanel->addChild(m_fpsValueLabel);

        auto fpsMinusSpr = ButtonSprite::create("-", "goldFont.fnt", "GJ_button_01.png", 0.8f);
        fpsMinusSpr->setScale(0.46f);
        auto fpsMinusBtn = CCMenuItemSpriteExtra::create(fpsMinusSpr, this, menu_selector(U2BotPopup::onFpsDown));
        fpsMinusBtn->setPosition({panelW * 0.53f, panelH * 0.50f});
        rightMenu->addChild(fpsMinusBtn);

        auto fpsPlusSpr = ButtonSprite::create("+", "goldFont.fnt", "GJ_button_01.png", 0.8f);
        fpsPlusSpr->setScale(0.46f);
        auto fpsPlusBtn = CCMenuItemSpriteExtra::create(fpsPlusSpr, this, menu_selector(U2BotPopup::onFpsUp));
        fpsPlusBtn->setPosition({panelW * 0.82f, panelH * 0.50f});
        rightMenu->addChild(fpsPlusBtn);

        // Строка 3: Safe Restart при записи
        auto safeTitle = CCLabelBMFont::create("Safe Rec:", "chatFont.fnt");
        safeTitle->setScale(0.60f);
        safeTitle->setAnchorPoint({0.f, 0.5f});
        safeTitle->setPosition({14.f, panelH * 0.30f});
        rightPanel->addChild(safeTitle);

        m_safeModeLabel = CCLabelBMFont::create("", "goldFont.fnt");
        m_safeModeLabel->setScale(0.45f);
        auto safeBtn = CCMenuItemSpriteExtra::create(m_safeModeLabel, this, menu_selector(U2BotPopup::onToggleSafeMode));
        safeBtn->setPosition({panelW * 0.72f, panelH * 0.30f});
        rightMenu->addChild(safeBtn);

        // Нижние кнопки в правой панели (как Buttons / More Settings на референсе)
        auto relSpr = ButtonSprite::create("Auto Release", "goldFont.fnt", "GJ_button_01.png", 0.8f);
        relSpr->setScale(0.46f);
        auto relBtn = CCMenuItemSpriteExtra::create(relSpr, this, menu_selector(U2BotPopup::onToggleAutoRelease));
        relBtn->setPosition({panelW * 0.28f, panelH * 0.13f});
        rightMenu->addChild(relBtn);

        m_releaseLabel = CCLabelBMFont::create("", "chatFont.fnt");
        m_releaseLabel->setScale(0.55f);
        m_releaseLabel->setPosition({panelW * 0.72f, panelH * 0.13f});
        rightPanel->addChild(m_releaseLabel);

        refreshLabels();
        return true;
    }

    void refreshLabels() {
        if (m_actionsLabel) {
            m_actionsLabel->setString(("Actions: " + std::to_string(g_bot.actions.size())).c_str());
        }
        if (m_modeLabel) {
            std::string m = "OFF";
            if (g_bot.mode == BotState::RECORD) m = "REC";
            else if (g_bot.mode == BotState::PLAY) m = "PLAY";
            m_modeLabel->setString(m.c_str());
        }
        if (m_speedValueLabel) {
            m_speedValueLabel->setString(formatSpeed(g_bot.speedhackValue).c_str());
        }
        if (m_fpsValueLabel) {
            m_fpsValueLabel->setString(std::to_string(g_bot.targetFps).c_str());
        }
        if (m_safeModeLabel) {
            m_safeModeLabel->setString(g_bot.autoSafeMode ? "ON" : "OFF");
        }
        if (m_releaseLabel) {
            m_releaseLabel->setString(g_bot.autoReleaseOnStop ? "Rel: ON" : "Rel: OFF");
        }
    }

    void onRecord(CCObject*) {
        g_bot.actions.clear();
        g_bot.currentFrame = 0;
        g_bot.mode = BotState::RECORD;
        applySpeedhackState();
        refreshLabels();
        Notification::create("U2 BOT: Запись включена", NotificationIcon::Info)->show();
    }

    void onPlay(CCObject*) {
        g_bot.playbackIndex = 0;
        g_bot.currentFrame = 0;
        g_bot.mode = BotState::PLAY;
        applySpeedhackState();
        refreshLabels();
        Notification::create("U2 BOT: Воспроизведение включено", NotificationIcon::Info)->show();
    }

    void onClear(CCObject*) {
        g_bot.actions.clear();
        g_bot.currentFrame = 0;
        g_bot.playbackIndex = 0;
        g_bot.mode = BotState::OFF;
        g_bot.speedhackActive = false;
        applySpeedhackState();
        refreshLabels();
        Notification::create("U2 BOT: Макрос очищен", NotificationIcon::Info)->show();
    }

    void onSave(CCObject*) { saveMacro(); }
    void onLoad(CCObject*) { loadMacro(); refreshLabels(); }

    void onSpeedDown(CCObject*) {
        g_bot.speedhackValue = std::max(0.10f, g_bot.speedhackValue - 0.10f);
        g_bot.speedhackValue = std::round(g_bot.speedhackValue * 100.f) / 100.f;
        refreshLabels();
        applySpeedhackState();
    }

    void onSpeedUp(CCObject*) {
        g_bot.speedhackValue = std::min(5.00f, g_bot.speedhackValue + 0.10f);
        g_bot.speedhackValue = std::round(g_bot.speedhackValue * 100.f) / 100.f;
        refreshLabels();
        applySpeedhackState();
    }

    void onFpsDown(CCObject*) {
        g_bot.targetFps = std::max(30, g_bot.targetFps - 30);
        refreshLabels();
        applyFpsSetting();
    }

    void onFpsUp(CCObject*) {
        g_bot.targetFps = std::min(360, g_bot.targetFps + 30);
        refreshLabels();
        applyFpsSetting();
    }

    void onToggleSafeMode(CCObject*) {
        g_bot.autoSafeMode = !g_bot.autoSafeMode;
        refreshLabels();
    }

    void onToggleAutoRelease(CCObject*) {
        g_bot.autoReleaseOnStop = !g_bot.autoReleaseOnStop;
        refreshLabels();
    }

public:
    static U2BotPopup* create() {
        auto ret = new U2BotPopup();
        if (ret && ret->init(420.f, 235.f) && ret->setup()) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }
};

// --- КНОПКА В МЕНЮ ПАУЗЫ ---

class $modify(MyPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();

        auto winSize = CCDirector::sharedDirector()->getWinSize();

        auto spr = CCSprite::createWithSpriteFrameName("GJ_optionsBtn_001.png");
        spr->setScale(0.75f);

        auto btn = CCMenuItemSpriteExtra::create(
            spr,
            this,
            menu_selector(MyPauseLayer::onOpenBot)
        );

        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        btn->setPosition({winSize.width - 42.f, 42.f});
        menu->addChild(btn);
        menu->setZOrder(20);
        this->addChild(menu);
    }

    void onOpenBot(CCObject*) {
        if (auto popup = U2BotPopup::create()) {
            popup->show();
        }
    }
};

// --- ХУКИ НА ИГРУ + КНОПКА ЧАСОВ ПРИ ЗАПИСИ ---

class $modify(MyGameLayer, GJBaseGameLayer) {
    struct Fields {
        CCMenu* m_clockMenu = nullptr;
        CCSprite* m_clockSpr = nullptr;
    };

    void ensureClockButton() {
        auto fields = m_fields.self();
        if (fields->m_clockMenu) return;

        auto winSize = CCDirector::sharedDirector()->getWinSize();

        auto spr = CCSprite::createWithSpriteFrameName("GJ_timeIcon_001.png");
        if (!spr) {
            spr = CCSprite::createWithSpriteFrameName("GJ_optionsBtn_001.png");
        }
        spr->setScale(0.85f);
        fields->m_clockSpr = spr;

        auto btn = CCMenuItemSpriteExtra::create(
            spr,
            this,
            menu_selector(MyGameLayer::onToggleClockSpeedhack)
        );

        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        btn->setPosition({winSize.width - 36.f, winSize.height - 36.f});
        menu->addChild(btn);
        menu->setZOrder(50);
        menu->setVisible(false);

        this->addChild(menu);
        fields->m_clockMenu = menu;
    }

    void syncClockButtonVisibility() {
        ensureClockButton();
        auto fields = m_fields.self();
        if (!fields->m_clockMenu) return;

        bool showClock = (g_bot.mode == BotState::RECORD);
        fields->m_clockMenu->setVisible(showClock);

        if (fields->m_clockSpr) {
            if (g_bot.speedhackActive) {
                fields->m_clockSpr->setColor({120, 255, 140});
            } else {
                fields->m_clockSpr->setColor({255, 255, 255});
            }
        }
    }

    void onToggleClockSpeedhack(CCObject*) {
        if (g_bot.mode != BotState::RECORD) return;

        g_bot.speedhackActive = !g_bot.speedhackActive;
        applySpeedhackState();
        syncClockButtonVisibility();

        if (g_bot.speedhackActive) {
            Notification::create("Speedhack ON (" + formatSpeed(g_bot.speedhackValue) + ")", NotificationIcon::Info)->show();
        } else {
            Notification::create("Speedhack OFF (1.00x)", NotificationIcon::Info)->show();
        }
    }

    void handleButton(bool down, int button, bool isPlayer1) {
        if (g_bot.mode == BotState::RECORD) {
            g_bot.actions.push_back({g_bot.currentFrame, down, button, isPlayer1});
        }
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        syncClockButtonVisibility();
        applySpeedhackState();

        if (g_bot.mode == BotState::PLAY) {
            while (g_bot.playbackIndex < g_bot.actions.size() &&
                   g_bot.actions[g_bot.playbackIndex].frame <= g_bot.currentFrame) {

                auto& act = g_bot.actions[g_bot.playbackIndex];
                GJBaseGameLayer::handleButton(act.down, act.button, act.isPlayer1);
                g_bot.playbackIndex++;
            }
        }

        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);

        if (g_bot.mode != BotState::OFF) {
            g_bot.currentFrame++;
        }
    }
};

class $modify(MyPlayLayer, PlayLayer) {
    void resetLevel() {
        if (g_bot.autoReleaseOnStop) {
            GJBaseGameLayer::handleButton(false, 1, true);
            GJBaseGameLayer::handleButton(false, 1, false);
        }

        PlayLayer::resetLevel();
        g_bot.currentFrame = 0;
        g_bot.playbackIndex = 0;

        if (g_bot.mode == BotState::RECORD && !g_bot.autoSafeMode) {
            g_bot.actions.clear();
        }
        applySpeedhackState();
    }

    void onQuit() {
        g_bot.speedhackActive = false;
        if (auto scheduler = CCDirector::sharedDirector()->getScheduler()) {
            scheduler->setTimeScale(1.0f);
        }
        PlayLayer::onQuit();
    }
};
