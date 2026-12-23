#include <Geode/Geode.hpp>
#include <Geode/binding/ButtonSprite.hpp>
#include <Geode/binding/CCMenuItemToggler.hpp>
#include <Geode/binding/Slider.hpp>
#include <Geode/loader/SettingV3.hpp>
#include <Geode/modify/LevelEditorLayer.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/ui/BasedButtonSprite.hpp>
#include <Geode/ui/GeodeUI.hpp>
#include <Geode/ui/Popup.hpp>

#include "PulseSource.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

using namespace geode::prelude;

namespace {

constexpr float kTwoPi = 6.28318530718f;

constexpr std::array<char const*, 7> kFontOptions = {
    "Public Pixel",
    "Minecraft",
    "Bitwise",
    "Crafting Lesson",
    "Pusab (GD Big)",
    "FONT05",
    "Chat Font",
};

constexpr std::array<char const*, 6> kFormatOptions = {
    "Heart + {bpm}",
    "{bpm} + Heart",
    "{bpm}",
    "{bpm} BPM",
    "HR {bpm}",
    "BPM {bpm}",
};

struct HudSettings {
    bool enabled = true;
    bool showInMenus = false;
    bool showInEditor = false;
    bool showOnlyWithData = false;
    std::string fontFile = "gjFont52.fnt";
    std::string fontName = "Public Pixel";
    std::string displayFormat = "Heart + {bpm}";
    bool pulseAnimation = true;
    std::string anchor = "Top-Left";
    float posX = 14.f;
    float posY = 12.f;
    float scale = 0.85f;
    uint8_t opacity = 245;
    bool smoothColors = true;
    int blueMax = 70;
    int greenMin = 80;
    int redMin = 100;
    ccColor3B colorBlue{0x3D, 0xA5, 0xFF};
    ccColor3B colorGreen{0x3C, 0xFF, 0x5E};
    ccColor3B colorRed{0xFF, 0x3B, 0x3B};
    ccColor3B colorNoData{0xC8, 0xC8, 0xC8};
    int staleTimeoutSec = 10;
    int previewBpm = 0;
};

struct PixelHeartTextures {
    CCTexture2D* base = nullptr;      // Tintable fill + black outline + drop shadow
    CCTexture2D* highlight = nullptr; // Pure white specular highlight (untinted)
};

// Crisp 11x10 retro pixel heart with white L-highlight, 1px black outline, and
// 1px drop shadow matching Geometry Dash's Public Pixel style.
PixelHeartTextures const& getPixelHeartTextures() {
    static PixelHeartTextures s_tex;
    if (s_tex.base && s_tex.highlight) return s_tex;

    static constexpr std::array<std::string_view, 10> kHeart = {
        "..##...##..",
        ".####.####.",
        "#W#########",
        "#W#########",
        "#WW########",
        ".#WW######.",
        "..#W#####..",
        "...#####...",
        "....###....",
        ".....#.....",
    };

    constexpr int kH = static_cast<int>(kHeart.size());
    constexpr int kW = 11;
    constexpr int kCW = kW + 3; // 1px outline left/right + 1px shadow right
    constexpr int kCH = kH + 3; // 1px outline top/bottom + 1px shadow bottom

    std::array<uint8_t, kCW * kCH> grid{}; // 0=empty, 1=shadow, 2=outline, 3=fill, 4=white highlight
    auto at = [&](int r, int c) -> uint8_t& { return grid[static_cast<size_t>(r * kCW + c)]; };

    for (int r = 0; r < kH; ++r) {
        for (int c = 0; c < kW; ++c) {
            if (kHeart[r][c] == '#') {
                at(r + 1, c + 1) = 3;
            } else if (kHeart[r][c] == 'W') {
                at(r + 1, c + 1) = 4;
            }
        }
    }
    for (int r = 0; r < kCH; ++r) {
        for (int c = 0; c < kCW; ++c) {
            if (at(r, c) != 0) continue;
            bool adj =
                (r > 0 && at(r - 1, c) >= 3) ||
                (r + 1 < kCH && at(r + 1, c) >= 3) ||
                (c > 0 && at(r, c - 1) >= 3) ||
                (c + 1 < kCW && at(r, c + 1) >= 3);
            if (adj) at(r, c) = 2;
        }
    }
    for (int r = kCH - 1; r >= 1; --r) {
        for (int c = kCW - 1; c >= 1; --c) {
            if (at(r, c) == 0 && at(r - 1, c - 1) >= 2) {
                at(r, c) = 1;
            }
        }
    }

    std::vector<uint8_t> baseRgba(static_cast<size_t>(kCW * kCH * 4), 0);
    std::vector<uint8_t> hiRgba(static_cast<size_t>(kCW * kCH * 4), 0);
    for (int r = 0; r < kCH; ++r) {
        for (int c = 0; c < kCW; ++c) {
            size_t idx = static_cast<size_t>((r * kCW + c) * 4);
            uint8_t v = at(r, c);
            if (v == 3 || v == 4) { // Base fill under highlight too so no seams show
                baseRgba[idx + 0] = 255;
                baseRgba[idx + 1] = 255;
                baseRgba[idx + 2] = 255;
                baseRgba[idx + 3] = 255;
            } else if (v == 2) {
                baseRgba[idx + 0] = 0;
                baseRgba[idx + 1] = 0;
                baseRgba[idx + 2] = 0;
                baseRgba[idx + 3] = 255;
            } else if (v == 1) {
                baseRgba[idx + 0] = 0;
                baseRgba[idx + 1] = 0;
                baseRgba[idx + 2] = 0;
                baseRgba[idx + 3] = 115;
            }
            if (v == 4) {
                hiRgba[idx + 0] = 255;
                hiRgba[idx + 1] = 255;
                hiRgba[idx + 2] = 255;
                hiRgba[idx + 3] = 255;
            }
        }
    }

    auto makeTex = [&](std::vector<uint8_t> const& buf) -> CCTexture2D* {
        auto* tex = new CCTexture2D();
        if (tex->initWithData(
                buf.data(),
                kCCTexture2DPixelFormat_RGBA8888,
                kCW,
                kCH,
                CCSize(static_cast<float>(kCW), static_cast<float>(kCH))
            )) {
            tex->setAliasTexParameters();
            return tex;
        }
        delete tex;
        return nullptr;
    };

    s_tex.base = makeTex(baseRgba);
    s_tex.highlight = makeTex(hiRgba);
    return s_tex;
}

CCSprite* createPixelHeartSprite() {
    auto const& texs = getPixelHeartTextures();
    if (!texs.base) return nullptr;
    auto* baseSpr = CCSprite::createWithTexture(texs.base);
    if (!baseSpr) return nullptr;
    baseSpr->setCascadeColorEnabled(false);
    baseSpr->setCascadeOpacityEnabled(true);
    if (texs.highlight) {
        auto* hiSpr = CCSprite::createWithTexture(texs.highlight);
        if (hiSpr) {
            auto sz = baseSpr->getContentSize();
            hiSpr->setPosition(ccp(sz.width * 0.5f, sz.height * 0.5f));
            hiSpr->setColor({255, 255, 255});
            baseSpr->addChild(hiSpr, 1);
        }
    }
    return baseSpr;
}

std::string fontNameToFile(std::string_view name) {
    if (name == "Public Pixel") return "gjFont52.fnt";
    if (name == "Minecraft") return "gjFont18.fnt";
    if (name == "Bitwise") return "gjFont45.fnt";
    if (name == "Crafting Lesson") return "gjFont55.fnt";
    if (name == "Pusab (GD Big)") return "bigFont.fnt";
    if (name == "FONT05") return "gjFont05.fnt";
    if (name == "Chat Font") return "chatFont.fnt";
    return "gjFont52.fnt";
}

bool formatUsesHeart(std::string_view fmtStr) {
    return fmtStr == "Heart + {bpm}" || fmtStr == "{bpm} + Heart";
}

bool formatHeartOnLeft(std::string_view fmtStr) {
    return fmtStr == "Heart + {bpm}";
}

std::string formatLabelText(int bpm, std::string_view fmtStr) {
    std::string val = (bpm > 0) ? std::to_string(bpm) : "--";
    if (formatUsesHeart(fmtStr)) {
        return val;
    }
    std::string out(fmtStr);
    size_t pos = out.find("{bpm}");
    if (pos != std::string::npos) {
        out.replace(pos, 5, val);
    }
    return out;
}

std::string formatDisplayName(std::string_view fmtStr) {
    if (fmtStr == "Heart + {bpm}") return "Heart + 92";
    if (fmtStr == "{bpm} + Heart") return "92 + Heart";
    if (fmtStr == "{bpm}") return "92";
    if (fmtStr == "{bpm} BPM") return "92 BPM";
    if (fmtStr == "HR {bpm}") return "HR 92";
    if (fmtStr == "BPM {bpm}") return "BPM 92";
    return std::string(fmtStr);
}

template <size_t N>
int findOptionIndex(std::array<char const*, N> const& opts, std::string_view value) {
    for (size_t i = 0; i < N; ++i) {
        if (value == opts[i]) return static_cast<int>(i);
    }
    return 0;
}

std::filesystem::path resolveBpmFilePath(std::string const& configured) {
    if (!configured.empty()) {
        return std::filesystem::path(configured);
    }
    return Mod::get()->getConfigDir(true) / "bpm.txt";
}

void pushSourceConfigFromSettings() {
    auto* mod = Mod::get();
    watch_pulse::SourceConfig src;
    auto mode = mod->getSettingValue<std::string>("source-mode");
    src.mode = (mode == "Local HTTP") ? watch_pulse::SourceMode::Http : watch_pulse::SourceMode::File;
    src.filePath = resolveBpmFilePath(mod->getSettingValue<std::string>("file-path"));
    src.httpUrl = mod->getSettingValue<std::string>("http-url");
    src.pollIntervalMs = static_cast<int>(mod->getSettingValue<int64_t>("poll-interval-ms"));
    src.staleTimeoutSec = static_cast<int>(mod->getSettingValue<int64_t>("stale-timeout-sec"));
    watch_pulse::PulseSource::get().configure(std::move(src));
}

HudSettings loadHudSettings() {
    auto* mod = Mod::get();
    HudSettings s;
    s.enabled = mod->getSettingValue<bool>("enabled");
    s.showInMenus = mod->getSettingValue<bool>("show-in-menus");
    s.showInEditor = mod->getSettingValue<bool>("show-in-editor");
    s.showOnlyWithData = mod->getSettingValue<bool>("show-only-with-data");
    s.fontName = mod->getSettingValue<std::string>("font");
    s.fontFile = fontNameToFile(s.fontName);
    s.displayFormat = mod->getSettingValue<std::string>("display-format");
    s.pulseAnimation = mod->getSettingValue<bool>("pulse-animation");
    s.anchor = mod->getSettingValue<std::string>("anchor");
    s.posX = static_cast<float>(mod->getSettingValue<double>("pos-x"));
    s.posY = static_cast<float>(mod->getSettingValue<double>("pos-y"));
    s.scale = static_cast<float>(mod->getSettingValue<double>("scale"));
    s.opacity = static_cast<uint8_t>(std::clamp<int64_t>(mod->getSettingValue<int64_t>("opacity"), 10, 255));
    s.smoothColors = mod->getSettingValue<bool>("smooth-colors");
    s.blueMax = static_cast<int>(mod->getSettingValue<int64_t>("blue-max"));
    s.greenMin = static_cast<int>(mod->getSettingValue<int64_t>("green-min"));
    s.redMin = static_cast<int>(mod->getSettingValue<int64_t>("red-min"));
    s.colorBlue = mod->getSettingValue<ccColor3B>("color-blue");
    s.colorGreen = mod->getSettingValue<ccColor3B>("color-green");
    s.colorRed = mod->getSettingValue<ccColor3B>("color-red");
    s.colorNoData = mod->getSettingValue<ccColor3B>("color-nodata");
    s.staleTimeoutSec = static_cast<int>(mod->getSettingValue<int64_t>("stale-timeout-sec"));
    s.previewBpm = static_cast<int>(mod->getSettingValue<int64_t>("preview-bpm"));
    return s;
}

std::atomic<uint64_t> g_settingsVersion{1};
HudSettings g_cachedSettings;
std::mutex g_settingsMutex;

void refreshCachedSettings() {
    auto next = loadHudSettings();
    {
        std::lock_guard lock(g_settingsMutex);
        g_cachedSettings = std::move(next);
    }
    g_settingsVersion.fetch_add(1, std::memory_order_release);
}

HudSettings getCachedSettings() {
    std::lock_guard lock(g_settingsMutex);
    return g_cachedSettings;
}

ccColor3B lerpColor(ccColor3B a, ccColor3B b, float t) {
    t = std::clamp(t, 0.f, 1.f);
    return ccColor3B{
        static_cast<GLubyte>(std::lround(a.r + (b.r - a.r) * t)),
        static_cast<GLubyte>(std::lround(a.g + (b.g - a.g) * t)),
        static_cast<GLubyte>(std::lround(a.b + (b.b - a.b) * t)),
    };
}

ccColor3B colorForBpm(int bpm, HudSettings const& s) {
    if (bpm <= 0) return s.colorNoData;

    int bMax = std::min(s.blueMax, s.greenMin);
    int gMin = std::max(s.blueMax, s.greenMin);
    int rMin = std::max(gMin, s.redMin);

    if (bpm <= bMax) {
        return s.colorBlue;
    }
    if (bpm < gMin) {
        if (s.smoothColors && gMin > bMax) {
            float t = static_cast<float>(bpm - bMax) / static_cast<float>(gMin - bMax);
            return lerpColor(s.colorBlue, s.colorGreen, t);
        }
        return s.colorBlue;
    }
    if (bpm < rMin) {
        return s.colorGreen;
    }
    return s.colorRed;
}

enum class HudContext {
    Play,
    Menu,
    Editor,
    Preview,
};

class PulseHudNode : public CCNode {
public:
    static PulseHudNode* create(HudContext ctx) {
        auto* ret = new PulseHudNode();
        if (ret && ret->init(ctx)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    CCRect getWorldRect() const {
        if (!m_content) return CCRectZero;
        return m_content->boundingBox();
    }

    CCPoint getContentCenterWorld() const {
        if (!m_content) return ccp(0.f, 0.f);
        auto box = m_content->boundingBox();
        return ccp(box.getMidX(), box.getMidY());
    }

private:
    HudContext m_context = HudContext::Play;
    CCNode* m_content = nullptr;
    CCSprite* m_heart = nullptr;
    CCLabelBMFont* m_label = nullptr;
    HudSettings m_cfg;
    uint64_t m_appliedVersion = 0;
    int m_lastBpm = -1;
    std::string m_currentFont;
    float m_heartBaseScale = 1.f;
    float m_beatPhase = 0.f;

    bool init(HudContext ctx) {
        if (!CCNode::init()) return false;
        m_context = ctx;
        this->setID("watch-pulse-hud"_spr);
        this->setZOrder(100);

        m_content = CCNode::create();
        m_content->ignoreAnchorPointForPosition(false);
        this->addChild(m_content);

        m_heart = createPixelHeartSprite();
        if (m_heart) {
            m_heart->setID("watch-pulse-heart"_spr);
            m_content->addChild(m_heart);
        }

        this->applySettings();
        this->scheduleUpdate();
        return true;
    }

    bool shouldBeVisibleNow(int bpm) const {
        if (m_context == HudContext::Preview) return m_cfg.enabled;
        if (!m_cfg.enabled) return false;
        if (m_context == HudContext::Menu && !m_cfg.showInMenus) return false;
        if (m_context == HudContext::Editor && !m_cfg.showInEditor) return false;
        if (m_cfg.showOnlyWithData && bpm <= 0) return false;
        return true;
    }

    void recreateLabelIfNeeded() {
        if (m_label && m_currentFont == m_cfg.fontFile) return;
        if (m_label) {
            m_label->removeFromParent();
            m_label = nullptr;
        }
        m_currentFont = m_cfg.fontFile;
        m_label = CCLabelBMFont::create("--", m_currentFont.c_str());
        if (!m_label) {
            m_currentFont = "bigFont.fnt";
            m_label = CCLabelBMFont::create("--", m_currentFont.c_str());
        }
        if (m_label) {
            m_label->setID("watch-pulse-label"_spr);
            m_content->addChild(m_label);
        }
        m_lastBpm = -1;
    }

    void layoutContentChildren() {
        if (!m_content || !m_label) return;
        bool useHeart = m_heart && formatUsesHeart(m_cfg.displayFormat);
        auto labelSize = m_label->getContentSize();
        float labelH = std::max(12.f, labelSize.height);

        if (m_heart) {
            m_heart->setVisible(useHeart);
        }

        if (useHeart && m_heart) {
            auto heartSize = m_heart->getContentSize();
            float targetH = std::max(10.f, labelH * 0.65f);
            m_heartBaseScale = targetH / std::max(1.f, heartSize.height);
            m_heart->setScale(m_heartBaseScale);
            float heartW = heartSize.width * m_heartBaseScale;
            float gap = std::max(3.f, labelH * 0.14f);
            float totalW = heartW + gap + labelSize.width;
            float totalH = std::max(labelH, targetH);

            m_content->setContentSize(CCSize(totalW, totalH));
            m_heart->setAnchorPoint(ccp(0.5f, 0.5f));
            m_label->setAnchorPoint(ccp(0.5f, 0.5f));

            if (formatHeartOnLeft(m_cfg.displayFormat)) {
                m_heart->setPosition(ccp(heartW * 0.5f, totalH * 0.5f));
                m_label->setPosition(ccp(heartW + gap + labelSize.width * 0.5f, totalH * 0.5f));
            } else {
                m_label->setPosition(ccp(labelSize.width * 0.5f, totalH * 0.5f));
                m_heart->setPosition(ccp(labelSize.width + gap + heartW * 0.5f, totalH * 0.5f));
            }
        } else {
            m_content->setContentSize(labelSize);
            m_label->setAnchorPoint(ccp(0.5f, 0.5f));
            m_label->setPosition(ccp(labelSize.width * 0.5f, labelSize.height * 0.5f));
        }
    }

    void applyLayout() {
        if (!m_content) return;
        auto winSize = CCDirector::sharedDirector()->getWinSize();
        CCPoint anchor = ccp(0.f, 1.f);
        CCPoint pos = ccp(m_cfg.posX, winSize.height - m_cfg.posY);

        if (m_cfg.anchor == "Top-Left") {
            anchor = ccp(0.f, 1.f);
            pos = ccp(m_cfg.posX, winSize.height - m_cfg.posY);
        } else if (m_cfg.anchor == "Top-Right") {
            anchor = ccp(1.f, 1.f);
            pos = ccp(winSize.width - m_cfg.posX, winSize.height - m_cfg.posY);
        } else if (m_cfg.anchor == "Bottom-Left") {
            anchor = ccp(0.f, 0.f);
            pos = ccp(m_cfg.posX, m_cfg.posY);
        } else if (m_cfg.anchor == "Bottom-Right") {
            anchor = ccp(1.f, 0.f);
            pos = ccp(winSize.width - m_cfg.posX, m_cfg.posY);
        } else if (m_cfg.anchor == "Top-Center") {
            anchor = ccp(0.5f, 1.f);
            pos = ccp(winSize.width * 0.5f + m_cfg.posX, winSize.height - m_cfg.posY);
        } else if (m_cfg.anchor == "Bottom-Center") {
            anchor = ccp(0.5f, 0.f);
            pos = ccp(winSize.width * 0.5f + m_cfg.posX, m_cfg.posY);
        } else if (m_cfg.anchor == "Custom (X/Y)") {
            anchor = ccp(0.5f, 0.5f);
            pos = ccp(m_cfg.posX, m_cfg.posY);
        }

        m_content->setAnchorPoint(anchor);
        m_content->setPosition(pos);
        m_content->setScale(m_cfg.scale);
    }

    void applySettings() {
        m_cfg = getCachedSettings();
        m_appliedVersion = g_settingsVersion.load(std::memory_order_acquire);
        this->recreateLabelIfNeeded();
        this->layoutContentChildren();
        this->applyLayout();
        m_lastBpm = -1;
    }

    void updateBpmVisual(int bpm) {
        if (!m_label) return;
        auto text = formatLabelText(bpm, m_cfg.displayFormat);
        m_label->setString(text.c_str());

        auto col = colorForBpm(bpm, m_cfg);
        m_label->setColor(col);
        m_label->setOpacity(m_cfg.opacity);

        if (m_heart) {
            m_heart->setColor(col);
            m_heart->setOpacity(m_cfg.opacity);
        }

        this->layoutContentChildren();
    }

    void update(float dt) override {
        uint64_t latestVersion = g_settingsVersion.load(std::memory_order_acquire);
        if (latestVersion != m_appliedVersion) {
            this->applySettings();
        }

        int bpm = (m_cfg.previewBpm > 0)
            ? m_cfg.previewBpm
            : watch_pulse::PulseSource::get().getBpm(m_cfg.staleTimeoutSec);

        bool vis = this->shouldBeVisibleNow(bpm);
        if (m_content && m_content->isVisible() != vis) {
            m_content->setVisible(vis);
        }
        if (!vis || !m_label || !m_content) return;

        if (bpm != m_lastBpm) {
            m_lastBpm = bpm;
            this->updateBpmVisual(bpm);
        }

        if (m_cfg.pulseAnimation && bpm > 0) {
            float beatsPerSec = static_cast<float>(bpm) / 60.f;
            m_beatPhase += dt * beatsPerSec * kTwoPi;
            if (m_beatPhase >= kTwoPi) {
                m_beatPhase = std::fmod(m_beatPhase, kTwoPi);
            }
            float s = std::max(0.f, std::sin(m_beatPhase));
            float beat = s * s * s * s;

            if (m_heart && m_heart->isVisible()) {
                // Bounce only the crisp pixel heart while digits stay steady.
                m_heart->setScale(m_heartBaseScale * (1.f + beat * 0.22f));
                if (m_content->getScale() != m_cfg.scale) {
                    m_content->setScale(m_cfg.scale);
                }
            } else {
                m_content->setScale(m_cfg.scale * (1.f + beat * 0.08f));
            }
        } else {
            if (m_heart && m_heart->getScale() != m_heartBaseScale) {
                m_heart->setScale(m_heartBaseScale);
            }
            if (m_content->getScale() != m_cfg.scale) {
                m_content->setScale(m_cfg.scale);
            }
        }
    }
};

class WatchPulsePopup : public geode::Popup {
public:
    static WatchPulsePopup* create() {
        auto* ret = new WatchPulsePopup();
        if (ret && ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    void show() override {
        Popup::show();
        // Keep the paused level bright and easy to see while editing.
        this->stopAllActions();
        this->setOpacity(35);
    }

private:
    PulseHudNode* m_previewHud = nullptr;
    CCLabelBMFont* m_previewLabel = nullptr;
    CCLabelBMFont* m_xLabel = nullptr;
    CCLabelBMFont* m_yLabel = nullptr;
    CCLabelBMFont* m_sizeLabel = nullptr;
    CCLabelBMFont* m_alphaLabel = nullptr;
    CCLabelBMFont* m_fontLabel = nullptr;
    CCLabelBMFont* m_fmtLabel = nullptr;

    Slider* m_previewSlider = nullptr;
    Slider* m_xSlider = nullptr;
    Slider* m_ySlider = nullptr;
    Slider* m_sizeSlider = nullptr;
    Slider* m_alphaSlider = nullptr;

    CCMenuItemToggler* m_enabledToggle = nullptr;
    CCMenuItemToggler* m_beatToggle = nullptr;
    CCMenuItemToggler* m_smoothToggle = nullptr;

    bool m_draggingHud = false;
    CCPoint m_dragOffset = ccp(0.f, 0.f);
    bool m_updatingUI = false;

    static constexpr float kPanelW = 416.f;
    static constexpr float kPanelH = 174.f;
    static constexpr float kScaleMin = 0.2f;
    static constexpr float kScaleMax = 2.5f;
    static constexpr float kAlphaMin = 10.f;
    static constexpr float kAlphaMax = 255.f;
    static constexpr float kPreviewMax = 360.f;

    CCMenuItemSpriteExtra* makePill(char const* text, float width, int tag, SEL_MenuHandler cb, ccColor3B tint = {255, 255, 255}) {
        auto* spr = ButtonSprite::create(text, static_cast<int>(width), true, "bigFont.fnt", "GJ_button_04.png", 20.f, 0.42f);
        spr->setColor(tint);
        auto* btn = CCMenuItemSpriteExtra::create(spr, this, cb);
        btn->setTag(tag);
        return btn;
    }

    Slider* makeSlider(float x, float y, float scale, SEL_MenuHandler cb) {
        auto* s = Slider::create(this, cb, scale);
        s->setPosition(ccp(x, y));
        s->setLiveDragging(true);
        m_mainLayer->addChild(s, 5);
        return s;
    }

    CCLabelBMFont* makeLabel(char const* text, float x, float y, float scale, CCPoint anchor = ccp(0.f, 0.5f)) {
        auto* lbl = CCLabelBMFont::create(text, "bigFont.fnt");
        lbl->setAnchorPoint(anchor);
        lbl->setPosition(ccp(x, y));
        lbl->setScale(scale);
        m_mainLayer->addChild(lbl, 5);
        return lbl;
    }

    bool init() override {
        if (!Popup::init(kPanelW, kPanelH, "GJ_square01.png")) {
            return false;
        }
        m_noElasticity = true;

        auto winSize = CCDirector::sharedDirector()->getWinSize();
        m_mainLayer->setPosition(ccp(winSize.width * 0.5f, 92.f));

        this->setTitle("Watch Pulse", "goldFont.fnt", 0.62f, 16.f);

        // Live full-brightness preview rendered at exact GD gameplay coordinates.
        m_previewHud = PulseHudNode::create(HudContext::Preview);
        m_previewHud->setZOrder(50);
        this->addChild(m_previewHud, 50);

        // "More" button opens full Geode settings (custom hex colors, thresholds, bpm.txt / HTTP).
        auto* moreSpr = ButtonSprite::create("Colors", 52, true, "bigFont.fnt", "GJ_button_04.png", 18.f, 0.36f);
        auto* moreBtn = CCMenuItemSpriteExtra::create(moreSpr, this, menu_selector(WatchPulsePopup::onOpenMore));
        moreBtn->setPosition(ccp(kPanelW - 34.f, kPanelH - 16.f));
        m_buttonMenu->addChild(moreBtn);

        // Row 1: Preview BPM
        m_previewLabel = this->makeLabel("Preview: Live", 14.f, 132.f, 0.31f);
        m_previewSlider = this->makeSlider(150.f, 132.f, 0.42f, menu_selector(WatchPulsePopup::onPreviewSlider));
        int quickBpms[] = {0, 62, 75, 90, 125};
        char const* quickLabels[] = {"Live", "62", "75", "90", "125"};
        float quickX[] = {228.f, 268.f, 304.f, 340.f, 378.f};
        float quickW[] = {36.f, 28.f, 28.f, 28.f, 32.f};
        ccColor3B quickTints[] = {
            {220, 220, 220},
            {110, 185, 255},
            {100, 235, 200},
            {120, 255, 145},
            {255, 115, 115},
        };
        for (int i = 0; i < 5; ++i) {
            auto* b = this->makePill(quickLabels[i], quickW[i], quickBpms[i], menu_selector(WatchPulsePopup::onQuickBpm), quickTints[i]);
            b->setPosition(ccp(quickX[i], 132.f));
            m_buttonMenu->addChild(b);
        }

        // Row 2: X / Y sliders + corner presets
        m_xLabel = this->makeLabel("X: 14", 14.f, 104.f, 0.31f);
        m_xSlider = this->makeSlider(96.f, 104.f, 0.38f, menu_selector(WatchPulsePopup::onPosSlider));

        m_yLabel = this->makeLabel("Y: 12", 146.f, 104.f, 0.31f);
        m_ySlider = this->makeSlider(228.f, 104.f, 0.38f, menu_selector(WatchPulsePopup::onPosSlider));

        char const* cornerLabels[] = {"TL", "TR", "BL", "BR"};
        float cornerX[] = {292.f, 323.f, 354.f, 385.f};
        for (int i = 0; i < 4; ++i) {
            auto* b = this->makePill(cornerLabels[i], 25.f, i, menu_selector(WatchPulsePopup::onCorner));
            b->setPosition(ccp(cornerX[i], 104.f));
            m_buttonMenu->addChild(b);
        }

        // Row 3: Scale & Opacity
        m_sizeLabel = this->makeLabel("Size: 0.85", 14.f, 76.f, 0.31f);
        m_sizeSlider = this->makeSlider(136.f, 76.f, 0.48f, menu_selector(WatchPulsePopup::onSizeSlider));

        m_alphaLabel = this->makeLabel("Alpha: 245", 204.f, 76.f, 0.31f);
        m_alphaSlider = this->makeSlider(338.f, 76.f, 0.48f, menu_selector(WatchPulsePopup::onAlphaSlider));

        // Row 4: Font & Format cyclers
        auto makeArrow = [&](bool right, float x, float y, int tag, SEL_MenuHandler cb) {
            auto* spr = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
            spr->setScale(0.45f);
            if (right) spr->setFlipX(true);
            auto* btn = CCMenuItemSpriteExtra::create(spr, this, cb);
            btn->setTag(tag);
            btn->setPosition(ccp(x, y));
            m_buttonMenu->addChild(btn);
        };

        makeArrow(false, 22.f, 46.f, -1, menu_selector(WatchPulsePopup::onCycleFont));
        m_fontLabel = this->makeLabel("Public Pixel", 108.f, 46.f, 0.4f, ccp(0.5f, 0.5f));
        makeArrow(true, 194.f, 46.f, 1, menu_selector(WatchPulsePopup::onCycleFont));

        makeArrow(false, 228.f, 46.f, -1, menu_selector(WatchPulsePopup::onCycleFormat));
        m_fmtLabel = this->makeLabel("Heart + 92", 311.f, 46.f, 0.4f, ccp(0.5f, 0.5f));
        makeArrow(true, 394.f, 46.f, 1, menu_selector(WatchPulsePopup::onCycleFormat));

        // Row 5: Quick toggles + drag hint
        auto makeToggle = [&](char const* title, float x, SEL_MenuHandler cb) -> CCMenuItemToggler* {
            auto* t = CCMenuItemToggler::createWithStandardSprites(this, cb, 0.55f);
            t->setPosition(ccp(x, 20.f));
            m_buttonMenu->addChild(t);
            this->makeLabel(title, x + 13.f, 20.f, 0.30f);
            return t;
        };

        m_enabledToggle = makeToggle("HUD", 24.f, menu_selector(WatchPulsePopup::onToggleEnabled));
        m_beatToggle = makeToggle("Beat", 98.f, menu_selector(WatchPulsePopup::onToggleBeat));
        m_smoothToggle = makeToggle("Smooth", 174.f, menu_selector(WatchPulsePopup::onToggleSmooth));

        auto* hint = this->makeLabel("Drag HUD to move", kPanelW - 14.f, 20.f, 0.27f, ccp(1.f, 0.5f));
        hint->setColor({205, 205, 205});

        this->syncUIFromSettings();
        handleTouchPriority(this);
        return true;
    }

    void syncUIFromSettings() {
        m_updatingUI = true;
        auto s = getCachedSettings();
        auto winSize = CCDirector::sharedDirector()->getWinSize();

        if (s.previewBpm > 0) {
            m_previewLabel->setString(fmt::format("Preview: {}", s.previewBpm).c_str());
            m_previewLabel->setColor(colorForBpm(s.previewBpm, s));
        } else {
            m_previewLabel->setString("Preview: Live");
            m_previewLabel->setColor({235, 235, 235});
        }
        m_previewSlider->setValue(std::clamp(static_cast<float>(s.previewBpm) / kPreviewMax, 0.f, 1.f));

        bool customPos = (s.anchor == "Custom (X/Y)");
        float xMax = customPos ? winSize.width : 360.f;
        float yMax = customPos ? winSize.height : 360.f;
        m_xLabel->setString(fmt::format("X: {}", static_cast<int>(std::lround(s.posX))).c_str());
        m_yLabel->setString(fmt::format("Y: {}", static_cast<int>(std::lround(s.posY))).c_str());
        m_xSlider->setValue(std::clamp(s.posX / std::max(1.f, xMax), 0.f, 1.f));
        m_ySlider->setValue(std::clamp(s.posY / std::max(1.f, yMax), 0.f, 1.f));

        m_sizeLabel->setString(fmt::format("Size: {:.2f}", s.scale).c_str());
        m_sizeSlider->setValue(std::clamp((s.scale - kScaleMin) / (kScaleMax - kScaleMin), 0.f, 1.f));

        m_alphaLabel->setString(fmt::format("Alpha: {}", static_cast<int>(s.opacity)).c_str());
        m_alphaSlider->setValue(std::clamp((static_cast<float>(s.opacity) - kAlphaMin) / (kAlphaMax - kAlphaMin), 0.f, 1.f));

        m_fontLabel->setString(s.fontName.c_str());
        m_fontLabel->limitLabelWidth(134.f, 0.40f, 0.18f);

        m_fmtLabel->setString(formatDisplayName(s.displayFormat).c_str());
        m_fmtLabel->limitLabelWidth(130.f, 0.40f, 0.18f);

        m_enabledToggle->toggle(s.enabled);
        m_beatToggle->toggle(s.pulseAnimation);
        m_smoothToggle->toggle(s.smoothColors);

        m_updatingUI = false;
    }

    void onOpenMore(CCObject*) {
        openSettingsPopup(Mod::get());
    }

    void onPreviewSlider(CCObject*) {
        if (m_updatingUI) return;
        int val = static_cast<int>(std::lround(m_previewSlider->getValue() * kPreviewMax));
        Mod::get()->setSettingValue<int64_t>("preview-bpm", val);
        refreshCachedSettings();
        this->syncUIFromSettings();
    }

    void onQuickBpm(CCObject* sender) {
        int val = sender->getTag();
        Mod::get()->setSettingValue<int64_t>("preview-bpm", val);
        refreshCachedSettings();
        this->syncUIFromSettings();
    }

    void onPosSlider(CCObject*) {
        if (m_updatingUI) return;
        auto s = getCachedSettings();
        auto winSize = CCDirector::sharedDirector()->getWinSize();
        bool customPos = (s.anchor == "Custom (X/Y)");
        float xMax = customPos ? winSize.width : 360.f;
        float yMax = customPos ? winSize.height : 360.f;
        float px = std::round(m_xSlider->getValue() * xMax);
        float py = std::round(m_ySlider->getValue() * yMax);
        Mod::get()->setSettingValue<double>("pos-x", px);
        Mod::get()->setSettingValue<double>("pos-y", py);
        refreshCachedSettings();
        m_xLabel->setString(fmt::format("X: {}", static_cast<int>(px)).c_str());
        m_yLabel->setString(fmt::format("Y: {}", static_cast<int>(py)).c_str());
    }

    void onCorner(CCObject* sender) {
        static constexpr std::array<char const*, 4> kCorners = {
            "Top-Left",
            "Top-Right",
            "Bottom-Left",
            "Bottom-Right",
        };
        int idx = std::clamp(sender->getTag(), 0, 3);
        Mod::get()->setSettingValue<std::string>("anchor", kCorners[idx]);
        Mod::get()->setSettingValue<double>("pos-x", 14.0);
        Mod::get()->setSettingValue<double>("pos-y", 12.0);
        refreshCachedSettings();
        this->syncUIFromSettings();
    }

    void onSizeSlider(CCObject*) {
        if (m_updatingUI) return;
        float sc = kScaleMin + m_sizeSlider->getValue() * (kScaleMax - kScaleMin);
        sc = std::round(sc * 20.f) / 20.f;
        Mod::get()->setSettingValue<double>("scale", sc);
        refreshCachedSettings();
        m_sizeLabel->setString(fmt::format("Size: {:.2f}", sc).c_str());
    }

    void onAlphaSlider(CCObject*) {
        if (m_updatingUI) return;
        int op = static_cast<int>(std::lround(kAlphaMin + m_alphaSlider->getValue() * (kAlphaMax - kAlphaMin)));
        Mod::get()->setSettingValue<int64_t>("opacity", op);
        refreshCachedSettings();
        m_alphaLabel->setString(fmt::format("Alpha: {}", op).c_str());
    }

    void onCycleFont(CCObject* sender) {
        auto s = getCachedSettings();
        int idx = findOptionIndex(kFontOptions, s.fontName);
        int delta = sender->getTag();
        int next = (idx + delta + static_cast<int>(kFontOptions.size())) % static_cast<int>(kFontOptions.size());
        Mod::get()->setSettingValue<std::string>("font", kFontOptions[next]);
        refreshCachedSettings();
        this->syncUIFromSettings();
    }

    void onCycleFormat(CCObject* sender) {
        auto s = getCachedSettings();
        int idx = findOptionIndex(kFormatOptions, s.displayFormat);
        int delta = sender->getTag();
        int next = (idx + delta + static_cast<int>(kFormatOptions.size())) % static_cast<int>(kFormatOptions.size());
        Mod::get()->setSettingValue<std::string>("display-format", kFormatOptions[next]);
        refreshCachedSettings();
        this->syncUIFromSettings();
    }

    void onToggleEnabled(CCObject*) {
        if (m_updatingUI) return;
        Mod::get()->setSettingValue<bool>("enabled", !getCachedSettings().enabled);
        refreshCachedSettings();
    }

    void onToggleBeat(CCObject*) {
        if (m_updatingUI) return;
        Mod::get()->setSettingValue<bool>("pulse-animation", !getCachedSettings().pulseAnimation);
        refreshCachedSettings();
    }

    void onToggleSmooth(CCObject*) {
        if (m_updatingUI) return;
        Mod::get()->setSettingValue<bool>("smooth-colors", !getCachedSettings().smoothColors);
        refreshCachedSettings();
    }

    bool ccTouchBegan(CCTouch* touch, CCEvent* event) override {
        if (m_previewHud) {
            auto loc = touch->getLocation();
            auto rect = m_previewHud->getWorldRect();
            // Add generous grab padding so small scales are easy to drag.
            rect.origin.x -= 8.f;
            rect.origin.y -= 8.f;
            rect.size.width += 16.f;
            rect.size.height += 16.f;
            if (rect.containsPoint(loc)) {
                m_draggingHud = true;
                auto center = m_previewHud->getContentCenterWorld();
                m_dragOffset = ccp(center.x - loc.x, center.y - loc.y);
                return true;
            }
        }
        return Popup::ccTouchBegan(touch, event);
    }

    void ccTouchMoved(CCTouch* touch, CCEvent* event) override {
        if (m_draggingHud) {
            auto loc = touch->getLocation();
            auto winSize = CCDirector::sharedDirector()->getWinSize();
            float nx = std::clamp(std::round(loc.x + m_dragOffset.x), 0.f, winSize.width);
            float ny = std::clamp(std::round(loc.y + m_dragOffset.y), 0.f, winSize.height);
            Mod::get()->setSettingValue<std::string>("anchor", "Custom (X/Y)");
            Mod::get()->setSettingValue<double>("pos-x", nx);
            Mod::get()->setSettingValue<double>("pos-y", ny);
            refreshCachedSettings();
            this->syncUIFromSettings();
            return;
        }
        Popup::ccTouchMoved(touch, event);
    }

    void ccTouchEnded(CCTouch* touch, CCEvent* event) override {
        if (m_draggingHud) {
            m_draggingHud = false;
            return;
        }
        Popup::ccTouchEnded(touch, event);
    }

    void ccTouchCancelled(CCTouch* touch, CCEvent* event) override {
        m_draggingHud = false;
        Popup::ccTouchCancelled(touch, event);
    }
};

} // namespace

$on_mod(Loaded) {
    refreshCachedSettings();
    pushSourceConfigFromSettings();
    watch_pulse::PulseSource::get().start();

    auto defaultFile = resolveBpmFilePath(Mod::get()->getSettingValue<std::string>("file-path"));
    log::info("Watch Pulse loaded. Default BPM file: {}", utils::string::pathToString(defaultFile));

    auto onAnySetting = [] {
        refreshCachedSettings();
        pushSourceConfigFromSettings();
    };

    listenForSettingChanges<bool>("enabled", [=](bool) { onAnySetting(); });
    listenForSettingChanges<bool>("show-in-menus", [=](bool) { onAnySetting(); });
    listenForSettingChanges<bool>("show-in-editor", [=](bool) { onAnySetting(); });
    listenForSettingChanges<bool>("show-only-with-data", [=](bool) { onAnySetting(); });
    listenForSettingChanges<std::string>("font", [=](std::string) { onAnySetting(); });
    listenForSettingChanges<std::string>("display-format", [=](std::string) { onAnySetting(); });
    listenForSettingChanges<bool>("pulse-animation", [=](bool) { onAnySetting(); });
    listenForSettingChanges<std::string>("anchor", [=](std::string) { onAnySetting(); });
    listenForSettingChanges<double>("pos-x", [=](double) { onAnySetting(); });
    listenForSettingChanges<double>("pos-y", [=](double) { onAnySetting(); });
    listenForSettingChanges<double>("scale", [=](double) { onAnySetting(); });
    listenForSettingChanges<int64_t>("opacity", [=](int64_t) { onAnySetting(); });
    listenForSettingChanges<bool>("smooth-colors", [=](bool) { onAnySetting(); });
    listenForSettingChanges<int64_t>("blue-max", [=](int64_t) { onAnySetting(); });
    listenForSettingChanges<int64_t>("green-min", [=](int64_t) { onAnySetting(); });
    listenForSettingChanges<int64_t>("red-min", [=](int64_t) { onAnySetting(); });
    listenForSettingChanges<ccColor3B>("color-blue", [=](ccColor3B) { onAnySetting(); });
    listenForSettingChanges<ccColor3B>("color-green", [=](ccColor3B) { onAnySetting(); });
    listenForSettingChanges<ccColor3B>("color-red", [=](ccColor3B) { onAnySetting(); });
    listenForSettingChanges<ccColor3B>("color-nodata", [=](ccColor3B) { onAnySetting(); });
    listenForSettingChanges<std::string>("source-mode", [=](std::string) { onAnySetting(); });
    listenForSettingChanges<std::string>("file-path", [=](std::string) { onAnySetting(); });
    listenForSettingChanges<std::string>("http-url", [=](std::string) { onAnySetting(); });
    listenForSettingChanges<int64_t>("poll-interval-ms", [=](int64_t) { onAnySetting(); });
    listenForSettingChanges<int64_t>("stale-timeout-sec", [=](int64_t) { onAnySetting(); });
    listenForSettingChanges<int64_t>("preview-bpm", [=](int64_t) { onAnySetting(); });
}

class $modify(WatchPulsePlayLayer, PlayLayer) {
    bool init(GJGameLevel* level, bool useReplay, bool dontCreateObjects) {
        if (!PlayLayer::init(level, useReplay, dontCreateObjects)) {
            return false;
        }
        if (auto* hud = PulseHudNode::create(HudContext::Play)) {
            this->addChild(hud, 100);
        }
        return true;
    }
};

class $modify(WatchPulsePauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();

        auto* icon = createPixelHeartSprite();
        CCNode* topNode = icon;
        if (icon) {
            icon->setColor({0xFF, 0x3B, 0x3B});
            icon->setScale(1.45f);
        } else {
            auto* lbl = CCLabelBMFont::create("HR", "bigFont.fnt");
            lbl->setScale(0.45f);
            topNode = lbl;
        }

        auto* btnSpr = CircleButtonSprite::create(topNode, CircleBaseColor::Gray, CircleBaseSize::SmallAlt);
        auto* btn = CCMenuItemSpriteExtra::create(
            btnSpr,
            this,
            menu_selector(WatchPulsePauseLayer::onOpenWatchPulse)
        );
        btn->setID("watch-pulse-pause-btn"_spr);

        if (auto* rightMenu = this->getChildByID("right-button-menu")) {
            rightMenu->addChild(btn);
            rightMenu->updateLayout();
        } else if (auto* leftMenu = this->getChildByID("left-button-menu")) {
            leftMenu->addChild(btn);
            leftMenu->updateLayout();
        } else {
            auto winSize = CCDirector::sharedDirector()->getWinSize();
            auto* menu = CCMenu::create();
            menu->setID("watch-pulse-pause-menu"_spr);
            menu->setPosition(ccp(winSize.width - 32.f, 32.f));
            menu->addChild(btn);
            this->addChild(menu, 10);
        }
    }

    void onOpenWatchPulse(CCObject*) {
        if (auto* popup = WatchPulsePopup::create()) {
            popup->show();
        }
    }
};

class $modify(WatchPulseMenuLayer, MenuLayer) {
    bool init() override {
        if (!MenuLayer::init()) {
            return false;
        }
        if (auto* hud = PulseHudNode::create(HudContext::Menu)) {
            this->addChild(hud, 100);
        }
        return true;
    }
};

class $modify(WatchPulseEditorLayer, LevelEditorLayer) {
    bool init(GJGameLevel* level, bool noUI) {
        if (!LevelEditorLayer::init(level, noUI)) {
            return false;
        }
        if (auto* hud = PulseHudNode::create(HudContext::Editor)) {
            this->addChild(hud, 100);
        }
        return true;
    }
};
