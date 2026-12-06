#pragma once
// Without a provider the screen counts down to the engine's own reload of the last save (fPlayerDeathReloadTime). The
// engine reloads by itself, so the vanilla screen has no action.
#include "hud/UiText.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>

namespace fusionhud::death {
    // The ragdoll plays a moment before the vanilla screen fades in; a provider times its own frame (death camera).
    inline constexpr float kVanillaDelay = 1.5F, kFadeSeconds = 0.75F;

    struct ProviderFrame {
        std::string provider, title, hint;
        std::uint32_t sequence{};
        int seconds{};
    };

    struct Screen {
        std::string provider, title, hint;
        std::uint32_t sequence{};  // 0: vanilla, nothing to act on
        int seconds{};             // > 0 counts down; 0 shows the hint and takes the action key
        float delay{};             // seconds before the fade-in starts
        bool operator==(const Screen&) const = default;
    };

    // Whole seconds left to the engine's reload; never 0, which would show an action the vanilla screen lacks.
    inline int VanillaSeconds(float deadFor, float reloadTime) {
        return std::max(1, static_cast<int>(std::ceil(reloadTime - deadFor)));
    }

    inline std::optional<Screen> Pick(const std::optional<ProviderFrame>& frame, bool playerDead, float deadFor, float reloadTime) {
        if (frame && frame->sequence)
            return Screen{frame->provider, frame->title.empty() ? fusionhud::i18n::Text("$FusionHUD_RespawnTitle", "RESPAWN") : frame->title,
                          frame->hint.empty() ? fusionhud::i18n::Text("$FusionHUD_Respawn", "Respawn") : frame->hint, frame->sequence, std::max(0, frame->seconds), 0.0F};
        if (playerDead) return Screen{{}, fusionhud::i18n::Text("$FusionHUD_YouDied", "YOU DIED"), {}, 0, VanillaSeconds(deadFor, reloadTime), kVanillaDelay};
        return std::nullopt;
    }

    inline bool Actionable(const Screen& screen) { return screen.sequence != 0 && screen.seconds <= 0; }

    inline float Alpha(const Screen& screen, float shownFor) {
        return std::clamp((shownFor - screen.delay) / kFadeSeconds, 0.0F, 1.0F);
    }

    // A provider's countdown stepped down a second (Tales ticks a sound).
    inline bool Ticked(int before, int now) { return now > 0 && now < before; }
}
