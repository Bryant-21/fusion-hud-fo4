#include "pch.h"
#include "hud/ClockWidget.h"
#include "core/ClockRules.h"
#include "hud/Settings.h"

#include <atomic>

namespace fusionhud::clockwidget {
namespace {
std::atomic<bool> enabled{};
std::atomic<clock::Parts> parts{};
}

void Sync()
{
    using fusionui::screens::hud::ClockCorner;
    const auto ini = settings::Effective();
    parts = clock::Parts{.weekday = ini->GetBool("Clock", "bWeekday", true),
                         .date = ini->GetBool("Clock", "bDate", true),
                         .time = ini->GetBool("Clock", "bTime", true),
                         .twentyFourHours = ini->GetString("Clock", "sTimeFormat", "12") == "24"};
    enabled = ini->GetBool("Clock", "bEnabled", false);
    const bool left = ini->GetString("Clock", "sCorner", "right") == "left";
    fusionui::screens::hud::SetClockCorner(FUSIONUI_HudElements(), !enabled ? ClockCorner::Off : left ? ClockCorner::Left : ClockCorner::Right);
}

std::shared_ptr<const fusionui::screens::hud::Clock> Now()
{
    if (!enabled) return nullptr;
    const auto* calendar = RE::Calendar::GetSingleton();
    if (!calendar || !calendar->gameYear || !calendar->gameMonth || !calendar->gameDay || !calendar->gameHour || !calendar->gameDaysPassed) return nullptr;
    const auto now = clock::Read(calendar->gameYear->value, calendar->gameMonth->value, calendar->gameDay->value, calendar->gameHour->value,
                                 calendar->gameDaysPassed->value);
    static std::pair<clock::Moment, clock::Parts> written;
    static std::shared_ptr<const fusionui::screens::hud::Clock> texts;
    if (const std::pair wanted{now, parts.load()}; !texts || written != wanted) {
        written = wanted;
        texts = std::make_shared<const fusionui::screens::hud::Clock>(clock::Texts(now, wanted.second));
    }
    return texts;
}
}
