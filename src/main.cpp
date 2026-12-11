// auto deco 2.1  —  harmless horror prank for Geometry Dash (Geode 6.1 / GD 2.2091)
//
// SAFETY CONTRACT (everything here is temporary and in-memory only):
//  * No file is written, no save data / settings / GameManager value is touched.
//  * No Mod::setSavedValue, no mod settings  -> the mod stores nothing.
//  * Menu nodes that get "corrupted" are restored to their exact saved state.
//  * Menu music is only paused at runtime and resumed at the end.
//  * The overlay removes itself after the show, and a hard failsafe removes it
//    after 40 s no matter what. Secret skip: tap the top-left corner 5 times.
//  * Runs once per game launch (in-memory flag). Delete the mod -> nothing runs.

#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>

#include <algorithm>
#include <functional>
#include <random>
#include <string>
#include <vector>

using namespace geode::prelude;

namespace {

// ---------------------------------------------------------------- helpers
std::mt19937& rng() {
    static std::mt19937 gen{std::random_device{}()};
    return gen;
}
float rnd(float a, float b) {
    return std::uniform_real_distribution<float>(a, b)(rng());
}
int rndi(int a, int b) {
    return std::uniform_int_distribution<int>(a, b)(rng());
}
bool chance(float p) { return rnd(0.f, 1.f) < p; }

void sfx(char const* path, float volume = 1.f) {
    if (auto engine = FMODAudioEngine::sharedEngine()) {
        engine->playEffect(path, 1.f, 0.f, volume);
    }
}

char const* scareImage(int i) {
    switch (i % 3) {
        case 0: return "deco-pack-1.png"_spr;   // dark, red glitches
        case 1: return "deco-pack-2.png"_spr;   // pale / inverted
        default: return "deco-pack-3.png"_spr;  // darkest
    }
}

bool s_introPlayed = false; // per game process only, never saved

// ---------------------------------------------------------------- overlay
class CorruptionOverlay : public CCLayer {
public:
    static CorruptionOverlay* s_active;

    static CorruptionOverlay* create(MenuLayer* menu) {
        auto ret = new CorruptionOverlay();
        if (ret->init(menu)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    bool init(MenuLayer* menu) {
        if (!CCLayer::init()) return false;
        m_menu = menu;
        m_win = CCDirector::sharedDirector()->getWinSize();
        this->setContentSize(m_win);
        this->setTouchEnabled(true);
        this->setTouchMode(kCCTouchesOneByOne);

        // everything that shakes lives in m_content
        m_content = CCNode::create();
        this->addChild(m_content);

        // background is oversized so shaking never shows the edges
        m_bg = CCLayerColor::create({0, 0, 0, 255}, m_win.width * 1.4f, m_win.height * 1.4f);
        m_bg->setPosition({-m_win.width * 0.2f, -m_win.height * 0.2f});
        m_content->addChild(m_bg, 0);

        m_spam = CCNode::create();
        m_content->addChild(m_spam, 6);

        m_fx = CCNode::create();
        m_content->addChild(m_fx, 9);

        // static noise pool
        for (int i = 0; i < 70; i++) {
            auto n = CCLayerColor::create({255, 255, 255, 255}, 4, 2);
            n->setVisible(false);
            m_content->addChild(n, 5);
            m_noise.push_back(n);
        }

        // CRT scanlines (always on while the overlay exists)
        auto lines = CCNode::create();
        for (float y = 0; y < m_win.height; y += 3.f) {
            auto l = CCLayerColor::create({0, 0, 0, 70}, m_win.width * 1.4f, 1.f);
            l->setPosition({-m_win.width * 0.2f, y});
            lines->addChild(l);
        }
        this->addChild(lines, 15);

        m_flash = CCLayerColor::create({255, 255, 255, 0}, m_win.width * 1.4f, m_win.height * 1.4f);
        m_flash->setPosition({-m_win.width * 0.2f, -m_win.height * 0.2f});
        this->addChild(m_flash, 20);

        buildTimeline();
        this->scheduleUpdate();
        s_active = this;
        return true;
    }

    // ---- input: swallow EVERYTHING above every menu in the game
    void registerWithTouchDispatcher() override {
        CCDirector::sharedDirector()->getTouchDispatcher()->addTargetedDelegate(
            this, -9999, true
        );
    }

    bool ccTouchBegan(CCTouch* touch, CCEvent*) override {
        if (m_finished) return true;
        auto p = this->convertToNodeSpace(touch->getLocation());

        // secret skip: 5 taps in the top-left corner within 3 seconds
        if (p.x < 70.f && p.y > m_win.height - 70.f) {
            if (m_time - m_firstCornerTap > 3.f) {
                m_firstCornerTap = m_time;
                m_cornerTaps = 0;
            }
            if (++m_cornerTaps >= 5) {
                finish();
                return true;
            }
        }

        if (m_crashBox && !m_finaleStarted && m_okRect.containsPoint(p)) {
            if (m_okButton) m_okButton->setColor({150, 150, 150});
            sfx("ui-pop.ogg"_spr, 0.8f);
            triggerFinale(0.15f);
            return true;
        }

        // any other tap: the game "glitches" back at you
        if (!m_crashBox) {
            m_glitch = std::max(m_glitch, 0.6f);
            m_shake = std::max(m_shake, 4.f);
            sfx("ui-pop.ogg"_spr, 0.5f);
        }
        return true;
    }
    void ccTouchMoved(CCTouch*, CCEvent*) override {}
    void ccTouchEnded(CCTouch*, CCEvent*) override {}
    void ccTouchCancelled(CCTouch*, CCEvent*) override {}

    void onExit() override {
        // If anything ever pulls us out early, still undo everything.
        cleanupState();
        CCLayer::onExit();
    }

    void update(float dt) override {
        if (m_finished) return;
        m_time += dt;

        if (m_time > 40.f) { // hard failsafe
            finish();
            return;
        }

        // timeline
        for (size_t i = 0; i < m_events.size(); i++) {
            if (!m_events[i].done && m_time >= m_events[i].t) {
                m_events[i].done = true;
                m_events[i].fn();
                if (m_finished) return;
            }
        }
        if (!m_pending.empty()) {
            for (auto& e : m_pending) m_events.push_back(std::move(e));
            m_pending.clear();
        }
        m_events.erase(
            std::remove_if(m_events.begin(), m_events.end(), [](Event const& e) { return e.done; }),
            m_events.end()
        );

        // short-lived nodes
        for (auto& t : m_temps) {
            t.ttl -= dt;
            if (t.ttl <= 0.f && t.node) {
                t.node->removeFromParent();
                t.node->release();
                t.node = nullptr;
            }
        }
        m_temps.erase(
            std::remove_if(m_temps.begin(), m_temps.end(), [](Temp const& t) { return !t.node; }),
            m_temps.end()
        );

        // screen shake
        if (m_shake > 0.05f) {
            m_content->setPosition({rnd(-m_shake, m_shake), rnd(-m_shake, m_shake)});
            m_shake = std::max(0.f, m_shake - dt * (m_shake * 3.f + 2.f));
        }
        else {
            m_content->setPosition({0, 0});
        }

        // glitch bars
        int bars = m_glitch > 0.8f ? 3 : 1;
        for (int i = 0; i < bars; i++) {
            if (chance(m_glitch)) spawnBar();
        }
        m_glitch = std::max(m_glitchFloor, m_glitch - dt * 1.5f);

        // static noise
        for (auto n : m_noise) {
            if (chance(m_noiseLevel)) {
                n->setVisible(true);
                auto g = static_cast<GLubyte>(rndi(40, 255));
                n->setColor({g, g, g});
                n->setOpacity(static_cast<GLubyte>(rndi(60, 220)));
                n->setContentSize({rnd(2.f, 40.f), rnd(1.f, 3.f)});
                n->setPosition({rnd(0, m_win.width), rnd(0, m_win.height)});
            }
            else {
                n->setVisible(false);
            }
        }

        // the scare image tears itself apart while visible
        if (m_scare) {
            m_scareTTL -= dt;
            if (m_scareTTL <= 0.f) {
                m_scare->removeFromParent();
                m_scare->release();
                m_scare = nullptr;
            }
            else {
                for (auto child : CCArrayExt<CCNode*>(m_scare->getChildren())) {
                    auto base = static_cast<float>(child->getTag());
                    child->setPositionX(m_win.width / 2.f + base + rnd(-10.f, 10.f));
                }
                if (chance(0.45f)) spawnSlice();
            }
        }

        updateTyping(dt);
        updateFool(dt);
        if (m_corruptMenu) corruptMenuFrame();
    }

private:
    struct Event { float t; std::function<void()> fn; bool done = false; };
    struct Temp { CCNode* node; float ttl; };
    struct Saved {
        CCNode* node; CCPoint pos; float rot; float sx; float sy; bool vis;
    };

    MenuLayer* m_menu = nullptr;
    CCSize m_win;
    CCNode* m_content = nullptr;
    CCLayerColor* m_bg = nullptr;
    CCLayerColor* m_flash = nullptr;
    CCNode* m_fx = nullptr;
    CCNode* m_spam = nullptr;
    std::vector<CCLayerColor*> m_noise;
    std::vector<Event> m_events;
    std::vector<Event> m_pending;
    std::vector<Temp> m_temps;
    std::vector<Saved> m_saved;

    float m_time = 0.f;
    float m_shake = 0.f;
    float m_glitch = 0.f;
    float m_glitchFloor = 0.f;
    float m_noiseLevel = 0.f;
    bool m_corruptMenu = false;
    bool m_finished = false;
    bool m_cleaned = false;
    bool m_musicPaused = false;
    bool m_crashBox = false;
    bool m_finaleStarted = false;
    int m_cornerTaps = 0;
    float m_firstCornerTap = -10.f;

    CCNode* m_scare = nullptr;
    float m_scareTTL = 0.f;

    // fake terminal
    CCLabelBMFont* m_log = nullptr;
    std::string m_logFull;
    size_t m_logShown = 0;
    float m_typeTimer = 0.f;
    CCLabelBMFont* m_cursor = nullptr;

    // "you fool"
    CCNode* m_foolNode = nullptr;
    std::vector<CCLabelBMFont*> m_foolLabels;
    std::string m_foolText;
    size_t m_foolShown = 0;
    float m_foolTimer = 0.f;

    // fake crash
    CCSprite* m_frozen = nullptr;
    CCLayerColor* m_film = nullptr;
    CCNode* m_dialog = nullptr;
    CCLayerColor* m_okButton = nullptr;
    CCRect m_okRect;

    // ------------------------------------------------------------- timeline
    void at(float t, std::function<void()> fn) {
        m_events.push_back({t, std::move(fn)});
    }
    void after(float delay, std::function<void()> fn) {
        m_pending.push_back({m_time + delay, std::move(fn)});
    }

    void buildTimeline() {
        // 0.0  pitch black, silence
        at(0.0f, [this] { pauseMusic(); });
        at(0.6f, [this] { pauseMusic(); sfx("ui-hum.ogg"_spr, 0.9f); });
        at(1.2f, [this] { pauseMusic(); startLog(); });

        // 4.6  terminal dies -> "you fool"
        at(4.6f, [this] { hardCut(); sfx("ui-tick.ogg"_spr); m_noiseLevel = 0.5f; });
        at(4.9f, [this] { m_noiseLevel = 0.f; startFool("you fool"); });
        at(6.6f, [this] { m_glitchFloor = 0.08f; });

        // 7.2  the song + jumpscares
        at(7.2f, [this] { sfx("deco-theme.mp3"_spr, 1.f); });
        at(7.5f, [this] { jumpscare(0, 0.40f, 1.0f); });
        at(8.6f, [this] { spamFool(6); });
        at(9.0f, [this] { jumpscare(1, 0.18f, 0.7f); });
        at(9.9f, [this] { jumpscare(2, 0.55f, 1.2f); spamFool(10); });
        at(11.3f, [this] { jumpscare(0, 0.14f, 0.6f); });
        at(12.0f, [this] { jumpscare(1, 0.30f, 1.0f); spamFool(14); });

        // 13.0  "everything is corrupted": the real menu shows through, broken
        at(13.0f, [this] { revealCorruptedMenu(); });
        at(13.6f, [this] { sfx("deco-theme.mp3"_spr, 0.7f); sfx("ui-hum.ogg"_spr, 0.8f); });
        at(14.6f, [this] { jumpscare(2, 0.16f, 0.8f); });
        at(15.8f, [this] { jumpscare(0, 0.12f, 0.6f); });

        // 17.0  it "crashes"
        at(17.0f, [this] { fakeCrash(); });
        // nobody pressed OK -> finale anyway
        at(23.5f, [this] { triggerFinale(0.f); });
    }

    // ------------------------------------------------------------- music
    void pauseMusic() {
        if (auto engine = FMODAudioEngine::sharedEngine()) {
            engine->pauseAllMusic(true);
            m_musicPaused = true;
        }
    }

    // ------------------------------------------------------------- effects
    void addTemp(CCNode* node, CCNode* parent, int z, float ttl) {
        node->retain();
        parent->addChild(node, z);
        m_temps.push_back({node, ttl});
    }

    void spawnBar() {
        static const ccColor4B colors[] = {
            {255, 0, 40, 255}, {0, 255, 230, 255}, {255, 255, 255, 255},
            {0, 0, 0, 255}, {90, 90, 90, 255}, {120, 0, 0, 255}
        };
        auto c = colors[rndi(0, 5)];
        c.a = static_cast<GLubyte>(rndi(110, 255));
        auto w = rnd(30.f, m_win.width);
        auto bar = CCLayerColor::create(c, w, rnd(2.f, 18.f));
        bar->setPosition({rnd(-40.f, m_win.width - w * 0.5f), rnd(0, m_win.height)});
        addTemp(bar, m_fx, 0, rnd(0.04f, 0.14f));
    }

    void flash(GLubyte strength, float fade) {
        m_flash->stopAllActions();
        m_flash->setOpacity(strength);
        m_flash->runAction(CCFadeTo::create(fade, 0));
    }

    float coverScale(CCSprite* s) {
        auto cs = s->getContentSize();
        if (cs.width <= 0 || cs.height <= 0) return 1.f;
        return std::max(m_win.width / cs.width, m_win.height / cs.height);
    }

    // jumpscare = RGB-split image + tearing slices + flash + shake + sound
    void jumpscare(int image, float duration, float intensity) {
        auto file = scareImage(image);
        if (m_scare) {
            m_scare->removeFromParent();
            m_scare->release();
            m_scare = nullptr;
        }
        auto holder = CCNode::create();
        static const ccColor3B rgb[] = {{255, 0, 0}, {0, 255, 0}, {0, 0, 255}};
        bool ok = false;
        for (int i = 0; i < 3; i++) {
            auto s = CCSprite::create(file);
            if (!s) continue;
            ok = true;
            s->setScale(coverScale(s));
            s->setColor(rgb[i]);
            s->setBlendFunc({GL_ONE, GL_ONE}); // additive: R+G+B = original image
            auto offset = (i - 1) * rnd(5.f, 14.f) * intensity;
            s->setTag(static_cast<int>(offset));
            s->setPosition({m_win.width / 2.f + offset, m_win.height / 2.f});
            holder->addChild(s);
        }
        if (!ok) {
            log::warn("auto deco: could not load {}", file);
            return;
        }
        holder->setScale(1.25f);
        holder->runAction(CCEaseExponentialOut::create(CCScaleTo::create(0.18f, 1.f)));
        holder->retain();
        m_content->addChild(holder, 8);
        m_scare = holder;
        m_scareTTL = duration;
        m_scareImage = image;

        flash(static_cast<GLubyte>(std::min(255.f, 180.f * intensity)), 0.18f);
        m_shake = 16.f * intensity;
        m_glitch = 1.f;
        sfx("explode_11.ogg", std::min(1.f, 0.7f * intensity));
        sfx("ui-tick.ogg"_spr, 0.8f);
    }
    int m_scareImage = 0;

    // a horizontal strip of the current scare, shifted sideways
    void spawnSlice() {
        auto s = CCSprite::create(scareImage(m_scareImage));
        if (!s) return;
        auto scale = coverScale(s);
        auto full = s->getTextureRect();
        auto h = rnd(6.f, full.size.height * 0.08f);
        auto y = rnd(0.f, full.size.height - h);
        s->setTextureRect(CCRect(full.origin.x, full.origin.y + y, full.size.width, h));
        s->setScale(scale);
        auto screenY = m_win.height / 2.f + (full.size.height / 2.f - (y + h / 2.f)) * scale;
        s->setPosition({m_win.width / 2.f + rnd(-60.f, 60.f), screenY});
        if (chance(0.3f)) s->setColor({255, 60, 60});
        addTemp(s, m_content, 8, rnd(0.04f, 0.1f));
    }

    void hardCut() {
        if (m_log) { m_log->removeFromParent(); m_log = nullptr; }
        if (m_cursor) { m_cursor->removeFromParent(); m_cursor = nullptr; }
        m_shake = 6.f;
        m_glitch = 1.f;
    }

    // ------------------------------------------------------------- terminal
    void startLog() {
        m_logFull =
            "> auto deco 2.1 :: loading presets...\n"
            "> injecting deco_pack_01 ........ OK\n"
            "> injecting deco_pack_02 ........ OK\n"
            "> reading CCGameManager.dat ...... OK\n"
            "> reading CCLocalLevels.dat ...... ERR 0x0F00L\n"
            "> memory block 0x7FF3A0 corrupted\n"
            "> memory block 0x7FF3A8 corrupted\n"
            "> memory block 0x7FF3B0 c o r r u p t e d\n"
            "> he is already inside.\n"
            "> do not turn off your device.";
        m_log = CCLabelBMFont::create("", "chatFont.fnt");
        m_log->setAnchorPoint({0.f, 1.f});
        m_log->setAlignment(kCCTextAlignmentLeft);
        m_log->setScale(0.55f);
        m_log->setColor({90, 255, 120});
        m_log->setPosition({12.f, m_win.height - 12.f});
        m_content->addChild(m_log, 10);

        m_cursor = CCLabelBMFont::create("_", "chatFont.fnt");
        m_cursor->setColor({90, 255, 120});
        m_cursor->setScale(0.6f);
        m_cursor->setAnchorPoint({0.f, 0.f});
        m_cursor->setPosition({12.f, 12.f});
        m_cursor->runAction(CCRepeatForever::create(CCBlink::create(1.f, 2)));
        m_content->addChild(m_cursor, 10);
    }

    void updateTyping(float dt) {
        if (!m_log || m_logShown >= m_logFull.size()) return;
        m_typeTimer += dt;
        // speeds up as it goes, like something is taking over
        float speed = m_logShown < 150 ? 0.022f : 0.008f;
        bool changed = false;
        while (m_typeTimer >= speed && m_logShown < m_logFull.size()) {
            m_typeTimer -= speed;
            m_logShown++;
            changed = true;
            if (m_logFull[m_logShown - 1] == '\n' && chance(0.5f)) {
                sfx("ui-pop.ogg"_spr, 0.25f);
            }
        }
        if (!changed) return;
        auto text = m_logFull.substr(0, m_logShown);
        // the later lines go red
        if (text.find("corrupted") != std::string::npos) m_log->setColor({255, 70, 70});
        if (text.find("he is") != std::string::npos) { m_glitchFloor = 0.12f; m_noiseLevel = 0.1f; }
        m_log->setString(text.c_str());
    }

    // ------------------------------------------------------------- "you fool"
    void startFool(std::string const& text) {
        m_foolText = text;
        m_foolShown = 0;
        m_foolTimer = 0.f;
        m_foolNode = CCNode::create();
        m_foolNode->setPosition({m_win.width / 2.f, m_win.height / 2.f});
        m_content->addChild(m_foolNode, 10);

        static const ccColor3B tints[] = {{0, 255, 230}, {255, 0, 60}, {220, 0, 0}};
        static const GLubyte alphas[] = {110, 110, 255};
        for (int i = 0; i < 3; i++) {
            auto l = CCLabelBMFont::create("", "bigFont.fnt");
            l->setColor(tints[i]);
            l->setOpacity(alphas[i]);
            l->setScale(1.5f);
            m_foolNode->addChild(l, i);
            m_foolLabels.push_back(l);
        }
    }

    void updateFool(float dt) {
        if (!m_foolNode) return;
        if (m_foolShown < m_foolText.size()) {
            m_foolTimer += dt;
            if (m_foolTimer >= 0.16f) {
                m_foolTimer = 0.f;
                m_foolShown++;
                auto s = m_foolText.substr(0, m_foolShown);
                for (auto l : m_foolLabels) l->setString(s.c_str());
                if (m_foolText[m_foolShown - 1] != ' ') {
                    sfx("ui-pop.ogg"_spr, 0.6f);
                    m_shake = std::max(m_shake, 3.f);
                }
            }
        }
        // chromatic jitter
        for (size_t i = 0; i < m_foolLabels.size(); i++) {
            float j = i == 2 ? 1.5f : 5.f;
            m_foolLabels[i]->setPosition({rnd(-j, j), rnd(-j, j)});
        }
        m_foolNode->setVisible(!chance(0.04f));
    }

    void spamFool(int count) {
        static char const* words[] = {
            "you fool", "YOU FOOL", "y o u  f o o l", "you fool you fool", "he sees you",
            "too late", "you fool."
        };
        for (int i = 0; i < count; i++) {
            auto l = CCLabelBMFont::create(words[rndi(0, 6)], chance(0.5f) ? "chatFont.fnt" : "bigFont.fnt");
            l->setPosition({rnd(0, m_win.width), rnd(0, m_win.height)});
            l->setScale(rnd(0.3f, 0.9f));
            l->setRotation(rnd(-25.f, 25.f));
            l->setColor({static_cast<GLubyte>(rndi(120, 255)), 0, 0});
            l->setOpacity(static_cast<GLubyte>(rndi(70, 200)));
            m_spam->addChild(l);
        }
    }

    // ------------------------------------------------------------- corrupted menu
    void revealCorruptedMenu() {
        if (!m_menu) return;
        m_saved.clear();
        for (auto child : CCArrayExt<CCNode*>(m_menu->getChildren())) {
            if (child == this) continue;
            m_saved.push_back({
                child, child->getPosition(), child->getRotation(),
                child->getScaleX(), child->getScaleY(), child->isVisible()
            });
        }
        m_bg->setOpacity(60);
        m_spam->setVisible(false);
        if (m_foolNode) m_foolNode->setScale(0.6f);
        m_corruptMenu = true;
        m_glitchFloor = 0.35f;
        m_noiseLevel = 0.15f;
        sfx("ui-tick.ogg"_spr);
    }

    void corruptMenuFrame() {
        for (auto& s : m_saved) {
            if (chance(0.12f)) {
                s.node->setPosition(s.pos + CCPoint{rnd(-40.f, 40.f), rnd(-25.f, 25.f)});
                s.node->setRotation(s.rot + rnd(-12.f, 12.f));
                s.node->setScaleX(s.sx * rnd(0.85f, 1.3f));
                s.node->setVisible(s.vis && !chance(0.12f));
            }
            else if (chance(0.06f)) {
                s.node->setPosition(s.pos);
                s.node->setRotation(s.rot);
                s.node->setScaleX(s.sx);
            }
        }
        if (chance(0.03f)) m_bg->setOpacity(static_cast<GLubyte>(rndi(0, 200)));
    }

    void restoreMenu() {
        for (auto& s : m_saved) {
            s.node->setPosition(s.pos);
            s.node->setRotation(s.rot);
            s.node->setScaleX(s.sx);
            s.node->setScaleY(s.sy);
            s.node->setVisible(s.vis);
        }
        m_saved.clear();
        m_corruptMenu = false;
    }

    // ------------------------------------------------------------- fake crash
    void fakeCrash() {
        // freeze the broken frame exactly as it looks right now
        m_shake = 0.f;
        m_content->setPosition({0, 0});
        auto rt = CCRenderTexture::create(static_cast<int>(m_win.width), static_cast<int>(m_win.height));
        if (rt && m_menu) {
            this->setVisible(false);
            rt->begin();
            m_menu->visit();
            rt->end();
            this->setVisible(true);
            m_frozen = CCSprite::createWithTexture(rt->getSprite()->getTexture());
            m_frozen->setFlipY(true);
            m_frozen->setPosition({m_win.width / 2.f, m_win.height / 2.f});
            m_frozen->setColor({170, 170, 170});
            m_content->addChild(m_frozen, 1);
        }
        restoreMenu();
        m_bg->setOpacity(255);
        m_glitch = 0.f;
        m_glitchFloor = 0.f;
        m_noiseLevel = 0.f;
        m_spam->setVisible(false);
        if (m_foolNode) {
            m_foolNode->removeFromParent();
            m_foolNode = nullptr;
        }
        m_foolLabels.clear();
        if (auto engine = FMODAudioEngine::sharedEngine()) engine->stopAllEffects();

        // "not responding" milky film
        auto film = CCLayerColor::create({255, 255, 255, 0}, m_win.width, m_win.height);
        m_film = film;
        film->runAction(CCSequence::create(CCDelayTime::create(0.8f), CCFadeTo::create(2.f, 110), nullptr));
        m_content->addChild(film, 11);

        after(1.6f, [this] { showDialog(); });
    }

    void showDialog() {
        sfx("ui-alert.ogg"_spr, 1.f);
        float w = 300.f, h = 150.f;
        m_dialog = CCNode::create();
        m_dialog->setPosition({m_win.width / 2.f - w / 2.f, m_win.height / 2.f - h / 2.f});
        m_content->addChild(m_dialog, 12);

        auto border = CCLayerColor::create({20, 20, 20, 255}, w + 4, h + 4);
        border->setPosition({-2, -2});
        m_dialog->addChild(border);
        m_dialog->addChild(CCLayerColor::create({215, 215, 215, 255}, w, h));
        auto bar = CCLayerColor::create({150, 20, 20, 255}, w, 22);
        bar->setPosition({0, h - 22});
        m_dialog->addChild(bar);

        auto title = CCLabelBMFont::create("auto deco 2.1 - fatal error", "chatFont.fnt");
        title->setScale(0.55f);
        title->setAnchorPoint({0, 0.5f});
        title->setPosition({8, h - 11});
        m_dialog->addChild(title);

        auto body = CCLabelBMFont::create(
            "Unhandled exception 0xDEADC0DE\n"
            "at GameManager::dataLoaded()\n\n"
            "Save data could not be verified.\n"
            "Geometry Dash will now close.",
            "chatFont.fnt"
        );
        body->setScale(0.5f);
        body->setColor({25, 25, 25});
        body->setAnchorPoint({0, 1});
        body->setPosition({12, h - 32});
        m_dialog->addChild(body);

        float bw = 70.f, bh = 22.f;
        auto bx = w - bw - 12.f, by = 12.f;
        auto bBorder = CCLayerColor::create({40, 40, 40, 255}, bw + 2, bh + 2);
        bBorder->setPosition({bx - 1, by - 1});
        m_dialog->addChild(bBorder);
        m_okButton = CCLayerColor::create({240, 240, 240, 255}, bw, bh);
        m_okButton->setPosition({bx, by});
        m_dialog->addChild(m_okButton);
        auto ok = CCLabelBMFont::create("OK", "chatFont.fnt");
        ok->setScale(0.6f);
        ok->setColor({20, 20, 20});
        ok->setPosition({bx + bw / 2.f, by + bh / 2.f});
        m_dialog->addChild(ok);

        // generous hit area, in overlay space
        auto origin = m_dialog->getPosition();
        m_okRect = CCRect(origin.x + bx - 10, origin.y + by - 10, bw + 20, bh + 20);
        m_crashBox = true;
    }

    // ------------------------------------------------------------- finale
    void triggerFinale(float delay) {
        if (m_finaleStarted) return;
        m_finaleStarted = true;
        after(delay, [this] {
            m_crashBox = false;
            if (m_dialog) { m_dialog->removeFromParent(); m_dialog = nullptr; }
            if (m_frozen) { m_frozen->removeFromParent(); m_frozen = nullptr; }
            if (m_film) { m_film->removeFromParent(); m_film = nullptr; }
            sfx("deco-theme.mp3"_spr, 1.f);
            jumpscare(2, 1.3f, 1.6f);
            m_glitchFloor = 0.5f;
            m_noiseLevel = 0.35f;
        });
        after(delay + 1.35f, [this] {
            // dead silence and darkness
            if (auto engine = FMODAudioEngine::sharedEngine()) engine->stopAllEffects();
            m_glitchFloor = 0.f; m_glitch = 0.f; m_noiseLevel = 0.f; m_shake = 0.f;
            for (auto child : CCArrayExt<CCNode*>(m_content->getChildren())) {
                if (child != m_bg && child != m_fx) child->setVisible(false);
            }
        });
        after(delay + 2.6f, [this] {
            auto l = CCLabelBMFont::create("you fool.", "chatFont.fnt");
            l->setColor({140, 0, 0});
            l->setScale(0.6f);
            l->setPosition({m_win.width / 2.f, m_win.height / 2.f});
            l->setOpacity(0);
            l->runAction(CCSequence::create(
                CCFadeIn::create(0.4f), CCDelayTime::create(0.9f), CCFadeOut::create(0.4f), nullptr
            ));
            m_content->addChild(l, 10);
            l->setVisible(true);
        });
        after(delay + 4.6f, [this] {
            auto l = CCLabelBMFont::create(
                "relax :)  it was a prank.\nnothing on your device was changed.", "chatFont.fnt"
            );
            l->setAlignment(kCCTextAlignmentCenter);
            l->setColor({200, 200, 200});
            l->setScale(0.55f);
            l->setPosition({m_win.width / 2.f, m_win.height / 2.f});
            l->setOpacity(0);
            l->runAction(CCFadeIn::create(0.5f));
            m_content->addChild(l, 10);
        });
        after(delay + 7.6f, [this] { finish(); });
    }

    // ------------------------------------------------------------- teardown
    void cleanupState() {
        if (m_cleaned) return;
        m_cleaned = true;
        restoreMenu();
        for (auto& t : m_temps) {
            if (t.node) { t.node->removeFromParent(); t.node->release(); t.node = nullptr; }
        }
        m_temps.clear();
        if (m_scare) { m_scare->removeFromParent(); m_scare->release(); m_scare = nullptr; }
        if (auto engine = FMODAudioEngine::sharedEngine()) {
            engine->stopAllEffects();
            if (m_musicPaused) engine->resumeAllMusic();
        }
        m_musicPaused = false;
        if (s_active == this) s_active = nullptr;
    }

    void finish() {
        if (m_finished) return;
        m_finished = true;
        this->setTouchEnabled(false);
        this->unscheduleUpdate();
        cleanupState();
        this->setVisible(false);
        // remove next frame, never while we are still inside our own update/touch
        Ref<CorruptionOverlay> self = this;
        geode::queueInMainThread([self] { self->removeFromParent(); });
    }
};

CorruptionOverlay* CorruptionOverlay::s_active = nullptr;

} // namespace

class $modify(AutoDecoMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        if (!s_introPlayed) {
            s_introPlayed = true;
            if (auto overlay = CorruptionOverlay::create(this)) {
                this->addChild(overlay, 100000);
            }
        }
        return true;
    }

    // keyboard / Android back button do nothing while the "virus" runs
    void keyBackClicked() {
        if (CorruptionOverlay::s_active) return;
        MenuLayer::keyBackClicked();
    }

    void keyDown(enumKeyCodes key, double timestamp) {
        if (CorruptionOverlay::s_active) return;
        MenuLayer::keyDown(key, timestamp);
    }
};
