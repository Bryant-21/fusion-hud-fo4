#pragma once
// The Sleep / Wait menu's time maths: the engine passes whole hours only (SleepWaitMenu's `hours`), so a preset
// first moves the clock forward the odd minutes and then waits whole hours, landing exactly on its time.
#include "hud/UiText.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <string>
#include <string_view>

namespace fusionhud::sleepwait {
    inline constexpr int kMinHours = 1;
    inline constexpr int kMaxHours = 24;  // the stock movie's iMaxHours; the engine itself takes any count
    inline constexpr int kMaxDays = 30;   // past the game's longest timer, the 20 days before a cleared location resets
    inline constexpr int kTriggerStep = 5;  // the stock movie's LTrigger / RTrigger step

    // Hours of the day (0-24) from the climate's sunrise / sunset times; these defaults stand in where there is none.
    struct DayLight {
        float sunriseBegin = 5.0F, sunriseEnd = 7.0F, sunsetBegin = 17.0F, sunsetEnd = 19.0F;
    };

    inline float WrapHour(float hour) {
        const float wrapped = std::fmod(hour, 24.0F);
        return wrapped < 0 ? wrapped + 24.0F : wrapped;
    }

    // The wait from `now` to exactly `target`: whole hours plus `extra` (0-1 h) the clock moves forward first.
    // A target under an hour away is tomorrow's.
    struct Until {
        int hours = kMinHours;
        float extra = 0.0F;
    };
    inline Until UntilExactly(float now, float target) {
        float span = WrapHour(target - now);
        if (span < 1.0F) span += 24.0F;
        const int hours = std::min(static_cast<int>(span), kMaxHours);
        return {hours, std::clamp(span - static_cast<float>(hours), 0.0F, 1.0F)};
    }

    inline float Arrival(float now, float hours) { return WrapHour(now + std::fmod(hours, 24.0F)); }

    struct Date {
        int year = 287, month = 10, day = 23;  // GameYear counts from 2000

        void AddDays(int days) {
            constexpr std::array kDaysInMonth{31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};  // the game has no leap years
            day += days;
            for (int length; day > (length = kDaysInMonth[static_cast<std::size_t>(std::clamp(month, 1, 12) - 1)]);) {
                day -= length;
                if (++month > 12) month = 1, ++year;
            }
        }
    };

    // The day `hours` after the hour `now` of `date`, written as the menu's title writes it.
    inline std::string ArrivalDate(Date date, float now, float hours) {
        date.AddDays(static_cast<int>((static_cast<double>(now) + hours + 0.001 / 60) / 24));  // Clock's rounding, so both turn at midnight
        return std::format("{}.{:02}.2{}", date.month, date.day, date.year);
    }

    // The menu pauses a second before each hour. A wait of days shares out the pauses of a 24-hour one.
    inline float HourPause(int hours) { return std::min(1.0F, static_cast<float>(kMaxHours) / static_cast<float>(std::max(hours, 1))); }

    // The calendar adds up rounded steps, so a whole hour can read a hair short; the engine's own steps are whole minutes.
    inline float WholeMinutes(float hours) { return std::round(hours * 60.0F) / 60.0F; }

    // The hours to show as passed, never fewer than before. The engine passes each hour at once, in 15-minute steps a frame apart after `pause` more
    // seconds, so the coming hour is spread over that time. `passed` is the engine's own count, `delta` the frame's seconds.
    inline float ShownHours(float shown, float passed, float pause, float delta) {
        constexpr float kStepsPerHour = 4.0F;
        const float next = std::floor(passed) + 1.0F;
        const float left = pause + (next - passed) * kStepsPerHour * delta;
        if (left > 0.0F && shown < next) shown += (next - shown) * std::min(delta / left, 1.0F);
        return std::max(shown, passed);
    }

    inline float Daylight(float hour, const DayLight& light) {
        hour = WrapHour(hour);
        const auto ramp = [](float t, float from, float to) { return to > from ? std::clamp((t - from) / (to - from), 0.0F, 1.0F) : (t >= to ? 1.0F : 0.0F); };
        return hour < (light.sunriseEnd + light.sunsetBegin) / 2 ? ramp(hour, light.sunriseBegin, light.sunriseEnd)
                                                                 : 1.0F - ramp(hour, light.sunsetBegin, light.sunsetEnd);
    }

    enum class Preset { Dawn, Noon, Dusk, Midnight };
    inline constexpr std::array kPresets{Preset::Dawn, Preset::Noon, Preset::Dusk, Preset::Midnight};

    inline std::string PresetName(Preset preset) {
        switch (preset) {
        case Preset::Dawn: return fusionhud::i18n::Text("$FusionHUD_Dawn", "Dawn");
        case Preset::Noon: return fusionhud::i18n::Text("$FusionHUD_Noon", "Noon");
        case Preset::Dusk: return fusionhud::i18n::Text("$FusionHUD_Dusk", "Dusk");
        case Preset::Midnight: return fusionhud::i18n::Text("$FusionHUD_Midnight", "Midnight");
        }
        return {};
    }

    // Dawn and dusk sit on the whole hour nearest mid-transition, when the sky has visibly turned.
    inline float PresetHour(Preset preset, const DayLight& light) {
        switch (preset) {
        case Preset::Dawn: return std::round((light.sunriseBegin + light.sunriseEnd) / 2);
        case Preset::Noon: return 12.0F;
        case Preset::Dusk: return std::round((light.sunsetBegin + light.sunsetEnd) / 2);
        case Preset::Midnight: return 0.0F;
        }
        return 0.0F;
    }

    inline std::string Clock(float hour, bool twelveHour) {
        auto minutes = static_cast<int>(std::floor(WrapHour(hour) * 60.0F + 0.001F)) % (24 * 60);
        const int h = minutes / 60, m = minutes % 60;
        if (!twelveHour) return std::format("{}:{:02}", h, m);
        return std::format("{}:{:02} {}", h % 12 == 0 ? 12 : h % 12, m, h < 12 ? "AM" : "PM");
    }

    // Where the dial's day begins, in hours of the wait: a day's end is the dial's end, not the next day's start.
    inline float DialDay(float hours) { return 24.0F * std::max(std::ceil(hours / 24.0F) - 1.0F, 0.0F); }

    // The game's date string ("..., 9:41 PM") tells which clock it uses.
    inline bool TwelveHour(std::string_view gameDate) { return gameDate.find("AM") != std::string_view::npos || gameDate.find("PM") != std::string_view::npos; }

    // What the player is choosing. `preset` is the highlighted preset button (-1 none); stepping the hours clears it.
    struct Picker {
        int days = 0;
        int hours = kMinHours;  // 1-24, or 0-23 on top of a day
        float extra = 0.0F;  // a preset's odd minutes, in hours
        int preset = -1;

        int Total() const { return days * 24 + hours; }
        int MinHours() const { return days > 0 ? 0 : kMinHours; }
        int MaxHours() const { return days > 0 ? kMaxHours - 1 : kMaxHours; }

        // A preset keeps its time of day. Otherwise the least hours stay the least, so one press reaches a whole day.
        void StepDays(int delta, int maxDays) {
            const bool hadDays = days > 0;
            days = std::clamp(days + delta, 0, maxDays);
            if (!hadDays && days > 0 && (hours == kMaxHours || (preset < 0 && hours == kMinHours))) hours = 0;
            if (hadDays && days == 0 && hours == 0) hours = preset < 0 ? kMinHours : kMaxHours;
        }
        void Step(int delta) { Set(hours + delta); }
        void Set(int value) {
            hours = std::clamp(value, MinHours(), MaxHours());
            extra = 0.0F;
            preset = -1;
        }
        void Cycle(int direction, float now, const DayLight& light) {
            const int count = static_cast<int>(kPresets.size());
            const int next = preset < 0 ? (direction > 0 ? 0 : count - 1) : (preset + direction + count) % count;
            Pick(next, now, light);
        }
        void Pick(int index, float now, const DayLight& light) {
            const auto until = UntilExactly(now, PresetHour(kPresets[static_cast<std::size_t>(index)], light));
            hours = days > 0 ? until.hours % kMaxHours : until.hours;
            extra = until.extra;
            preset = index;
        }
    };
}
