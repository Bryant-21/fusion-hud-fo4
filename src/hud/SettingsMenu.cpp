#include "pch.h"
#include "hud/SettingsMenu.h"
#include "hud/EngineSettings.h"
#include "hud/HudLayoutMenu.h"
#include "hud/ItemTint.h"
#include "hud/Settings.h"
#include "hud/SettingsView.h"
#include "hud/Style.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Settings.h"
#include "fusionui/fo4/MenuRefs.h"
#include "fusionui/modern/Theme.h"

namespace fusionhud::settingsmenu {
    namespace {
        const settingsview::Host& GameHost() {
            static const settingsview::Host host{
                .load = [] { return settings::Load(); },
                .update = [](const std::function<void(fusionframework::config::Document&)>& edit) { settings::Update(edit); },
                .colorSets = [] { return itemtint::ColorSetNames(); },
                // The editor would open hidden under the pause menu (MOD SETTINGS stays over it after an alt-tab).
                .layoutBlocked = [] { return fusionui::fo4::menurefs::IsOpen<RE::MainMenu>() || fusionui::fo4::menurefs::IsOpen<RE::PauseMenu>(); },
                .openLayout = [] { hudlayoutmenu::Open(); },
                .engineRow = [](std::string_view label) { return enginesettings::RowFor(label); },
                // The render thread draws this page; engine settings belong to the game thread.
                .engineApply = [](const enginesettings::Choice& choice) {
                    F4SE::GetTaskInterface()->AddTask([choice] { enginesettings::Apply(choice); });
                },
                .engineColor = [](const enginesettings::ColorTarget& target) { return enginesettings::Color(target); },
                .hudColorIgnored = [] { return style::Starfield() || style::Scheme(style::Family()) == fusionui::fo76::theme::ColorScheme::Fo76; },
            };
            return host;
        }

        class Page final : public fusionui::Client {
        public:
            void DrawSettingsNavigation(const fusionui::FrameContext&) override { view_.DrawNavigation(); }
            void Draw(const fusionui::FrameContext&) override {
                if (const auto jump = fusionui::TakeSettingsJump(*this)) view_.OpenSearchTarget(jump->page);
                // The MOD SETTINGS header box filters this page. Only a change is passed on, so a result or page
                // the view opens (which clears its query) is not filtered again on the next frame.
                if (const auto query = fusionui::SettingsSearch(); query != header_) {
                    header_ = query;
                    view_.SetQuery(query);
                }
                view_.Draw(GameHost());
            }

        private:
            settingsview::View view_;
            std::string header_;
        };
        Page page;
    }

    void Register() {
        fusionui::Register(page, {.name = "FusionHUDSettings", .settings = true, .settingsLabel = "HUD",
                                  .settingsIcon = fusionui::modern::icon::Hud, .settingsCategory = "Fusion",
                                  .settingsReset = [] { settings::Reset(); }});
        const auto index = settingsview::SettingsIndex();
        fusionui::SetSettingsIndex(page, index);
    }

    fusionui::Client& Page() { return page; }
}
