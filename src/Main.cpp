#include "pch.h"

#include "book/BookMenu.h"
#include "death/DeathScreen.h"
#include "dialogue/DialogueMenu.h"
#include "dialogue/Journal.h"
#include "exchange/Exchange.h"
#include "repair/Repair.h"
#include "fusionframework/Log.h"
#include "fusionui/FusionUI.h"
#include "fusionframework/Require.h"
#include "fusionui/screens/Layout.h"
#include "fusionframework/Translations.h"
#include "hud/ButtonBar.h"
#include "hud/DeathTracker.h"
#include "hud/HintKeys.h"
#include "hud/Keybinds.h"
#include "hud/EngineSettings.h"
#include "hud/CompassRelations.h"
#include "hud/PowerArmorHud.h"
#include "hud/Currency.h"
#include "hud/AidUse.h"
#include "hud/HealHotkey.h"
#include "hud/HudLayoutMenu.h"
#include "hud/ItemIcons.h"
#include "hud/LeoStars.h"
#include "hud/MarkerHooks.h"
#include "hud/Pickups.h"
#include "hud/Settings.h"
#include "hud/SettingsMenu.h"
#include "hud/StatusHud.h"
#include "hud/UiText.h"
#include "favorites/Favorites.h"
#include "fnvui/FnvUi.h"
#include "inspect/GameCursor.h"
#include "inspect/Inspect.h"
#include "inspect/WorkbenchQuantity.h"
#include "inspect/Rename.h"
#include "lists/CorpseHighlight.h"
#include "lists/FusionIcons.h"
#include "lists/IconLibraries.h"
#include "lists/ItemSorter.h"
#include "lists/Lists.h"
#include "loading/LoadScreen.h"
#include "lockterm/LockTerm.h"
#include "looks/Body.h"
#include "looks/BodyMorphs.h"
#include "looks/LooksMenu.h"
#include "looks/OverlayScript.h"
#include "special/SpecialMenu.h"
#include "vats/Vats.h"
#include "menus/Menus.h"
#include "messagebox/MessageBoxMenu.h"
#include "perks/PerkChartMenu.h"
#include "reputation/Reputation.h"
#include "legends/Skills.h"
#include "minigames/Minigames.h"
#include "skyrim/Progression.h"
#include "oblivion/Progression.h"
#include "starfield/Background.h"
#include "pipboy/Pipboy.h"
#include "sleepwait/SleepWaitMenu.h"
#include "sleepwait/WaitKey.h"
#include "transfer/Transfer.h"
#include "workshop/Modify.h"
#include "workshop/Placement.h"
#include "workshop/SendSettler.h"
#include "workshop/Workshop.h"

static_assert(COMMONLIB_RUNTIMECOUNT == 3);
extern "C" F4SE::PluginVersionData F4SEPlugin_Version;

namespace {
    bool dllsReady{};

    // New Game sends no kPreLoadGame, so it runs these itself; the last character's HUD and menu state would carry over.
    void BeforeLoad() {
        fusionhud::statushud::BeforeLoad();
        fusionhud::pickups::Clear();
        fusionhud::currency::BeforeLoad();
        fusionhud::pipboy::BeforeLoad();
        fusionhud::favorites::BeforeLoad();
        fusionhud::lists::BeforeLoad();
        fusionhud::exchange::BeforeLoad();
        fusionhud::repair::BeforeLoad();
        fusionhud::heal::BeforeLoad();
        fusionhud::workshop::modify::BeforeLoad();
        fusionhud::deathtracker::BeforeLoad();
    }

    void OnMessage(F4SE::MessagingInterface::Message* msg) {
        if (!msg) return;
        switch (msg->type) {
        case F4SE::MessagingInterface::kPostLoad:
            // MOD SETTINGS opens from the title menu, which runs ~20 s before kGameDataReady.
            fusionhud::settingsmenu::Register();
            fusionhud::dialogue::journal::RegisterPage();
            fusionhud::workshop::placement::InstallChecks();
            break;
        case F4SE::MessagingInterface::kGameDataReady:
            fusionframework::translations::Load("FusionHUD");
            fusionhud::keybinds::RegisterAll();
            if (fusionhud::settings::HintsOnly())
                spdlog::warn("Fusion HUD is in HINTS-ONLY mode ([General] sElements = \"hints\"): the HUD style, status bars, compass, "
                             "crosshair, quick loot, favorites wheel, Quick-Boy view, Pip-Boy tabs, menus and all other Fusion HUD "
                             "elements are OFF; only the Pip-Boy hotkey hint bar runs. To turn them back on set sElements = \"on\" "
                             "in FusionHUD.toml, or FUSION SETTINGS > Hud > Fusion HUD Elements > On.");
            else if (fusionhud::settings::Elements() == fusionhud::config::Elements::Hud)
                spdlog::info("Fusion HUD is in HUD-ONLY mode ([General] sElements = \"hud\"): menus and the Pip-Boy are the game's own");
            else if (fusionhud::settings::Elements() == fusionhud::config::Elements::Off)
                spdlog::warn("Fusion HUD is OFF ([General] sElements = \"off\"): it draws nothing and every menu, the HUD and the "
                             "Pip-Boy (its hotkey hint bar included) are the game's own. To turn it back on set sElements = \"on\" "
                             "in FusionHUD.toml, or FUSION SETTINGS > Hud > Fusion HUD Elements > On.");
            fusionhud::enginesettings::ApplyPipboyEffects();
            fusionhud::itemicons::Load();
            fusionhud::itemsorter::Load();
            fusionhud::iconlibraries::Load();
            fusionhud::fusionicons::Load();
            fusionhud::buttonbar::Install();
            fusionhud::hintkeys::InstallAcceptKey();
            fusionhud::statushud::Install();
            fusionhud::currency::Install();
            fusionhud::pickups::Install();
            fusionhud::leostars::Install();
            fusionhud::markers::Install();
            fusionhud::compass::Install();
            fusionhud::hudlayoutmenu::Register();
            fusionhud::pipboy::Install();
            fusionhud::lists::Install();
            fusionhud::inspect::Install();
            fusionhud::inspect::rename::Install();
            fusionhud::heal::Install();
            fusionhud::aiduse::Install();
            fusionhud::powerarmorhud::Install();
            fusionhud::sleepwait::Install();
            fusionhud::sleepwait::InstallWaitKey();
            fusionhud::looks::Install();
            fusionhud::special::Install();
            fusionhud::lockterm::InstallLockpicking();
            fusionhud::lockterm::InstallTerminal();
            fusionhud::vats::InstallVats();
            fusionhud::vats::InstallScope();
            fusionhud::perks::Install();
            fusionhud::messagebox::Install();
            fusionhud::messagebox::InstallExamineConfirm();
            fusionhud::messagebox::InstallMultiActivate();
            fusionhud::inspect::InstallWorkbenchList();
            fusionhud::inspect::InstallWorkbenchScrap();
            fusionhud::inspect::quantity::Install();
            fusionhud::inspect::InstallWorkbenchHighlight();
            fusionhud::inspect::InstallArmorPreview();
            fusionhud::favorites::Install();
            fusionhud::dialogue::Install();
            fusionhud::book::Install();
            fusionhud::transfer::Install();
            fusionhud::exchange::Install();
            fusionhud::repair::Install();
            fusionhud::workshop::Install();
            fusionhud::sendsettler::Install();
            fusionhud::death::Install();
            fusionhud::deathtracker::Install();
            fusionhud::loading::Install();
            fusionhud::menus::Install();
            fusionhud::reputation::Install();
            fusionhud::legends::skills::Install();
            fusionhud::minigames::Install();
            fusionhud::skyrim::Install();
            fusionhud::oblivion::Install();
            fusionhud::starfield::Install();
            fusionhud::fnvui::Install();
            fusionhud::inspect::cursor::Install();
            break;
        case F4SE::MessagingInterface::kPreLoadGame:
            BeforeLoad();
            break;
        case F4SE::MessagingInterface::kPostLoadGame:
        case F4SE::MessagingInterface::kNewGame:
            if (msg->type == F4SE::MessagingInterface::kNewGame) BeforeLoad();
            if (msg->type == F4SE::MessagingInterface::kNewGame || msg->data) {
                fusionhud::statushud::AfterLoad();
                fusionhud::currency::AfterLoad();
            }
            fusionhud::enginesettings::AfterLoad();
            fusionhud::pipboy::AfterLoad();
            fusionhud::favorites::AfterLoad();
            fusionhud::corpses::highlight::AfterLoad();
            fusionhud::heal::AfterLoad();
            fusionhud::looks::body::AfterLoad();
            fusionhud::looks::body::morphs::AfterLoad();
            fusionhud::legends::skills::AfterLoad();
            fusionhud::skyrim::AfterLoad();
            fusionhud::oblivion::AfterLoad();
            break;
        case F4SE::MessagingInterface::kPreSaveGame:
            fusionhud::corpses::highlight::BeforeSave();
            fusionhud::workshop::modify::BeforeSave();
            break;
        case F4SE::MessagingInterface::kPostSaveGame:
            fusionhud::corpses::highlight::AfterSave();
            break;
        default:
            break;
        }
    }
}

namespace fusionhud {
    bool DllsReady() { return dllsReady; }
}

// Old-gen (1.10.163) loader path: the pre-NG F4SE never reads F4SEPlugin_Version, only this Query export.
F4SE_EXPORT bool F4SEAPI F4SEPlugin_Query(const F4SE::QueryInterface* a_f4se, F4SE::PluginInfo* a_info) {
    if (!a_f4se || !a_info) return false;
    if (a_f4se->RuntimeVersion() != F4SE::RUNTIME_1_10_163) return false;
    a_info->infoVersion = F4SE::PluginInfo::kVersion;
    a_info->name = "FusionHUD";
    a_info->version = F4SEPlugin_Version.pluginVersion;
    return true;
}

F4SE_PLUGIN_LOAD(const F4SE::LoadInterface* a_f4se) {
    F4SE::InitInfo info{};
    info.log = false;
    F4SE::Init(a_f4se, info);
    fusionframework::log::Init("FusionHUD");
    spdlog::info("FusionHUD loaded");
    if (!fusionframework::require::Check("Fusion HUD", {fusionui::screens::kRequire}).empty())
        return true;
    dllsReady = true;
    fusionhud::deathtracker::Publish();
    fusionhud::i18n::textSource = &fusionframework::translations::Text;
    fusionhud::pipboy::Load();
    fusionhud::menus::InstallEarly();
    if (const auto* papyrus = F4SE::GetPapyrusInterface(); !papyrus || !papyrus->Register(&fusionhud::looks::body::morphs::RegisterScript))
        spdlog::error("looks menu: could not register script functions");
    fusionhud::looks::overlayscript::Register();
    fusionhud::statushud::RegisterScript();
    if (auto* msg = F4SE::GetMessagingInterface()) {
        if (!msg->RegisterListener(OnMessage)) spdlog::error("RegisterListener failed");
    } else {
        spdlog::error("no MessagingInterface");
    }
    return true;
}
