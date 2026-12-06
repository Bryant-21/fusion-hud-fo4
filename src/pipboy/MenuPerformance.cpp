#include "pch.h"
#include "GameIDs.h"
#include "fusionframework/Hooks.h"
#include "pipboy/Parts.h"
#include "pipboy/core/MenuPerformanceRules.h"

#include <RE/P/PipboyDataManager.h>

// Equipping gear, perk value changes, Strength changes and difficulty changes make the Pip-Boy rebuild the
// item card or comparison info of every weapon or armor the player carries, even with the Pip-Boy closed, which
// hitches each weapon swap with a big inventory. Each section is rebuilt once when the Pip-Boy next opens instead.
namespace fusionhud::pipboy::menuperformance {
namespace {
using SectionFn = void (*)(RE::PipboyInventoryData*, std::uint32_t);
SectionFn originalItemCards{};
SectionFn originalComparison{};
core::DeferredSections deferred;

void RepopulateItemCardOnSection(RE::PipboyInventoryData* data, std::uint32_t section)
{
    if (!deferred.Defer(core::Rebuild::kItemCards, section)) originalItemCards(data, section);
}

void PopulateComparisonInfoForSection(RE::PipboyInventoryData* data, std::uint32_t section)
{
    if (!deferred.Defer(core::Rebuild::kComparison, section)) originalComparison(data, section);
}

class PipboyWatch final : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
public:
    RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
    {
        if (event.menuName != "PipboyMenu") return RE::BSEventNotifyControl::kContinue;
        if (!event.opening) {
            deferred.Close();
            return RE::BSEventNotifyControl::kContinue;
        }
        const auto pending = deferred.Open();
        auto* manager = RE::PipboyDataManager::GetSingleton();
        if (!manager || (pending.itemCards.empty() && pending.comparisons.empty())) return RE::BSEventNotifyControl::kContinue;
        auto& data = manager->inventoryData;
        data.LockDataGroup();
        for (const auto section : pending.itemCards) originalItemCards(&data, section);
        for (const auto section : pending.comparisons) originalComparison(&data, section);
        data.UnlockDataGroup();
        return RE::BSEventNotifyControl::kContinue;
    }
};
PipboyWatch watch;
}

void Install()
{
    auto* ui = RE::UI::GetSingleton();
    if (!ui || originalItemCards) return;
    // All-or-nothing: without the open-time replay below, a deferred card rebuild would never run.
    const std::array<fusionframework::hooks::Hook, 2> hooks{{
        {RE::ID::PipboyInventoryData::RepopulateItemCardOnSection, reinterpret_cast<void*>(&RepopulateItemCardOnSection), reinterpret_cast<void**>(&originalItemCards)},
        {ids::PipboyMenu::PopulateComparisonInfoForSection, reinterpret_cast<void*>(&PopulateComparisonInfoForSection), reinterpret_cast<void**>(&originalComparison)},
    }};
    if (!fusionframework::hooks::Install(hooks, "menu performance")) return;
    ui->RegisterSink<RE::MenuOpenCloseEvent>(&watch);
    spdlog::info("Pip-Boy: item card and comparison rebuilds wait for the Pip-Boy to open");
}
}
