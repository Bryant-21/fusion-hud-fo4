#pragma once
// The clock widget's texts, from the game's own date globals.
#include "fusionhud/HudExtras.h"
#include "hud/UiText.h"

#include <algorithm>
#include <array>
#include <format>
#include <string>

namespace fusionhud::clock {
    struct Parts {
        bool weekday = true, date = true, time = true, twentyFourHours = false;
        bool operator==(const Parts&) const = default;
    };

    struct Moment {
        int year = 0, month = 1, day = 1;
        int weekday = 0;  // 0 is Sunday
        int minute = 0;   // of the day
        bool operator==(const Moment&) const = default;
    };

    // GameMonth counts from 1 and GameYear from 2000: a new game's 10 and 287 are October 2287. The weekday is the one
    // the game's schedules and GetDayOfWeek go by, so a new game starts on a Monday.
    inline Moment Read(float year, float month, float day, float hour, float daysPassed) {
        return {.year = 2000 + static_cast<int>(year),
                .month = std::clamp(static_cast<int>(month), 1, 12),
                .day = static_cast<int>(day),
                .weekday = std::max(static_cast<int>(daysPassed), 0) % 7,
                .minute = std::clamp(static_cast<int>(hour * 60), 0, 24 * 60 - 1)};
    }

    inline std::string Weekday(int weekday) {
        using i18n::Text;
        switch (weekday) {
        case 0: return Text("$FusionHUD_ClockSunday", "Sunday");
        case 1: return Text("$FusionHUD_ClockMonday", "Monday");
        case 2: return Text("$FusionHUD_ClockTuesday", "Tuesday");
        case 3: return Text("$FusionHUD_ClockWednesday", "Wednesday");
        case 4: return Text("$FusionHUD_ClockThursday", "Thursday");
        case 5: return Text("$FusionHUD_ClockFriday", "Friday");
        default: return Text("$FusionHUD_ClockSaturday", "Saturday");
        }
    }

    // In the form it takes after a day ("23 октября").
    inline std::string Month(int month) {
        using i18n::Text;
        switch (month) {
        case 1: return Text("$FusionHUD_ClockJanuary", "January");
        case 2: return Text("$FusionHUD_ClockFebruary", "February");
        case 3: return Text("$FusionHUD_ClockMarch", "March");
        case 4: return Text("$FusionHUD_ClockApril", "April");
        case 5: return Text("$FusionHUD_ClockMay", "May");
        case 6: return Text("$FusionHUD_ClockJune", "June");
        case 7: return Text("$FusionHUD_ClockJuly", "July");
        case 8: return Text("$FusionHUD_ClockAugust", "August");
        case 9: return Text("$FusionHUD_ClockSeptember", "September");
        case 10: return Text("$FusionHUD_ClockOctober", "October");
        case 11: return Text("$FusionHUD_ClockNovember", "November");
        default: return Text("$FusionHUD_ClockDecember", "December");
        }
    }

    inline std::string Time(int minute, bool twentyFourHours) {
        const int hour = minute / 60;
        if (twentyFourHours) return std::format("{:02}:{:02}", hour, minute % 60);
        return std::format("{}:{:02} {}", (hour + 11) % 12 + 1, minute % 60, hour < 12 ? "AM" : "PM");
    }

    inline std::string Date(const Moment& now) {
        const auto month = Month(now.month);
        // {0} day, {1} month, {2} year: each language puts them in its own order.
        return std::vformat(i18n::Text("$FusionHUD_ClockDate", "{1} {0}, {2}"), std::make_format_args(now.day, month, now.year));
    }

    inline fusionui::screens::hud::Clock Texts(const Moment& now, const Parts& parts) {
        fusionui::screens::hud::Clock clock;
        if (parts.time) clock.time = Time(now.minute, parts.twentyFourHours);
        if (parts.weekday) clock.date = Weekday(now.weekday);
        if (parts.date) {
            const auto date = Date(now);
            clock.date = parts.weekday ? std::vformat(i18n::Text("$FusionHUD_ClockWeekdayAndDate", "{0}, {1}"), std::make_format_args(clock.date, date)) : date;
        }
        return clock;
    }
}
