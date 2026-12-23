#include "pch.h"
#include "hud/DeathTracker.h"
#include "core/DeathTrackerRules.h"
#include "fusionhud/DeathTracker.h"
#include "hud/Settings.h"
#include "hud/UiText.h"

#include "fusionframework/Api.h"
#include "fusionframework/Config.h"
#include "fusionframework/Paths.h"

#include <RE/B/BGSSaveLoadManager.h>
#include <RE/T/TESDeathEvent.h>

#include <format>
#include <mutex>

namespace fusionhud::deathtracker {
namespace {
std::mutex mutex;
std::optional<Tallies> tallies;  // read on first use
std::uint32_t character{};
bool showDeaths{}, showKnockdowns{};
// The engine sends a dying and a dead event for one death: the first counts, the rest wait for the player to live again.
bool counted{};
std::optional<fusionui::screens::hud::DeathTracker> rows;

std::filesystem::path File() { return fusionframework::paths::DataDir("FusionHUD") / "DeathTracker.json"; }

Tallies& Loaded()
{
    if (tallies) return *tallies;
    const auto path = File();
    const auto text = fusionframework::config::ReadFile(path);
    tallies = text ? Parse(*text) : Tallies{};
    if (!tallies) {
        // Kept for the player to look at; a fresh file starts beside it.
        std::error_code error;
        std::filesystem::rename(path, std::filesystem::path(path) += ".bad", error);
        spdlog::error("death tracker: {} is unreadable; moved aside ({})", fusionframework::config::Utf8(path), error ? error.message() : "ok");
        tallies = Tallies{};
    }
    return *tallies;
}

std::uint32_t CurrentCharacter()
{
    const auto* manager = RE::BGSSaveLoadManager::GetSingleton();
    return manager ? CharacterKey(manager->currentPlayerID) : 0;
}

// Under the mutex.
void Rebuild()
{
    if (!showDeaths && !showKnockdowns) {
        rows.reset();
        return;
    }
    const auto found = Loaded().find(character);
    const auto tally = found == Loaded().end() ? Tally{} : found->second;
    const auto row = [](std::string_view key, std::string_view english, std::uint32_t count) {
        return std::vformat(i18n::Text(key, english), std::make_format_args(count));
    };
    rows.emplace();
    if (showKnockdowns) rows->rows.push_back(row("$FusionHUD_DeathTrackerKnockdowns", "Knocked down: {}", tally.knockdowns));
    if (showDeaths) rows->rows.push_back(row("$FusionHUD_DeathTrackerDeaths", "Deaths: {}", tally.deaths));
}

void Add(std::uint32_t Tally::*field, const char* what)
{
    std::scoped_lock lock(mutex);
    character = CurrentCharacter();
    auto& tally = Loaded()[character];
    ++(tally.*field);
    spdlog::info("death tracker: {} for character {:08X}: {} deaths, {} knockdowns", what, character, tally.deaths, tally.knockdowns);
    // shortcut: before its first save a new character has no id yet, so its count stays in memory until a load.
    if (character && !fusionframework::config::WriteFile(File(), Serialize(*tallies)))
        spdlog::error("death tracker: could not write {}", fusionframework::config::Utf8(File()));
    Rebuild();
}

void Died() { Add(&Tally::deaths, "death"); }
void KnockedDown() { Add(&Tally::knockdowns, "knockdown"); }

class Deaths final : public RE::BSTEventSink<RE::TESDeathEvent> {
public:
    RE::BSEventNotifyControl ProcessEvent(const RE::TESDeathEvent& event, RE::BSTEventSource<RE::TESDeathEvent>*) override
    {
        const auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !event.actorDying || event.actorDying.get() != player) return RE::BSEventNotifyControl::kContinue;
        {
            std::scoped_lock lock(mutex);
            if (std::exchange(counted, true)) return RE::BSEventNotifyControl::kContinue;
        }
        Died();
        return RE::BSEventNotifyControl::kContinue;
    }
};
Deaths deaths;

constexpr FusionHud_DeathTrackerApi kApi{.size = sizeof(FusionHud_DeathTrackerApi), .died = Died, .knockedDown = KnockedDown};
}

void Publish() { fusionframework::api::Publish(kFusionHudDeathTrackerApi, &kApi); }

void Install()
{
    auto* source = RE::TESDeathEvent::GetEventSource();
    if (source) source->RegisterSink(&deaths);
    else spdlog::error("death tracker: no death event source; only reported deaths count");
}

void BeforeLoad()
{
    std::scoped_lock lock(mutex);
    counted = false;
}

void Sync()
{
    const auto ini = settings::Effective();
    const bool deathsOn = ini->GetBool("DeathTracker", "bDeaths", false), knockdownsOn = ini->GetBool("DeathTracker", "bKnockdowns", false);
    fusionui::screens::hud::SetDeathTrackerElement(FUSIONUI_HudElements(), deathsOn || knockdownsOn);
    const auto* player = RE::PlayerCharacter::GetSingleton();
    // Actor::IsDead(false) holds from the dying state on, so a death's two events never straddle this.
    const bool alive = player && !player->IsDead(false);
    std::scoped_lock lock(mutex);
    if (alive) counted = false;
    const auto now = CurrentCharacter();
    if (now == character && deathsOn == showDeaths && knockdownsOn == showKnockdowns && (rows || !(deathsOn || knockdownsOn))) return;
    character = now;
    showDeaths = deathsOn;
    showKnockdowns = knockdownsOn;
    Rebuild();
}

std::optional<fusionui::screens::hud::DeathTracker> Shown()
{
    std::scoped_lock lock(mutex);
    return rows;
}
}
