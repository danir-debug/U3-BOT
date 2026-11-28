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

enum class GamemodeKind {
    Cube,
    Ship,
    Ball,
    Ufo,
    Wave,
    Robot,
    Swing
};

struct BotState {
    enum Mode { OFF, RECORD, PLAY } mode = OFF;
    int currentFrame = 0;
    std::vector<MacroAction> actions;
    size_t playbackIndex = 0;

    // Настройки U2 BOT
    float speedhackValue = 0.50f;
    bool speedhackActive = false;
    int targetFps = 120;

    // Safe Rec: при воспроизведении макроса не засчитывать прохождение уровня
    bool safeRec = true;
    bool autoRelease = true;
    bool triggeredSafeBlock = false;

    // Auto-Bot (test): самостоятельное прохождение уровня
    bool autoBotTest = false;
    bool autoBotHolding = false;
    int autoBotHoldTicks = 0;
    int autoBotCooldown = 0;
    GamemodeKind lastGamemode = GamemodeKind::Cube;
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
        Notification::create("U2 BOT: Макрос сохранен", NotificationIcon::Success)->show();
    } else {
        Notification::create("U2 BOT: Ошибка сохранения", NotificationIcon::Error)->show();
    }
}

void loadMacro() {
    auto path = getMacroPath();
    if (!std::filesystem::exists(path)) {
        Notification::create("U2 BOT: Файл не найден", NotificationIcon::Warning)->show();
        return;
    }

    std::ifstream file(path);
    auto res = matjson::parse(file);
    if (!res) {
        Notification::create("U2 BOT: Ошибка чтения JSON", NotificationIcon::Error)->show();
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
        Notification::create("U2 BOT: Загружено " + std::to_string(g_bot.actions.size()) + " действий", NotificationIcon::Success)->show();
    }
}

// --- СОБСТВЕННЫЙ МИНИМАЛИСТИЧНЫЙ UI (ГРАФИТ + БИРЮЗОВЫЙ / ЯНТАРНЫЙ АКЦЕНТ) ---

CCLayerColor* createCard(CCSize size, ccColor4B fill, ccColor4B accent = {55, 215, 200, 140}) {
    auto card = CCLayerColor::create(fill, size.width, size.height);
    card->ignoreAnchorPointForPosition(false);
    card->setAnchorPoint({0.5f, 0.5f});

    auto topAccent = CCLayerColor::create(accent, size.width, 2.f);
    topAccent->setPosition({0.f, size.height - 2.f});
    card->addChild(topAccent);

    auto bottomLine = CCLayerColor::create({255, 255, 255, 28}, size.width, 1.f);
    bottomLine->setPosition({0.f, 0.f});
    card->addChild(bottomLine);

    return card;
}

class U2BotPopup : public geode::Popup {
protected:
    CCLabelBMFont* m_stateBadge = nullptr;
    CCLabelBMFont* m_actsCount = nullptr;
    CCLabelBMFont* m_speedVal = nullptr;
    CCLabelBMFont* m_fpsVal = nullptr;
    ButtonSprite* m_safeBtnSpr = nullptr;
    ButtonSprite* m_relBtnSpr = nullptr;
    ButtonSprite* m_autoBotBtnSpr = nullptr;

    void syncToggleSprites() {
        if (m_safeBtnSpr) {
            m_safeBtnSpr->setString(g_bot.safeRec ? "Safe: ON" : "Safe: OFF");
        }
        if (m_relBtnSpr) {
            m_relBtnSpr->setString(g_bot.autoRelease ? "Rel: ON" : "Rel: OFF");
        }
        if (m_autoBotBtnSpr) {
            m_autoBotBtnSpr->setString(g_bot.autoBotTest ? "Auto-Bot (test): ON" : "Auto-Bot (test): OFF");
        }
    }

    bool setup() {
        this->setTitle("U2 BOT");
        auto winSize = m_mainLayer->getContentSize();

        auto bg = CCLayerColor::create({16, 19, 26, 248}, winSize.width - 12.f, winSize.height - 12.f);
        bg->ignoreAnchorPointForPosition(false);
        bg->setAnchorPoint({0.5f, 0.5f});
        bg->setPosition({winSize.width / 2.f, winSize.height / 2.f - 3.f});
        m_mainLayer->addChild(bg, -1);

        float gap = 10.f;
        float colW = (winSize.width - 36.f - gap) / 2.f;
        float colH = winSize.height - 46.f;
        float midY = winSize.height / 2.f - 9.f;
        float leftCenterX = winSize.width / 2.f - colW / 2.f - gap / 2.f;
        float rightCenterX = winSize.width / 2.f + colW / 2.f + gap / 2.f;

        // --- ЛЕВАЯ КАРТОЧКА: УПРАВЛЕНИЕ МАКРОСОМ ---
        auto leftCard = createCard({colW, colH}, {23, 28, 38, 235}, {55, 215, 200, 180});
        leftCard->setPosition({leftCenterX, midY});
        m_mainLayer->addChild(leftCard);

        auto leftHeader = CCLabelBMFont::create("MACRO ENGINE", "goldFont.fnt");
        leftHeader->setScale(0.46f);
        leftHeader->setColor({110, 240, 225});
        leftHeader->setAnchorPoint({0.f, 0.5f});
        leftHeader->setPosition({12.f, colH - 15.f});
        leftCard->addChild(leftHeader);

        m_stateBadge = CCLabelBMFont::create("", "chatFont.fnt");
        m_stateBadge->setScale(0.56f);
        m_stateBadge->setAnchorPoint({1.f, 0.5f});
        m_stateBadge->setPosition({colW - 12.f, colH - 15.f});
        leftCard->addChild(m_stateBadge);

        m_actsCount = CCLabelBMFont::create("", "chatFont.fnt");
        m_actsCount->setScale(0.62f);
        m_actsCount->setColor({195, 205, 220});
        m_actsCount->setAnchorPoint({0.f, 0.5f});
        m_actsCount->setPosition({12.f, colH - 36.f});
        leftCard->addChild(m_actsCount);

        auto leftMenu = CCMenu::create();
        leftMenu->setPosition({0.f, 0.f});
        leftCard->addChild(leftMenu);

        auto mkBtn = [&](CCMenu* menu, const char* txt, CCPoint pos, float sc, SEL_MenuHandler cb) {
            auto spr = ButtonSprite::create(txt, "goldFont.fnt", "GJ_button_01.png", 0.8f);
            spr->setScale(sc);
            auto btn = CCMenuItemSpriteExtra::create(spr, this, cb);
            btn->setPosition(pos);
            menu->addChild(btn);
        };

        mkBtn(leftMenu, "Record", {colW * 0.27f, colH * 0.50f}, 0.54f, menu_selector(U2BotPopup::onRecord));
        mkBtn(leftMenu, "Play",   {colW * 0.73f, colH * 0.50f}, 0.54f, menu_selector(U2BotPopup::onPlay));
        mkBtn(leftMenu, "Stop",   {colW * 0.50f, colH * 0.31f}, 0.48f, menu_selector(U2BotPopup::onStop));

        mkBtn(leftMenu, "Save",   {colW * 0.22f, colH * 0.14f}, 0.46f, menu_selector(U2BotPopup::onSave));
        mkBtn(leftMenu, "Load",   {colW * 0.50f, colH * 0.14f}, 0.46f, menu_selector(U2BotPopup::onLoad));
        mkBtn(leftMenu, "Clear",  {colW * 0.78f, colH * 0.14f}, 0.46f, menu_selector(U2BotPopup::onClear));

        // --- ПРАВАЯ КАРТОЧКА: ПАРАМЕТРЫ ---
        auto rightCard = createCard({colW, colH}, {23, 28, 38, 235}, {245, 175, 65, 180});
        rightCard->setPosition({rightCenterX, midY});
        m_mainLayer->addChild(rightCard);

        auto rightHeader = CCLabelBMFont::create("PARAMETERS", "goldFont.fnt");
        rightHeader->setScale(0.46f);
        rightHeader->setColor({250, 185, 80});
        rightHeader->setAnchorPoint({0.f, 0.5f});
        rightHeader->setPosition({12.f, colH - 15.f});
        rightCard->addChild(rightHeader);

        auto rightMenu = CCMenu::create();
        rightMenu->setPosition({0.f, 0.f});
        rightCard->addChild(rightMenu);

        auto spdLbl = CCLabelBMFont::create("Speedhack", "chatFont.fnt");
        spdLbl->setScale(0.58f);
        spdLbl->setAnchorPoint({0.f, 0.5f});
        spdLbl->setPosition({12.f, colH * 0.75f});
        rightCard->addChild(spdLbl);

        m_speedVal = CCLabelBMFont::create("", "goldFont.fnt");
        m_speedVal->setScale(0.42f);
        m_speedVal->setPosition({colW * 0.67f, colH * 0.75f});
        rightCard->addChild(m_speedVal);

        mkBtn(rightMenu, "-", {colW * 0.54f, colH * 0.75f}, 0.42f, menu_selector(U2BotPopup::onSpeedDown));
        mkBtn(rightMenu, "+", {colW * 0.82f, colH * 0.75f}, 0.42f, menu_selector(U2BotPopup::onSpeedUp));

        auto fpsLbl = CCLabelBMFont::create("FPS Cap", "chatFont.fnt");
        fpsLbl->setScale(0.58f);
        fpsLbl->setAnchorPoint({0.f, 0.5f});
        fpsLbl->setPosition({12.f, colH * 0.57f});
        rightCard->addChild(fpsLbl);

        m_fpsVal = CCLabelBMFont::create("", "goldFont.fnt");
        m_fpsVal->setScale(0.42f);
        m_fpsVal->setPosition({colW * 0.67f, colH * 0.57f});
        rightCard->addChild(m_fpsVal);

        mkBtn(rightMenu, "-", {colW * 0.54f, colH * 0.57f}, 0.42f, menu_selector(U2BotPopup::onFpsDown));
        mkBtn(rightMenu, "+", {colW * 0.82f, colH * 0.57f}, 0.42f, menu_selector(U2BotPopup::onFpsUp));

        m_safeBtnSpr = ButtonSprite::create(
            g_bot.safeRec ? "Safe: ON" : "Safe: OFF",
            "goldFont.fnt",
            "GJ_button_01.png",
            0.8f
        );
        m_safeBtnSpr->setScale(0.42f);
        auto safeBtn = CCMenuItemSpriteExtra::create(m_safeBtnSpr, this, menu_selector(U2BotPopup::onToggleSafeRec));
        safeBtn->setPosition({colW * 0.27f, colH * 0.36f});
        rightMenu->addChild(safeBtn);

        m_relBtnSpr = ButtonSprite::create(
            g_bot.autoRelease ? "Rel: ON" : "Rel: OFF",
            "goldFont.fnt",
            "GJ_button_01.png",
            0.8f
        );
        m_relBtnSpr->setScale(0.42f);
        auto relBtn = CCMenuItemSpriteExtra::create(m_relBtnSpr, this, menu_selector(U2BotPopup::onToggleAutoRelease));
        relBtn->setPosition({colW * 0.73f, colH * 0.36f});
        rightMenu->addChild(relBtn);

        m_autoBotBtnSpr = ButtonSprite::create(
            g_bot.autoBotTest ? "Auto-Bot (test): ON" : "Auto-Bot (test): OFF",
            "goldFont.fnt",
            "GJ_button_01.png",
            0.8f
        );
        m_autoBotBtnSpr->setScale(0.42f);
        auto autoBotBtn = CCMenuItemSpriteExtra::create(m_autoBotBtnSpr, this, menu_selector(U2BotPopup::onToggleAutoBot));
        autoBotBtn->setPosition({colW * 0.50f, colH * 0.15f});
        rightMenu->addChild(autoBotBtn);

        refreshUI();
        return true;
    }

    void refreshUI() {
        if (m_stateBadge) {
            if (g_bot.mode == BotState::RECORD) {
                m_stateBadge->setString("[REC]");
                m_stateBadge->setColor({255, 95, 95});
            } else if (g_bot.mode == BotState::PLAY) {
                m_stateBadge->setString("[PLAY]");
                m_stateBadge->setColor({95, 255, 155});
            } else {
                m_stateBadge->setString("[IDLE]");
                m_stateBadge->setColor({160, 170, 185});
            }
        }
        if (m_actsCount) {
            m_actsCount->setString(("Actions: " + std::to_string(g_bot.actions.size())).c_str());
        }
        if (m_speedVal) {
            m_speedVal->setString(formatSpeed(g_bot.speedhackValue).c_str());
        }
        if (m_fpsVal) {
            m_fpsVal->setString(std::to_string(g_bot.targetFps).c_str());
        }
        syncToggleSprites();
    }

    void onRecord(CCObject*) {
        g_bot.actions.clear();
        g_bot.currentFrame = 0;
        g_bot.triggeredSafeBlock = false;
        g_bot.mode = BotState::RECORD;
        applySpeedhackState();
        refreshUI();
        Notification::create("U2 BOT: Запись активна", NotificationIcon::Info)->show();
    }

    void onPlay(CCObject*) {
        g_bot.playbackIndex = 0;
        g_bot.currentFrame = 0;
        g_bot.triggeredSafeBlock = false;
        g_bot.mode = BotState::PLAY;
        applySpeedhackState();
        refreshUI();
        Notification::create("U2 BOT: Воспроизведение активно", NotificationIcon::Info)->show();
    }

    void onStop(CCObject*) {
        g_bot.mode = BotState::OFF;
        g_bot.speedhackActive = false;
        g_bot.autoBotHolding = false;
        g_bot.autoBotHoldTicks = 0;
        applySpeedhackState();
        refreshUI();
        Notification::create("U2 BOT: Остановлено", NotificationIcon::Info)->show();
    }

    void onClear(CCObject*) {
        g_bot.actions.clear();
        g_bot.currentFrame = 0;
        g_bot.playbackIndex = 0;
        g_bot.triggeredSafeBlock = false;
        g_bot.mode = BotState::OFF;
        g_bot.speedhackActive = false;
        g_bot.autoBotHolding = false;
        g_bot.autoBotHoldTicks = 0;
        applySpeedhackState();
        refreshUI();
        Notification::create("U2 BOT: Очищено", NotificationIcon::Info)->show();
    }

    void onSave(CCObject*) { saveMacro(); }
    void onLoad(CCObject*) { loadMacro(); refreshUI(); }

    void onSpeedDown(CCObject*) {
        g_bot.speedhackValue = std::max(0.10f, g_bot.speedhackValue - 0.10f);
        g_bot.speedhackValue = std::round(g_bot.speedhackValue * 100.f) / 100.f;
        refreshUI();
        applySpeedhackState();
    }

    void onSpeedUp(CCObject*) {
        g_bot.speedhackValue = std::min(5.00f, g_bot.speedhackValue + 0.10f);
        g_bot.speedhackValue = std::round(g_bot.speedhackValue * 100.f) / 100.f;
        refreshUI();
        applySpeedhackState();
    }

    void onFpsDown(CCObject*) {
        g_bot.targetFps = std::max(30, g_bot.targetFps - 30);
        refreshUI();
        applyFpsSetting();
    }

    void onFpsUp(CCObject*) {
        g_bot.targetFps = std::min(360, g_bot.targetFps + 30);
        refreshUI();
        applyFpsSetting();
    }

    void onToggleSafeRec(CCObject*) {
        g_bot.safeRec = !g_bot.safeRec;
        refreshUI();

        if (!g_bot.safeRec) {
            Notification::create(
                "WARNING!\nВы выключели безопасную запись макроса! После того как макрос пройдёт уровень, он засчитается это может быть не честно!",
                NotificationIcon::Warning,
                4.0f
            )->show();
        }
    }

    void onToggleAutoRelease(CCObject*) {
        g_bot.autoRelease = !g_bot.autoRelease;
        refreshUI();
    }

    void onToggleAutoBot(CCObject*) {
        g_bot.autoBotTest = !g_bot.autoBotTest;
        g_bot.autoBotCooldown = 0;
        g_bot.autoBotHoldTicks = 0;
        if (!g_bot.autoBotTest && g_bot.autoBotHolding) {
            g_bot.autoBotHolding = false;
            if (auto gameLayer = GJBaseGameLayer::get()) {
                gameLayer->handleButton(false, 1, true);
            }
        }
        refreshUI();
        Notification::create(
            g_bot.autoBotTest ? "Auto-Bot (test): ВКЛ" : "Auto-Bot (test): ВЫКЛ",
            NotificationIcon::Info
        )->show();
    }

public:
    static U2BotPopup* create() {
        auto ret = new U2BotPopup();
        if (ret && ret->init(420.f, 232.f) && ret->setup()) {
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

// --- ХУКИ НА ИГРУ + РАБОЧАЯ КНОПКА ЧАСОВ ПРИ ЗАПИСИ + УЛУЧШЕННЫЙ AUTO-BOT ---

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
        btn->setPosition({22.f, 22.f});

        auto menu = CCMenu::createWithArray(CCArray::createWithObject(btn));
        menu->setContentSize({44.f, 44.f});
        menu->ignoreAnchorPointForPosition(false);
        menu->setAnchorPoint({0.5f, 0.5f});
        menu->setPosition({winSize.width - 38.f, winSize.height - 38.f});
        menu->setZOrder(999);
        menu->setTouchEnabled(true);
        menu->setVisible(false);

        this->addChild(menu);
        fields->m_clockMenu = menu;
    }

    void syncClockButton() {
        ensureClockButton();
        auto fields = m_fields.self();
        if (!fields->m_clockMenu) return;

        bool isRecording = (g_bot.mode == BotState::RECORD);
        fields->m_clockMenu->setVisible(isRecording);
        fields->m_clockMenu->setTouchEnabled(isRecording);

        if (fields->m_clockSpr) {
            if (g_bot.speedhackActive) {
                fields->m_clockSpr->setColor({90, 255, 145});
            } else {
                fields->m_clockSpr->setColor({255, 255, 255});
            }
        }
    }

    void onToggleClockSpeedhack(CCObject*) {
        if (g_bot.mode != BotState::RECORD) return;

        g_bot.speedhackActive = !g_bot.speedhackActive;
        applySpeedhackState();
        syncClockButton();

        if (g_bot.speedhackActive) {
            Notification::create("Speedhack ON (" + formatSpeed(g_bot.speedhackValue) + ")", NotificationIcon::Info)->show();
        } else {
            Notification::create("Speedhack OFF (1.00x)", NotificationIcon::Info)->show();
        }
    }

    static bool isOrbObjectId(int id) {
        return id == 35 || id == 84 || id == 141 || id == 1022 || id == 1332 || id == 1704 || id == 1751;
    }

    static bool isPadType(GameObjectType t) {
        return t == GameObjectType::YellowJumpPad ||
               t == GameObjectType::PinkJumpPad ||
               t == GameObjectType::RedJumpPad;
    }

    static GamemodeKind detectGamemode(PlayerObject* player) {
        if (!player) return GamemodeKind::Cube;
        if (player->m_isShip) return GamemodeKind::Ship;
        if (player->m_isDart) return GamemodeKind::Wave;
        if (player->m_isBird) return GamemodeKind::Ufo;
        if (player->m_isBall) return GamemodeKind::Ball;
        if (player->m_isSwing) return GamemodeKind::Swing;
        return GamemodeKind::Cube;
    }

    void pressInput(int holdTicks, int cooldownTicks) {
        if (!g_bot.autoBotHolding && g_bot.autoBotCooldown == 0) {
            g_bot.autoBotHolding = true;
            g_bot.autoBotHoldTicks = std::max(1, holdTicks);
            g_bot.autoBotCooldown = std::max(1, cooldownTicks);
            GJBaseGameLayer::handleButton(true, 1, true);
        }
    }

    void releaseInput() {
        if (g_bot.autoBotHolding) {
            g_bot.autoBotHolding = false;
            g_bot.autoBotHoldTicks = 0;
            GJBaseGameLayer::handleButton(false, 1, true);
        }
    }

    void runAutoBotStep() {
        if (!g_bot.autoBotTest || g_bot.mode == BotState::PLAY) return;

        if (g_bot.autoBotCooldown > 0) {
            g_bot.autoBotCooldown--;
        }

        auto player = this->m_player1;
        if (!player || !this->m_objects) return;

        GamemodeKind mode = detectGamemode(player);
        if (mode != g_bot.lastGamemode) {
            g_bot.lastGamemode = mode;
            releaseInput();
            g_bot.autoBotCooldown = 2;
        }

        float px = player->getPositionX();
        float py = player->getPositionY();
        bool onGround = player->m_isOnGround;
        float speedScale = std::clamp(player->m_playerSpeed, 0.75f, 1.65f);

        // 1. SHIP / WAVE / SWING: анализ ближайших опасностей сверху и снизу впереди
        if (mode == GamemodeKind::Ship || mode == GamemodeKind::Wave || mode == GamemodeKind::Swing) {
            float closestAboveDist = 9999.f;
            float closestBelowDist = 9999.f;
            float closestAboveDy = 9999.f;
            float closestBelowDy = 9999.f;

            float lookAhead = 82.f * speedScale;

            for (unsigned int i = 0; i < this->m_objects->count(); ++i) {
                auto obj = static_cast<GameObject*>(this->m_objects->objectAtIndex(i));
                if (!obj) continue;

                float ox = obj->getPositionX();
                float dx = ox - px;
                if (dx < -8.f || dx > lookAhead) continue;

                bool isHazard = (obj->m_objectType == GameObjectType::Hazard);
                bool isBlock = (obj->m_objectType == GameObjectType::Solid && dx < 56.f * speedScale);
                if (!isHazard && !isBlock) continue;

                float oy = obj->getPositionY();
                float dy = oy - py;

                if (dy >= -6.f && dy < 54.f) {
                    if (dx < closestAboveDist) {
                        closestAboveDist = dx;
                        closestAboveDy = dy;
                    }
                } else if (dy < -6.f && dy > -54.f) {
                    if (dx < closestBelowDist) {
                        closestBelowDist = dx;
                        closestBelowDy = -dy;
                    }
                }
            }

            if (mode == GamemodeKind::Wave) {
                // Волна: точный выбор подъёма/спуска с учётом того, какая сторона ближе к опасности
                if (closestBelowDist < 65.f * speedScale && closestBelowDy < 34.f &&
                    (closestAboveDist > closestBelowDist + 10.f || closestAboveDy > 28.f)) {
                    releaseInput();
                    g_bot.autoBotHolding = true;
                    g_bot.autoBotHoldTicks = 2;
                    GJBaseGameLayer::handleButton(true, 1, true);
                } else if (closestAboveDist < 65.f * speedScale && closestAboveDy < 34.f) {
                    releaseInput();
                } else {
                    // Без явной опасности рядом: удержание поднимает, отпускание опускает
                    if (py < 92.f) {
                        if (!g_bot.autoBotHolding) {
                            g_bot.autoBotHolding = true;
                            g_bot.autoBotHoldTicks = 2;
                            GJBaseGameLayer::handleButton(true, 1, true);
                        }
                    } else if (py > 160.f) {
                        releaseInput();
                    }
                }

                if (g_bot.autoBotHolding && g_bot.autoBotHoldTicks > 0) {
                    g_bot.autoBotHoldTicks--;
                    if (g_bot.autoBotHoldTicks == 0) {
                        releaseInput();
                    }
                }
                return;
            }

            if (mode == GamemodeKind::Swing) {
                // Свинг: переключаем гравитацию кликом с паузой, чтобы не перекрутить
                if (closestBelowDist < 64.f * speedScale && closestBelowDy < 32.f) {
                    pressInput(2, 9);
                } else if (closestAboveDist < 52.f * speedScale && closestAboveDy < 28.f) {
                    pressInput(2, 9);
                } else if (py < 78.f) {
                    pressInput(2, 11);
                }

                if (g_bot.autoBotHolding && g_bot.autoBotHoldTicks > 0) {
                    g_bot.autoBotHoldTicks--;
                    if (g_bot.autoBotHoldTicks == 0) {
                        releaseInput();
                    }
                }
                return;
            }

            // Ship: плавная работа удержанием для поддержания нужной траектории
            if (closestBelowDist < 72.f * speedScale && closestBelowDy < 38.f) {
                if (!g_bot.autoBotHolding) {
                    g_bot.autoBotHolding = true;
                    g_bot.autoBotHoldTicks = 4;
                    GJBaseGameLayer::handleButton(true, 1, true);
                } else {
                    g_bot.autoBotHoldTicks = std::max(g_bot.autoBotHoldTicks, 3);
                }
            } else if (closestAboveDist < 68.f * speedScale && closestAboveDy < 34.f) {
                releaseInput();
            } else {
                if (py < 88.f) {
                    if (!g_bot.autoBotHolding) {
                        g_bot.autoBotHolding = true;
                        g_bot.autoBotHoldTicks = 2;
                        GJBaseGameLayer::handleButton(true, 1, true);
                    }
                } else if (py > 170.f) {
                    releaseInput();
                }
            }

            if (g_bot.autoBotHolding && g_bot.autoBotHoldTicks > 0) {
                g_bot.autoBotHoldTicks--;
                if (g_bot.autoBotHoldTicks == 0 && closestBelowDist >= 72.f * speedScale) {
                    releaseInput();
                }
            }
            return;
        }

        // 2. CUBE / BALL / UFO / ROBOT: умные нажатия под высоту и режим
        if (g_bot.autoBotHolding) {
            if (g_bot.autoBotHoldTicks > 0) {
                g_bot.autoBotHoldTicks--;
            } else {
                releaseInput();
            }
        }

        float jumpMin = 10.f * speedScale;
        float jumpMax = 48.f * speedScale;

        for (unsigned int i = 0; i < this->m_objects->count(); ++i) {
            auto obj = static_cast<GameObject*>(this->m_objects->objectAtIndex(i));
            if (!obj) continue;

            if (isPadType(obj->m_objectType)) continue;

            float ox = obj->getPositionX();
            float dx = ox - px;
            if (dx < -12.f || dx > 85.f) continue;

            float oy = obj->getPositionY();
            float dy = std::abs(oy - py);

            // Сферы — в воздухе, когда подлетели близко к сфере
            if (isOrbObjectId(obj->m_objectID)) {
                if (!onGround && dx > -6.f && dx < 28.f * speedScale && dy < 34.f) {
                    pressInput(2, 7);
                    break;
                }
                continue;
            }

            // UFO — подпрыгиваем, если впереди на уровне игрока есть опасность/блок или мы проваливаемся низко
            if (mode == GamemodeKind::Ufo) {
                bool hazardAhead = (obj->m_objectType == GameObjectType::Hazard && dx >= 8.f && dx <= 46.f * speedScale && dy < 32.f);
                bool blockAhead = (obj->m_objectType == GameObjectType::Solid && dx >= 8.f && dx <= 44.f * speedScale && oy > py - 6.f && oy < py + 32.f);
                if (hazardAhead || blockAhead) {
                    pressInput(2, 9);
                    break;
                }
                continue;
            }

            // Cube / Ball / Robot — прыжок/переворот только когда стоим на поверхности
            if (!onGround) continue;

            if (obj->m_objectType == GameObjectType::Hazard &&
                dx >= jumpMin && dx <= jumpMax && dy < 28.f) {
                int hold = (mode == GamemodeKind::Robot) ? 5 : 2;
                pressInput(hold, 8);
                break;
            }

            if (obj->m_objectType == GameObjectType::Solid &&
                dx >= jumpMin && dx <= jumpMax &&
                oy > py - 4.f && oy < py + 34.f) {
                // Если ступень повыше — даём чуть дольше удержания (особенно для робота и куба)
                bool highStep = (oy - py) > 16.f;
                int hold = (mode == GamemodeKind::Robot) ? (highStep ? 7 : 4) : (highStep ? 4 : 2);
                pressInput(hold, 8);
                break;
            }
        }
    }

    void handleButton(bool down, int button, bool isPlayer1) {
        if (g_bot.mode == BotState::RECORD) {
            g_bot.actions.push_back({g_bot.currentFrame, down, button, isPlayer1});
        }
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        syncClockButton();
        applySpeedhackState();

        if (g_bot.autoBotTest && g_bot.mode != BotState::PLAY) {
            runAutoBotStep();
        }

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
    void destroyPlayer(PlayerObject* p0, GameObject* p1) {
        PlayLayer::destroyPlayer(p0, p1);
    }

    void levelComplete() {
        if (g_bot.mode == BotState::PLAY && g_bot.safeRec) {
            if (!g_bot.triggeredSafeBlock) {
                g_bot.triggeredSafeBlock = true;
                Notification::create("Safe Rec: уровень не засчитан (макрос)", NotificationIcon::Warning)->show();
            }
            this->resetLevel();
            return;
        }
        PlayLayer::levelComplete();
    }

    void resetLevel() {
        if (g_bot.autoRelease || g_bot.autoBotHolding) {
            GJBaseGameLayer::handleButton(false, 1, true);
            GJBaseGameLayer::handleButton(false, 1, false);
        }
        g_bot.autoBotHolding = false;
        g_bot.autoBotHoldTicks = 0;
        g_bot.autoBotCooldown = 0;
        g_bot.lastGamemode = GamemodeKind::Cube;

        PlayLayer::resetLevel();
        g_bot.currentFrame = 0;
        g_bot.playbackIndex = 0;
        g_bot.triggeredSafeBlock = false;
        applySpeedhackState();
    }

    void onQuit() {
        g_bot.speedhackActive = false;
        g_bot.autoBotHolding = false;
        g_bot.autoBotHoldTicks = 0;
        if (auto scheduler = CCDirector::sharedDirector()->getScheduler()) {
            scheduler->setTimeScale(1.0f);
        }
        PlayLayer::onQuit();
    }
};
