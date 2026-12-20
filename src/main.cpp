#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <fstream>
#include <iterator>
#include "gdr2.hpp"

using namespace geode::prelude;

namespace {
    std::optional<gdr2::Macro> g_macro;
    std::filesystem::path g_loadedPath;
    bool g_loadedOnce = false;

    // (Re)load the macro if the path in settings changed.
    void refreshMacro() {
        auto path = Mod::get()->getSettingValue<std::filesystem::path>("macro-path");
        if (g_loadedOnce && path == g_loadedPath) return;
        g_loadedOnce = true;
        g_loadedPath = path;
        g_macro.reset();
        if (path.empty()) return;

        std::ifstream f(path, std::ios::binary);
        if (!f) {
            Notification::create("Frame Window Counter: can't open macro", NotificationIcon::Error)->show();
            return;
        }
        std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());

        gdr2::Macro m;
        std::string err;
        if (!gdr2::parse(bytes, m, err)) {
            log::error("GDR2 import failed: {}", err);
            Notification::create("Frame Window Counter: " + err, NotificationIcon::Error)->show();
            return;
        }
        log::info("GDR2 imported: {} inputs, {} frames, {} fps", m.inputs.size(), m.totalFrames(), m.framerate);
        g_macro = std::move(m);
        Notification::create(
            fmt::format("Macro imported: {} inputs", g_macro->inputs.size()),
            NotificationIcon::Success
        )->show();
    }
}

class $modify(FWCPlayLayer, PlayLayer) {
    struct Fields {
        CCLabelBMFont* label = nullptr;
    };

    bool init(GJGameLevel* level, bool useReplay, bool dontCreateObjects) {
        if (!PlayLayer::init(level, useReplay, dontCreateObjects)) return false;
        if (!Mod::get()->getSettingValue<bool>("enabled")) return true;

        refreshMacro();

        auto label = CCLabelBMFont::create("Frame: 0", "bigFont.fnt");
        label->setID("frame-window-counter"_spr);
        label->setZOrder(1000);
        m_fields->label = label;
        m_uiLayer->addChild(label);
        applyLayout();
        return true;
    }

    void applyLayout() {
        auto label = m_fields->label;
        if (!label) return;
        auto mod = Mod::get();
        auto win = CCDirector::get()->getWinSize();
        auto corner = mod->getSettingValue<std::string>("corner");
        float scale = static_cast<float>(mod->getSettingValue<double>("scale"));
        float opacity = static_cast<float>(mod->getSettingValue<double>("opacity"));
        constexpr float pad = 8.f;

        bool right = corner.find("Right") != std::string::npos;
        bool top = corner.find("Top") != std::string::npos;

        label->setScale(scale);
        label->setOpacity(static_cast<GLubyte>(opacity * 255.f));
        label->setAnchorPoint({ right ? 1.f : 0.f, top ? 1.f : 0.f });
        label->setAlignment(right ? kCCTextAlignmentRight : kCCTextAlignmentLeft);
        label->setPosition({
            right ? win.width - pad : pad,
            // keep clear of the vanilla percentage / progress bar at the top
            top ? win.height - pad - 25.f : pad
        });
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        auto label = m_fields->label;
        if (!label) return;

        auto mod = Mod::get();
        const uint64_t frame = static_cast<uint64_t>(std::max(0, static_cast<int>(m_gameState.m_currentProgress)));

        std::string text = fmt::format("Frame: {}", frame);
        ccColor3B color = { 255, 255, 255 };

        if (g_macro) {
            if (mod->getSettingValue<bool>("show-total")) {
                text += fmt::format(" / {}", g_macro->totalFrames());
            }
            if (mod->getSettingValue<bool>("show-next")) {
                auto const& inputs = g_macro->inputs;
                auto it = std::lower_bound(inputs.begin(), inputs.end(), frame,
                    [](gdr2::Input const& in, uint64_t f) { return in.frame < f; });
                if (it != inputs.end()) {
                    uint64_t window = static_cast<uint64_t>(std::max<int64_t>(0, mod->getSettingValue<int64_t>("window")));
                    uint64_t until = it->frame - frame;
                    text += fmt::format("\nNext: {} (+{}) P{} {}", it->frame, until, it->p2 ? 2 : 1, it->down ? "down" : "up");
                    // inside the window -> green (press) / red (release)
                    if (until <= window) color = it->down ? ccColor3B{ 90, 255, 90 } : ccColor3B{ 255, 90, 90 };
                } else {
                    text += "\nNext: -";
                }
            }
        }

        label->setString(text.c_str());
        label->setColor(color);
    }
};
