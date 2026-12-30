#include "pch.h"
#include "hud/HudLayoutMenu.h"
#include "hud/Client.h"
#include "hud/ClockWidget.h"
#include "hud/DeathTracker.h"
#include "hud/SettingsMenu.h"
#include "fusionui/Common.h"
#include "fusionui/Icons.h"
#include "fusionui/Tasks.h"
#include "fusionui/fo4/Style.h"
#include "fusionhud/HudLayoutEditor.h"

#include <atomic>
#include <string_view>

namespace fusionhud::hudlayoutmenu {
namespace {
// Only one modal holds focus, so `next` opens once `closing` (whose Close is deferred) has let go; up to ~2 s of frames.
// fusionui::Open reports success even when the host refused, so IsOpen is the check.
void OpenWhenClosed(fusionui::Client& closing, fusionui::Client& next, std::string_view what, int frames = 120)
{
    fusionui::QueueGameTask([&closing, &next, what, frames] {
        if (fusionui::IsOpen(closing) && frames > 0) return OpenWhenClosed(closing, next, what, frames - 1);
        if (fusionui::Open(next) && fusionui::IsOpen(next)) spdlog::info("HUD layout editor: {}", what);
        else spdlog::warn("HUD layout editor: {} failed, another window holds focus", what);
    });
}

class Menu final : public fusionhud::Client {
public:
    void OnContextCreated(const fusionui::FrameContext& context) override
    {
        fusionui::fo4::InitContext();
        fusionui::icons::Load(context.d3d);
    }

    void OnFocusChanged(bool focused) override
    {
        if (focused) closing_ = false;
    }

    void Draw(const fusionui::FrameContext& context) override
    {
        fusionui::icons::Load(context.d3d);
        fusionui::screens::hud::Palette palette;
        palette.hud = fusionui::fo76::theme::Hud(fusionui::fo76::theme::Ink);  // HUD-colour elements in the scheme's cream
        palette = fusionui::screens::hud::Recolored(palette, fusionui::colorblind::Current());
        if (closing_ || editor_.Draw(palette) == fusionui::screens::hudlayout::Editor::Result::Editing) return;
        closing_ = true;
        fusionui::Close(*this);
        OpenWhenClosed(*this, settingsmenu::Page(), "closed, back to settings");
    }

private:
    fusionui::screens::hudlayout::Editor editor_;
    std::atomic<bool> closing_{};
};
Menu menu;
}

void Register() { fusionui::Register(menu, {.name = "FusionHUDLayout", .modal = true, .pausesGame = true}); }

void Open()
{
    clockwidget::Sync();  // turned on a moment ago with the game paused, it is listed already
    deathtracker::Sync();
    fusionui::Close(settingsmenu::Page());
    OpenWhenClosed(settingsmenu::Page(), menu, "opened");
}

bool Editing() { return fusionui::IsOpen(menu); }
}
