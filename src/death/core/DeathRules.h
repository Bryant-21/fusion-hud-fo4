#pragma once
// Without a provider the screen is its title alone: the engine reloads the last save by itself, about a second after the
// screen has faded in, so there is nothing to act on and no countdown worth reading.
#include "hud/UiText.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>

namespace fusionhud::death {
    // The ragdoll plays a moment before the vanilla screen fades in; a provider times its own frame (death camera).
    inline constexpr float kVanillaDelay = 1.5F, kFadeSeconds = 0.75F;
    inline constexpr int kTitleOnly = -1;

    struct ProviderFrame {
        std::string provider, title, hint;
        std::uint32_t sequence{};
        int seconds{};
    };

    struct Screen {
        std::string provider, title, hint;
        std::uint32_t sequence{};  // 0: vanilla, nothing to act on
        int seconds{};             // > 0 counts down; 0 shows the hint and takes the action key; kTitleOnly
        float delay{};             // seconds before the fade-in starts
        bool operator==(const Screen&) const = default;
    };

    inline std::optional<Screen> Pick(const std::optional<ProviderFrame>& frame, bool playerDead) {
        if (frame && frame->sequence)
            return Screen{frame->provider, frame->title.empty() ? fusionhud::i18n::Text("$FusionHUD_RespawnTitle", "RESPAWN") : frame->title,
                          frame->hint.empty() ? fusionhud::i18n::Text("$FusionHUD_Respawn", "Respawn") : frame->hint, frame->sequence, std::max(0, frame->seconds), 0.0F};
        if (playerDead) return Screen{{}, fusionhud::i18n::Text("$FusionHUD_YouDied", "YOU DIED"), {}, 0, kTitleOnly, kVanillaDelay};
        return std::nullopt;
    }

    inline bool Actionable(const Screen& screen) { return screen.sequence != 0 && screen.seconds <= 0; }

    inline float Alpha(const Screen& screen, float shownFor) {
        return std::clamp((shownFor - screen.delay) / kFadeSeconds, 0.0F, 1.0F);
    }

    // A provider's countdown stepped down a second (Tales ticks a sound).
    inline bool Ticked(int before, int now) { return now > 0 && now < before; }
}
