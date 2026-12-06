#include "pch.h"
#include "hud/Style.h"
#include "hud/Pull.h"
#include "hud/Settings.h"
#include "fusionui/screens/Style.h"
#include "fusionframework/PipboyModels.h"
#include "fusionframework/WorldStyle.h"

#include <atomic>
#include <chrono>

namespace fusionhud::style {
    namespace {
        std::atomic<fusionui::modern::theme::Family> family{fusionui::modern::theme::Family::Fallout4};
        std::atomic<bool> minimal{};
        std::atomic<bool> london{};
        std::atomic<fusionui::fo76::theme::ColorScheme> scheme{fusionui::fo76::theme::ColorScheme::Hud};
        std::atomic<ImU32> highlight{};
        std::atomic<bool> starfield{};

        void Refresh() {
            using Clock = std::chrono::steady_clock;
            static std::atomic<Clock::rep> nextRead{};
            const auto now = Clock::now().time_since_epoch().count();
            if (now < nextRead.load()) return;
            nextRead = (Clock::now() + std::chrono::seconds(1)).time_since_epoch().count();
            const auto setting = settings::Load().GetString("General", "sStyle", "auto");
            const bool followsPipboy = setting == "auto" && settings::Load().GetBool("General", "bStyleFollowsPipboy", true);
            const std::string pipboyStyle = followsPipboy ? fusionframework::pipboy::FittedModel().style : std::string{};
            const auto worldStyle = setting == "auto" ? fusionframework::world::Style() : std::string_view{};
            const std::string name{ResolveStyleName(setting, followsPipboy, pipboyStyle, pull::Style(), worldStyle)};
            minimal = name == "fo76minimal";
            london = name == "london";
            family =fusionui::screens::GameFamily(minimal ? "fo76" : name);
            const auto colorScheme = settings::Load().GetString("General", "sColorScheme", "hud");
            scheme = ParseColorScheme(colorScheme);
            starfield = StarfieldScheme(colorScheme);
            highlight = ParseHighlight(settings::Load().GetString("General", "sHighlightColor", "auto"));
        }
    }

    fusionui::modern::theme::Family Family() {
        Refresh();
        return family.load();
    }

    bool Minimal() {
        Refresh();
        return minimal.load();
    }

    bool London() {
        Refresh();
        return london.load();
    }

    fusionui::fo76::theme::ColorScheme Scheme(fusionui::modern::theme::Family drawn) {
        Refresh();
        return drawn == fusionui::modern::theme::Family::Fallout76 ? scheme.load() : fusionui::fo76::theme::ColorScheme::Hud;
    }

    bool Starfield() {
        Refresh();
        return starfield.load();
    }

    ImU32 Highlight() {
        Refresh();
        return highlight.load();
    }
}
