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

    // Настройки из вкладки Settings
    float speedhackValue = 0.50f;
    bool speedhackActive = false;
    int targetFps = 120;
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

// --- МЕНЮ U2 BOT С ВКЛАДКАМИ (BOT / SETTINGS) ---

class U2BotPopup : public geode::Popup {
protected:
    CCLabelBMFont* m_statusLabel = nullptr;
    CCLabelBMFont* m_speedLabel = nullptr;
    CCLabelBMFont* m_fpsLabel = nullptr;

    CCNode* m_botTabNode = nullptr;
    CCNode* m_settingsTabNode = nullptr;

    bool setup() {
        this->setTitle("U2 BOT");
        auto winSize = m_mainLayer->getContentSize();

        auto tabMenu = CCMenu::create();
        tabMenu->setPosition({0, 0});
        m_mainLayer->addChild(tabMenu);

        auto botTabSpr = ButtonSprite::create("Bot", "goldFont.fnt", "GJ_button_01.png", 0.8f);
        botTabSpr->setScale(0.65f);
        auto botTabBtn = CCMenuItemSpriteExtra::create(botTabSpr, this, menu_selector(U2BotPopup::onTabBot));
        botTabBtn->setPosition({winSize.width / 2 - 52.f, winSize.height - 42.f});
        tabMenu->addChild(botTabBtn);

        auto settingsTabSpr = ButtonSprite::create("Settings", "goldFont.fnt", "GJ_button_01.png", 0.8f);
        settingsTabSpr->setScale(0.65f);
        auto settingsTabBtn = CCMenuItemSpriteExtra::create(settingsTabSpr, this, menu_selector(U2BotPopup::onTabSettings));
        settingsTabBtn->setPosition({winSize.width / 2 + 52.f, winSize.height - 42.f});
        tabMenu->addChild(settingsTabBtn);

        // --- ВКЛАДКА 1: BOT ---
        m_botTabNode = CCNode::create();
        m_botTabNode->setContentSize(winSize);
        m_botTabNode->setPosition({0, 0});
        m_mainLayer->addChild(m_botTabNode);

        m_statusLabel = CCLabelBMFont::create("", "goldFont.fnt");
        m_statusLabel->setScale(0.52f);
        m_statusLabel->setPosition({winSize.width / 2, winSize.height - 68.f});
        m_botTabNode->addChild(m_statusLabel);
        updateStatus();

        auto botMenu = CCMenu::create();
        botMenu->setPosition({0, 0});
        m_botTabNode->addChild(botMenu);

        auto addBotBtn = [&](const char* text, CCPoint pos, SEL_MenuHandler callback) {
            auto spr = ButtonSprite::create(text, "goldFont.fnt", "GJ_button_01.png", 0.8f);
            spr->setScale(0.72f);
            auto btn = CCMenuItemSpriteExtra::create(spr, this, callback);
            btn->setPosition(pos);
            botMenu->addChild(btn);
        };

        float centerX = winSize.width / 2;
        addBotBtn("Record", {centerX - 65.f, 102.f}, menu_selector(U2BotPopup::onRecord));
        addBotBtn("Play",   {centerX + 65.f, 102.f}, menu_selector(U2BotPopup::onPlay));
        addBotBtn("Stop",   {centerX,        66.f},  menu_selector(U2BotPopup::onStop));
        addBotBtn("Save",   {centerX - 65.f, 30.f},  menu_selector(U2BotPopup::onSave));
        addBotBtn("Load",   {centerX + 65.f, 30.f},  menu_selector(U2BotPopup::onLoad));

        // --- ВКЛАДКА 2: SETTINGS ---
        m_settingsTabNode = CCNode::create();
        m_settingsTabNode->setContentSize(winSize);
        m_settingsTabNode->setPosition({0, 0});
        m_settingsTabNode->setVisible(false);
        m_mainLayer->addChild(m_settingsTabNode);

        auto setMenu = CCMenu::create();
        setMenu->setPosition({0, 0});
        m_settingsTabNode->addChild(setMenu);

        // Speedhack блок
        m_speedLabel = CCLabelBMFont::create("", "goldFont.fnt");
        m_speedLabel->setScale(0.55f);
        m_speedLabel->setPosition({centerX, 104.f});
        m_settingsTabNode->addChild(m_speedLabel);

        auto spdMinusSpr = ButtonSprite::create("-", "goldFont.fnt", "GJ_button_01.png", 0.8f);
        spdMinusSpr->setScale(0.65f);
        auto spdMinusBtn = CCMenuItemSpriteExtra::create(spdMinusSpr, this, menu_selector(U2BotPopup::onSpeedDown));
        spdMinusBtn->setPosition({centerX - 75.f, 104.f});
        setMenu->addChild(spdMinusBtn);

        auto spdPlusSpr = ButtonSprite::create("+", "goldFont.fnt", "GJ_button_01.png", 0.8f);
        spdPlusSpr->setScale(0.65f);
        auto spdPlusBtn = CCMenuItemSpriteExtra::create(spdPlusSpr, this, menu_selector(U2BotPopup::onSpeedUp));
        spdPlusBtn->setPosition({centerX + 75.f, 104.f});
        setMenu->addChild(spdPlusBtn);

        // FPS блок
        m_fpsLabel = CCLabelBMFont::create("", "goldFont.fnt");
        m_fpsLabel->setScale(0.55f);
        m_fpsLabel->setPosition({centerX, 54.f});
        m_settingsTabNode->addChild(m_fpsLabel);

        auto fpsMinusSpr = ButtonSprite::create("-", "goldFont.fnt", "GJ_button_01.png", 0.8f);
        fpsMinusSpr->setScale(0.65f);
        auto fpsMinusBtn = CCMenuItemSpriteExtra::create(fpsMinusSpr, this, menu_selector(U2BotPopup::onFpsDown));
        fpsMinusBtn->setPosition({centerX - 75.f, 54.f});
        setMenu->addChild(fpsMinusBtn);

        auto fpsPlusSpr = ButtonSprite::create("+", "goldFont.fnt", "GJ_button_01.png", 0.8f);
        fpsPlusSpr->setScale(0.65f);
        auto fpsPlusBtn = CCMenuItemSpriteExtra::create(fpsPlusSpr, this, menu_selector(U2BotPopup::onFpsUp));
        fpsPlusBtn->setPosition({centerX + 75.f, 54.f});
        setMenu->addChild(fpsPlusBtn);

        updateSettingsLabels();
        return true;
    }

    void updateStatus() {
        if (!m_statusLabel) return;
        std::string status = "Mode: ";
        if (g_bot.mode == BotState::OFF) status += "OFF";
        else if (g_bot.mode == BotState::RECORD) status += "REC";
        else if (g_bot.mode == BotState::PLAY) status += "PLAY";

        status += " | Acts: " + std::to_string(g_bot.actions.size());
        m_statusLabel->setString(status.c_str());
    }

    void updateSettingsLabels() {
        if (m_speedLabel) {
            m_speedLabel->setString(("Speed: " + formatSpeed(g_bot.speedhackValue)).c_str());
        }
        if (m_fpsLabel) {
            m_fpsLabel->setString(("FPS: " + std::to_string(g_bot.targetFps)).c_str());
        }
    }

    void onTabBot(CCObject*) {
        m_botTabNode->setVisible(true);
        m_settingsTabNode->setVisible(false);
        updateStatus();
    }

    void onTabSettings(CCObject*) {
        m_botTabNode->setVisible(false);
        m_settingsTabNode->setVisible(true);
        updateSettingsLabels();
    }

    void onSpeedDown(CCObject*) {
        g_bot.speedhackValue = std::max(0.10f, g_bot.speedhackValue - 0.10f);
        g_bot.speedhackValue = std::round(g_bot.speedhackValue * 100.f) / 100.f;
        updateSettingsLabels();
        applySpeedhackState();
    }

    void onSpeedUp(CCObject*) {
        g_bot.speedhackValue = std::min(5.00f, g_bot.speedhackValue + 0.10f);
        g_bot.speedhackValue = std::round(g_bot.speedhackValue * 100.f) / 100.f;
        updateSettingsLabels();
        applySpeedhackState();
    }

    void onFpsDown(CCObject*) {
        g_bot.targetFps = std::max(30, g_bot.targetFps - 30);
        updateSettingsLabels();
        applyFpsSetting();
    }

    void onFpsUp(CCObject*) {
        g_bot.targetFps = std::min(360, g_bot.targetFps + 30);
        updateSettingsLabels();
        applyFpsSetting();
    }

    void onRecord(CCObject*) {
        g_bot.actions.clear();
        g_bot.currentFrame = 0;
        g_bot.mode = BotState::RECORD;
        applySpeedhackState();
        updateStatus();
        Notification::create("U2 BOT: Запись включена", NotificationIcon::Info)->show();
    }

    void onPlay(CCObject*) {
        g_bot.playbackIndex = 0;
        g_bot.currentFrame = 0;
        g_bot.mode = BotState::PLAY;
        applySpeedhackState();
        updateStatus();
        Notification::create("U2 BOT: Воспроизведение включено", NotificationIcon::Info)->show();
    }

    void onStop(CCObject*) {
        g_bot.mode = BotState::OFF;
        g_bot.speedhackActive = false;
        applySpeedhackState();
        updateStatus();
        Notification::create("U2 BOT: Остановлено", NotificationIcon::Info)->show();
    }

    void onSave(CCObject*) { saveMacro(); }
    void onLoad(CCObject*) { loadMacro(); updateStatus(); }

public:
    static U2BotPopup* create() {
        auto ret = new U2BotPopup();
        if (ret && ret->init(290.f, 195.f) && ret->setup()) {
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
        PlayLayer::resetLevel();
        g_bot.currentFrame = 0;
        g_bot.playbackIndex = 0;

        if (g_bot.mode == BotState::RECORD) {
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
