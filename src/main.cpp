#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/ui/Popup.hpp>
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
} g_bot;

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

// --- МЕНЮ U2 BOT (POPUP) ---

class U2BotPopup : public geode::Popup {
protected:
    CCLabelBMFont* m_statusLabel = nullptr;

    bool setup() {
        this->setTitle("U2 BOT");

        auto winSize = m_mainLayer->getContentSize();

        m_statusLabel = CCLabelBMFont::create("", "goldFont.fnt");
        m_statusLabel->setScale(0.55f);
        m_statusLabel->setPosition({winSize.width / 2, winSize.height - 45.f});
        m_mainLayer->addChild(m_statusLabel);
        updateStatus();

        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        m_mainLayer->addChild(menu);

        auto addBtn = [&](const char* text, CCPoint pos, SEL_MenuHandler callback) {
            auto spr = ButtonSprite::create(text, "goldFont.fnt", "GJ_button_01.png", 0.8f);
            spr->setScale(0.75f);
            auto btn = CCMenuItemSpriteExtra::create(spr, this, callback);
            btn->setPosition(pos);
            menu->addChild(btn);
        };

        float centerX = winSize.width / 2;
        addBtn("Record", {centerX - 65.f, 110.f}, menu_selector(U2BotPopup::onRecord));
        addBtn("Play",   {centerX + 65.f, 110.f}, menu_selector(U2BotPopup::onPlay));
        addBtn("Stop",   {centerX,        70.f},  menu_selector(U2BotPopup::onStop));
        addBtn("Save",   {centerX - 65.f, 30.f},  menu_selector(U2BotPopup::onSave));
        addBtn("Load",   {centerX + 65.f, 30.f},  menu_selector(U2BotPopup::onLoad));

        return true;
    }

    void updateStatus() {
        std::string status = "Mode: ";
        if (g_bot.mode == BotState::OFF) status += "OFF";
        else if (g_bot.mode == BotState::RECORD) status += "REC";
        else if (g_bot.mode == BotState::PLAY) status += "PLAY";

        status += " | Acts: " + std::to_string(g_bot.actions.size());
        m_statusLabel->setString(status.c_str());
    }

    void onRecord(CCObject*) {
        g_bot.actions.clear();
        g_bot.currentFrame = 0;
        g_bot.mode = BotState::RECORD;
        updateStatus();
        Notification::create("U2 BOT: Запись включена", NotificationIcon::Info)->show();
    }

    void onPlay(CCObject*) {
        g_bot.playbackIndex = 0;
        g_bot.currentFrame = 0;
        g_bot.mode = BotState::PLAY;
        updateStatus();
        Notification::create("U2 BOT: Воспроизведение включено", NotificationIcon::Info)->show();
    }

    void onStop(CCObject*) {
        g_bot.mode = BotState::OFF;
        updateStatus();
        Notification::create("U2 BOT: Остановлено", NotificationIcon::Info)->show();
    }

    void onSave(CCObject*) { saveMacro(); }
    void onLoad(CCObject*) { loadMacro(); updateStatus(); }

public:
    static U2BotPopup* create() {
        auto ret = new U2BotPopup();
        if (ret && ret->init(280.f, 180.f) && ret->setup()) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }
};

// --- ПЛАВАЮЩАЯ КНОПКА (DRAGGABLE) ---

class FloatingButton : public CCLayer {
protected:
    CCSprite* m_sprite = nullptr;
    bool m_isDragging = false;
    CCPoint m_touchStartPos;
    CCPoint m_btnStartPos;

    bool init() override {
        if (!CCLayer::init()) return false;

        m_sprite = CCSprite::createWithSpriteFrameName("GJ_optionsBtn_001.png");
        m_sprite->setScale(0.75f);
        m_sprite->setOpacity(180);

        auto winSize = CCDirector::sharedDirector()->getWinSize();
        m_sprite->setPosition({45.f, winSize.height / 2});
        this->addChild(m_sprite);

        this->setTouchEnabled(true);
        this->setTouchMode(kCCTouchesOneByOne);
        this->setTouchPriority(-500);

        return true;
    }

    void registerWithTouchDispatcher() override {
        CCDirector::sharedDirector()->getTouchDispatcher()->addTargetedDelegate(this, -500, true);
    }

    bool ccTouchBegan(CCTouch* touch, CCEvent* event) override {
        CCPoint touchPos = touch->getLocation();
        if (m_sprite->boundingBox().containsPoint(touchPos)) {
            m_touchStartPos = touchPos;
            m_btnStartPos = m_sprite->getPosition();
            m_isDragging = false;
            m_sprite->setOpacity(255);
            return true;
        }
        return false;
    }

    void ccTouchMoved(CCTouch* touch, CCEvent* event) override {
        CCPoint touchPos = touch->getLocation();
        if (ccpDistance(touchPos, m_touchStartPos) > 6.f) {
            m_isDragging = true;
            CCPoint delta = touchPos - m_touchStartPos;
            m_sprite->setPosition(m_btnStartPos + delta);
        }
    }

    void ccTouchEnded(CCTouch* touch, CCEvent* event) override {
        m_sprite->setOpacity(180);
        if (!m_isDragging) {
            U2BotPopup::create()->show();
        }
    }

public:
    static FloatingButton* create() {
        auto ret = new FloatingButton();
        if (ret && ret->init()) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }
};

// --- ХУКИ НА ИГРУ ---

class $modify(MyGameLayer, GJBaseGameLayer) {
    void handleButton(bool down, int button, bool isPlayer1) {
        if (g_bot.mode == BotState::RECORD) {
            g_bot.actions.push_back({g_bot.currentFrame, down, button, isPlayer1});
        }
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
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
    bool init(GJGameLevel* level, bool useReplay, bool dontCreateObjects) {
        if (!PlayLayer::init(level, useReplay, dontCreateObjects)) return false;

        auto floatBtn = FloatingButton::create();
        floatBtn->setZOrder(999);
        this->addChild(floatBtn);

        return true;
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        g_bot.currentFrame = 0;
        g_bot.playbackIndex = 0;

        if (g_bot.mode == BotState::RECORD) {
            g_bot.actions.clear();
        }
    }
};
