#include "pch.h"
#include "pipboy/Pipboy.h"
#include "fusionui/Keybindings.h"
#include "hud/Settings.h"
#include "hud/UiText.h"
#include "pipboy/Parts.h"
#include "pipboy/core/Keys.h"
#include "pipboy/core/NewItemTracker.h"

#include <RE/B/BSResourceNiBinaryStream.h>

#include <algorithm>
#include <array>
#include <utility>

namespace fusionhud::pipboy {
namespace {
void RegisterKeys()
{
    fusionui::keys::Register("FusionHUD", "Fusion HUD", [] {
        const auto ini = settings::Effective();
        std::vector<fusionui::keys::Binding> bindings;
        if (const auto key = fusionui::keys::FromVirtualKey(static_cast<unsigned>(keys::ParseKey(ini->GetString("QuickBoy", "sViewKey", "122,0")))))
            bindings.push_back({"quickBoyViewKey", fusionhud::i18n::Text("$FusionHUD_OptSwitchPipBoyView", "Switch Pip-Boy View"), "", key, 0, false, {"Pip-Boy"}, "press",
                               fusionhud::i18n::Text("$FusionHUD_KeyQuickBoyViewWhen", "Quick-Boy enabled; Pip-Boy has focus.")});
        if (ini->GetBool("QuickBoy", "bPadSwitchesView", true))
            bindings.push_back({"pipboyPad", fusionhud::i18n::Text("$FusionHUD_KeySwitchPipBoyView", "Switch Pip-Boy view"), "", fusionui::keys::FromGamepadMask(0x20), 0, false, {"Pip-Boy"}, "release",
                               fusionhud::i18n::Text("$FusionHUD_KeyPipBoyPadWhen", "Quick-Boy enabled and ready.")});
        if (ini->GetBool("ReadTracking", "bEnabled", true)) {
            const auto when = fusionhud::i18n::Text("$FusionHUD_KeyReadTrackingWhen", "Read Tracking on; a note, holotape or book selected in the Pip-Boy list.");
            const auto add = [&](const char* id, std::string label, const char* key, const char* fallback) {
                const auto chord = keys::ParseChord(ini->GetString("ReadTracking", key, fallback));
                if (const auto code = fusionui::keys::FromVirtualKey(static_cast<unsigned>(chord.vk)))
                    bindings.push_back({id, std::move(label), "", code, chord.modifiers, true, {"Pip-Boy"}, "press", when});
            };
            add("readToggleKey", fusionhud::i18n::Text("$FusionHUD_OptReadUnreadKey", "Read / Unread Key"), "sToggleKey", "78,0");
            add("readMarkKey", fusionhud::i18n::Text("$FusionHUD_OptPinKey", "Pin Key"), "sMarkKey", "78,1");
        }
        return bindings;
    });
}
}

void Load() { newitems::RegisterSerialization(); }

void Install()
{
    const auto ini = settings::Effective();
    hotkeys::Install();
    readmarks::Install();
    quickboy::InstallScreenColor();
    quickboy::Install();
    RegisterKeys();
    menuperformance::Install();
    healpreview::Install();
    mapareas::Install();
    const bool tabsOn = ini->GetBool("PipboyTabs", "bEnabled", true);
    // Providers observe the rows (pipboyRow) with the tabs off too.
    itemclass::Install(tabsOn);
    if (tabsOn || ini->GetBool("ItemLists", "bEnabled", true)) tabs::Install(tabsOn, ini->GetBool("PipboyTabs", "bQuestTabs", true));
    if (!tabsOn) {
        spdlog::info("Pip-Boy tabs: off in FusionHUD.toml");
        return;
    }
    itemtabs::Install();
    effecticons::Install();
    newitems::Install(static_cast<int>(ini->GetInt("PipboyTabs", "iNewItemCount", core::kDefaultNewItemCount)));
    providertabs::Install();
}

void BeforeLoad()
{
    hotkeys::Reset();
    quickboy::BeforeLoad();
    itemtabs::BeforeLoad();
    newitems::BeforeLoad();
}

void WarnIfFilesMissing()
{
    // Pip-Boy movies and the Quick-Boy screen ship in "FusionHUD - Main.ba2", which the game only opens with FusionHUD.esl
    // active; without them the DLL still loads but Quick-Boy and the tabs silently stay off.
    static bool checked{};
    if (std::exchange(checked, true)) return;
    auto* data = RE::TESDataHandler::GetSingleton();
    const auto* plugin = data ? data->LookupModByName("FusionHUD.esl") : nullptr;
    const bool pluginInactive = data && (!plugin || plugin->compileIndex == 0xFF);
    bool filesMissing{};
    if (pluginInactive) spdlog::error("install: FusionHUD.esl is not active; Pip-Boy movies and Quick-Boy are unavailable");
    else {
        constexpr std::array files{"Interface/Fusion/PipboyTabs.swf", "Interface/Fusion/PipboyHotkeys.swf",
                                   "Interface/Fusion/QuickBoyHost.swf", "Meshes/Fusion/QuickBoyScreen.nif"};
        for (const auto* file : files) {
            if (RE::BSResourceNiBinaryStream(file)) continue;
            spdlog::error("install: {} is missing; reinstall Fusion HUD with FusionHUD - Main.ba2", file);
            filesMissing = true;
        }
    }
    if (!pluginInactive && !filesMissing) return;
    const auto text = pluginInactive
        ? fusionhud::i18n::Text("$FusionHUD_PluginInactive", "Fusion HUD: enable FusionHUD.esl in your load order for Quick-Boy and the Pip-Boy tabs.")
        : fusionhud::i18n::Text("$FusionHUD_MissingPipboyFiles", "Fusion HUD: Pip-Boy files are missing; Quick-Boy is off. Reinstall Fusion HUD.");
    RE::SendHUDMessage::ShowHUDMessage(text.c_str(), nullptr, false, true);
}

void AfterLoad()
{
    WarnIfFilesMissing();
    hotkeys::Reset();
}

std::uint32_t NewItems(std::uint32_t* out, std::uint32_t capacity)
{
    if (!out || !newitems::Armed()) return 0;
    const auto recent = newitems::Recent();
    const auto count = static_cast<std::uint32_t>(std::min<std::size_t>(recent.size(), capacity));
    std::copy_n(recent.begin(), count, out);
    return count;
}
}
