#include "pch.h"
#include "death/DeathScreen.h"
#include "death/core/DeathRules.h"
#include "fusionframework/Task.h"
#include "fusionui/FusionUI.h"
#include "fusionui/fo4/Hud.h"
#include "fusionui/fo4/HudGame.h"
#include "fusionui/fo4/Style.h"
#include "fusionui/screens/DeathScreen.h"
#include "hud/Keybinds.h"
#include "hud/Client.h"
#include "hud/Pull.h"
#include "hud/Settings.h"
#include "hud/InputHandlers.h"

#include <chrono>
#include <mutex>
#include <optional>

namespace fusionhud::death {
    namespace {
        using Clock = std::chrono::steady_clock;

        std::mutex g_mutex;
        std::optional<Screen> g_screen;  // game thread writes, render and input threads read
        Clock::time_point g_shownAt;

        // Game thread only.
        float g_deadFor{};
        Clock::time_point g_lastTick = Clock::now();

        bool Paused() {
            auto* ui = RE::UI::GetSingleton();
            auto* main = RE::Main::GetSingleton();
            return (ui && ui->menuMode) || (main && (!main->gameActive || main->freezeTime));
        }

        float ReloadTime() {
            auto* settings = RE::GameSettingCollection::GetSingleton();
            const auto* setting = settings ? settings->GetSetting("fPlayerDeathReloadTime") : nullptr;
            return setting ? setting->GetFloat() : 10.0F;
        }

        std::optional<Screen> Current(float& alpha) {
            std::scoped_lock lock(g_mutex);
            if (g_screen) alpha = Alpha(*g_screen, std::chrono::duration<float>(Clock::now() - g_shownAt).count());
            return g_screen;
        }

        class Overlay final : public fusionhud::Client {
        public:
            void OnContextCreated(const fusionui::FrameContext&) override { fusionui::fo4::InitContext(); }

            void Draw(const fusionui::FrameContext&) override {
                float alpha{};
                const auto screen = Current(alpha);
                if (!screen || alpha <= 0.0F || !fusionui::fo4::hud::Visible()) return;
                fusionui::screens::death::Model model;
                model.seconds = screen->seconds;
                model.title = screen->title;
                model.hint = screen->hint;
                fusionui::fo4::hud::Begin("##fusionhud-death", fusionui::fo4::kFo76Stage);
                fusionui::screens::death::Draw(model, alpha);
                fusionui::fo4::hud::End();
            }
        };
        Overlay g_overlay;

        // E and Enter accept as in every menu; the rest is the Keybindings page's Respawn.
        bool RespawnKey(const RE::ButtonEvent& button) {
            const auto code = button.GetBSButtonCode();
            return code == RE::BS_BUTTON_CODE::kE || code == RE::BS_BUTTON_CODE::kEnter || keybinds::Is(button, "respawnKey");
        }

        class Keys : public RE::BSInputEventUser {
        public:
            bool ShouldHandleEvent(const RE::InputEvent* event) override {
                const auto* button = event ? event->As<RE::ButtonEvent>() : nullptr;
                if (!button || !RespawnKey(*button)) return false;
                std::scoped_lock lock(g_mutex);
                return g_screen && Actionable(*g_screen);
            }

            void OnButtonEvent(const RE::ButtonEvent* event) override {
                if (!event || !event->QJustPressed()) return;
                if (auto* ui = RE::UI::GetSingleton(); ui && ui->menuMode) return;
                std::optional<Screen> screen;
                {
                    std::scoped_lock lock(g_mutex);
                    screen = g_screen;
                }
                if (!screen || !Actionable(*screen)) return;
                spdlog::info("death screen: respawn key for {} sequence={}", screen->provider, screen->sequence);
                if (auto* tasks = F4SE::GetTaskInterface())
                    tasks->AddTask([provider = screen->provider, sequence = screen->sequence] { pull::DeathAction(provider, sequence); });
            }
        };
        Keys g_keys;

        void Tick() {
            const auto now = Clock::now();
            const float step = Paused() ? 0.0F : std::min(std::chrono::duration<float>(now - g_lastTick).count(), 1.0F);
            g_lastTick = now;
            auto* player = RE::PlayerCharacter::GetSingleton();
            // IsDead(false) is also true for a player who is down and waiting for a revive.
            const bool dead = player && player->IsDead(true);
            g_deadFor = dead ? g_deadFor + step : 0.0F;
            const auto next = Enabled() ? Pick(pull::DeathFrame(), dead, g_deadFor, ReloadTime()) : std::nullopt;

            std::optional<Screen> before;
            {
                std::scoped_lock lock(g_mutex);
                before = g_screen;
                if (next == before) return;
                if (!before || !next || before->sequence != next->sequence || before->provider != next->provider) g_shownAt = now;
                g_screen = next;
            }
            if (before && next && next->sequence && before->sequence == next->sequence && Ticked(before->seconds, next->seconds))
                RE::UIUtils::PlayMenuSound("UIMenuOK");
            if (next && !before) {
                spdlog::info("death screen: open ({} sequence={})", next->provider.empty() ? "vanilla" : next->provider, next->sequence);
                fusionui::Open(g_overlay);
            } else if (!next) {
                fusionui::Close(g_overlay);
            }
        }
    }

    bool Enabled() { return settings::Effective()->GetBool("DeathScreen", "bEnabled", true); }

    void Install() {
        auto* controls = RE::MenuControls::GetSingleton();
        if (!controls) {
            spdlog::warn("death screen: no MenuControls; not installed");
            return;
        }
        fusionui::Register(g_overlay, {.name = "FusionHUDDeathScreen", .modal = false});
        inputhandlers::Register(&g_keys);
        fusionframework::task::Every(std::chrono::milliseconds(100), {}, Tick);
        spdlog::info("death screen: installed");
    }
}
