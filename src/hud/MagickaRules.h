#pragma once
#include "fusionhud/Abi.h"
#include "hud/Providers.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fusionhud::magickarules {
    enum class Setting { Auto, On, Off };
    inline Setting ParseSetting(std::string_view text) {
        return text == "on" ? Setting::On : text == "off" ? Setting::Off : Setting::Auto;
    }

    inline FUSIONHUD_Magicka Merge(const std::vector<providers::Entry>& entries) {
        static const std::vector<providers::Field> fields{
            FUSIONHUD_FIELD(FUSIONHUD_Magicka, FUSIONHUD_MAGICKA_ENABLED, enabled),
            FUSIONHUD_FIELD(FUSIONHUD_Magicka, FUSIONHUD_MAGICKA_VALUES, current),
            FUSIONHUD_FIELD(FUSIONHUD_Magicka, FUSIONHUD_MAGICKA_VALUES, maximum),
            FUSIONHUD_FIELD(FUSIONHUD_Magicka, FUSIONHUD_MAGICKA_ACTOR_VALUE, actorValue),
            FUSIONHUD_FIELD(FUSIONHUD_Magicka, FUSIONHUD_MAGICKA_STATE, state),
            FUSIONHUD_FIELD(FUSIONHUD_Magicka, FUSIONHUD_MAGICKA_FLASH, flash),
            FUSIONHUD_FIELD(FUSIONHUD_Magicka, FUSIONHUD_MAGICKA_LABEL, label),
            FUSIONHUD_FIELD(FUSIONHUD_Magicka, FUSIONHUD_MAGICKA_COLOR, color)};
        return providers::Merge<FUSIONHUD_Magicka>(entries, fields, [](const FUSIONHUD_Provider& p, FUSIONHUD_Magicka& out) {
            if (!p.magicka) return false;
            p.magicka(p.user, &out);
            return true;
        });
    }

    inline bool Enabled(Setting setting, const FUSIONHUD_Magicka& merged) {
        if (setting != Setting::Auto) return setting == Setting::On;
        return (merged.set & FUSIONHUD_MAGICKA_ENABLED) && merged.enabled;
    }

    struct Reading {
        float current, maximum;
    };
    inline std::optional<Reading> ReadingOf(const FUSIONHUD_Magicka& merged, std::optional<Reading> actor) {
        std::optional<Reading> reading;
        if (merged.set & FUSIONHUD_MAGICKA_VALUES) reading = Reading{merged.current, merged.maximum};
        else if (merged.set & FUSIONHUD_MAGICKA_ACTOR_VALUE) reading = actor;
        if (!reading || !std::isfinite(reading->current) || !std::isfinite(reading->maximum) || reading->maximum <= 0) return std::nullopt;
        return reading;
    }
    inline float Fill(Reading reading) { return std::clamp(reading.current / reading.maximum, 0.0F, 1.0F); }
    inline std::string ValueText(Reading reading) { return std::to_string(std::lround(std::max(reading.current, 0.0F))); }

    inline std::string ReadoutText(const char* label, Reading reading) {
        return std::string(label && *label ? label : "MP") + "  " + ValueText(reading) + "/" + std::to_string(std::lround(reading.maximum));
    }

    inline constexpr float kFullHold = 2.0F, kFadeOut = 0.5F, kFadeIn = 0.2F, kFlashSeconds = 1.0F, kFlashBlinks = 4, kPulseHz = 1.5F;

    class Presenter {
    public:
        void Advance(float fill, std::uint32_t flash, bool warning, float delta) {
            delta = std::max(delta, 0.0F);
            if (seenFlash_ && *seenFlash_ != flash) flashAge_ = 0;
            else if (flashAge_ >= 0 && (flashAge_ += delta) > kFlashSeconds) flashAge_ = -1;
            seenFlash_ = flash;
            pulseAge_ = warning ? pulseAge_ + delta : 0;
            fullFor_ = fill >= 1 && !warning && flashAge_ < 0 ? fullFor_ + delta : 0;
            if (fullFor_ > kFullHold) alpha_ = std::max(alpha_ - delta / kFadeOut, 0.0F);
            else alpha_ = std::min(alpha_ + delta / kFadeIn, 1.0F);
        }
        float Alpha() const { return alpha_; }
        std::optional<float> FlashOpacity() const {
            if (flashAge_ < 0) return std::nullopt;
            return 0.5F + 0.5F * std::cos(flashAge_ / kFlashSeconds * kFlashBlinks * 2 * std::numbers::pi_v<float>);
        }
        float Pulse() const { return 0.5F + 0.5F * std::cos(pulseAge_ * kPulseHz * 2 * std::numbers::pi_v<float>); }

    private:
        std::optional<std::uint32_t> seenFlash_;
        float flashAge_ = -1, pulseAge_ = 0, fullFor_ = 0, alpha_ = 1;
    };
}
