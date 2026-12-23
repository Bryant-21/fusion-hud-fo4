#pragma once
#include <algorithm>
#include <cmath>
#include <format>
#include <string>
#include <string_view>

// The body temperature, outside temperature and wind speed readouts, and who shows the needs mods' meters. Values
// arrive as Nuclear Winter keeps them, temperatures in °F and wind in mph, from it, a script or a provider.
namespace fusionhud::readouts {
    // Papyrus has no NaN to send, so a temperature below absolute zero means "none".
    inline constexpr float kAbsoluteZeroF = -459.67F;
    inline bool TemperatureShown(float fahrenheit) { return fahrenheit >= kAbsoluteZeroF; }  // false for NaN
    inline bool WindShown(float mph) { return mph >= 0; }

    // [Status] sHygieneMeter, sBodyTemperature, sOutsideTemperature, sWindSpeed: auto|on|off. Needs mods draw their own
    // widgets through HUDFramework, so auto steps aside while it is installed.
    enum class Show { Auto, On, Off };
    inline Show ParseShow(std::string_view text) { return text == "on" ? Show::On : text == "off" ? Show::Off : Show::Auto; }
    inline bool Shown(Show mode, bool hudFramework) { return mode == Show::On || (mode == Show::Auto && !hudFramework); }

    // Body temperature keeps a tenth: Nuclear Winter's stages sit a degree or two apart. Outside temperature does not.
    inline std::string Temperature(float fahrenheit, bool celsius, bool tenths) {
        const float value = celsius ? (fahrenheit - 32) / 1.8F : fahrenheit;
        const char unit = celsius ? 'C' : 'F';
        if (tenths) return std::format("{:.1f}\xC2\xB0{}", std::round(value * 10) / 10 + 0.0F, unit);
        return std::format("{}\xC2\xB0{}", std::lround(value), unit);
    }
    inline std::string Wind(float mph, bool kmh, std::string_view unit) {
        return std::format("{} {}", std::lround(kmh ? mph * 1.609344F : mph), unit);
    }

    // The contextual HUD's 0..1 for a body temperature: full from 98.7 °F, where Nuclear Winter counts the player warm,
    // empty at 84.5 °F, where severe hypothermia starts.
    inline float Warmth(float fahrenheit) {
        return TemperatureShown(fahrenheit) ? std::clamp((fahrenheit - 84.5F) / (98.7F - 84.5F), 0.0F, 1.0F) : -1.0F;
    }
}
