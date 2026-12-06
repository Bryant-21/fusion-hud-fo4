#pragma once
#include "core/OpenerRules.h"
#include "hud/Style.h"
#include "fusionui/FusionUI.h"
#include "fusionui/fo4/Hud.h"
#include "styles/starfield/Palette.h"

namespace fusionhud {
    class Client : public fusionui::Client {
    protected:
        virtual fusionui::modern::theme::Family Family() const { return style::Family(); }

    private:
        bool PrepareAppearance() override {
            namespace theme = fusionui::modern::theme;
            const auto family = Family();
            fusionui::fo4::hud::layout::SetFo76Minimal(style::Minimal());
            fusionui::gamestyle::SetLondonType(style::London());
            fusionui::fo76::theme::SetScheme(style::Scheme(family));
            fusionui::fo76::theme::SetHighlight(style::Highlight());
            fusionui::styles::starfield::SetScheme(style::Starfield());
            if (style::Starfield()) fusionui::common::SetHudColor(fusionui::styles::starfield::kWhite);
            theme::SetAppearanceClient("FusionHUD", {.family = theme::Family::Fallout4});
            auto appearance = theme::CurrentAppearance();
            if (appearance.family != family) {
                appearance.family = family;
                theme::SetAppearance(appearance, false);
            }
            return true;
        }
    };

    // Off the main thread fusionui::Open only queues the request and IsOpen turns true a frame or two later.
    struct Opener : opener::Retry {
        using State = opener::State;

        State Step(fusionui::Client& client) {
            return Retry::Step(fusionui::IsOpen(client), [&] { return fusionui::Open(client); });
        }
    };
}
