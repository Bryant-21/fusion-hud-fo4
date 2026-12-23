#include "pch.h"
#include "hud/Keybinds.h"
#include "fusionui/Keybindings.h"
#include "hud/Settings.h"
#include "hud/UiText.h"
#include "pipboy/core/Keys.h"

#include <array>
#include <format>

namespace fusionhud::keybinds {
    namespace {
        namespace keys = fusionui::keys;
        using i18n::Text;

        int HeldModifiers() {
            const auto held = [](int vk) { return (::GetAsyncKeyState(vk) & 0x8000) != 0; };
            return (held(VK_SHIFT) ? 1 : 0) | (held(VK_CONTROL) ? 2 : 0) | (held(VK_MENU) ? 4 : 0);
        }

        int EventCode(const RE::ButtonEvent& event) {
            const auto code = static_cast<int>(event.idCode);
            if (event.device == RE::INPUT_DEVICE::kKeyboard) return code;
            if (event.device == RE::INPUT_DEVICE::kMouse) return code >= 0 && code <= 7 ? 256 + code : 0;
            if (event.device == RE::INPUT_DEVICE::kGamepad) return keys::FromGamepadMask(static_cast<unsigned>(code));
            return 0;
        }

        bool Matches(std::pair<int, int> hotkey, int code, int held) {
            const auto [key, modifiers] = hotkey;
            return key && code == key && (key >= 256 || !modifiers || modifiers == held);
        }

    }

    std::pair<int, int> CarriedKey(const char* section, const char* key, const char* fallback) {
        const auto chord = pipboy::keys::CarriedChord(settings::Effective()->GetString(section, key, fallback), fallback);
        return {chord.vk, chord.modifiers};
    }

    bool Is(const RE::ButtonEvent& event, const char* id) {
        const auto code = EventCode(event);
        if (!code) return false;
        const auto held = HeldModifiers();
        return Matches(keys::CurrentHotkey(kProvider, id), code, held) || Matches(keys::CurrentHotkey(kProvider, PadId(id).c_str()), code, held);
    }

    bool Pressed(const RE::ButtonEvent& event, const char* id) { return event.QJustPressed() && Is(event, id); }

    void RegisterAll() {
        static bool registered{};
        if (std::exchange(registered, true)) return;
        const std::vector<std::string> pipboy{"Pip-Boy"}, inspect{"Inspect"}, workbench{"Workbench"};

        const auto [heal, healMods] = CarriedKey("Heal", "sKey", "72,0");
        Add({"healKey", Text("$FusionHUD_OptHealKey", "Heal Key"), heal, healMods, FUSIONUI_PAD_DPAD_RIGHT, {"Gameplay"},
             Text("$FusionHUD_KeyHealWhen", "Heal Hotkey on; in gameplay. Uses your best healing item.")});
        Add({"waitKey", Text("$FusionHUD_OptWaitKey", "Wait Key"), 0, 0, kNoPad, {"Gameplay"},
             Text("$FusionHUD_KeyWaitWhen", "In gameplay. Opens the game's Wait menu without a chair.")});
        Add({"lockItemKey", Text("$FusionHUD_KeyLockItem", "Lock / Unlock Item"), 'L', 0, FUSIONUI_PAD_RS, {"Pip-Boy", "Inspect", "Containers", "Barter"},
             Text("$FusionHUD_KeyLockItemWhen", "Item Locks on; one of your items selected in the Pip-Boy, Inspect or a trade.")});
        const auto [view, viewMods] = CarriedKey("QuickBoy", "sViewKey", "122,0");
        Add({"quickBoyViewKey", Text("$FusionHUD_OptSwitchPipBoyView", "Switch Pip-Boy View"), view, viewMods, FUSIONUI_PAD_BACK, pipboy,
             Text("$FusionHUD_KeyQuickBoyViewWhen", "Quick-Boy enabled; Pip-Boy has focus.")});
        const auto readWhen = Text("$FusionHUD_KeyReadTrackingWhen", "Read Tracking on; a note, holotape or book selected in the Pip-Boy list.");
        const auto [read, readMods] = CarriedKey("ReadTracking", "sToggleKey", "78,0");
        Add({"readToggleKey", Text("$FusionHUD_OptReadUnreadKey", "Read / Unread Key"), read, readMods, kNoPad, pipboy, readWhen});
        const auto [mark, markMods] = CarriedKey("ReadTracking", "sMarkKey", "78,1");
        Add({"readMarkKey", Text("$FusionHUD_OptPinKey", "Pin Key"), mark, markMods, kNoPad, pipboy, readWhen});
        Add({"pipboyNextSortKey", Text("$FusionHUD_KeyNextSort", "Next Sort"), 'Q', 0, kNoPad, pipboy,
             Text("$FusionHUD_KeyNextSortWhen", "The Pip-Boy's item list.")});
        Add({"listSearchKey", Text("$FusionHUD_Search", "Search"), 'F', 2, FUSIONUI_PAD_LS, {"Pip-Boy", "Workbench", "Containers", "Barter"},
             Text("$FusionHUD_KeySearchWhen", "A list with a search box. The controller button searches a workbench's list.")});
        Add({"pipboyNextColumnsKey", Text("$FusionHUD_NextColumns", "Next Columns"), VK_NEXT, 0, kNoPad, pipboy,
             Text("$FusionHUD_KeyNextColumnsWhen", "The Pip-Boy's item list shows more columns than fit.")});
        Add({"skillsPerksKey", Text("$FusionHUD_SkillsPerks", "Skills & Perks"), 'K', 0, kNoPad, pipboy,
             Text("$FusionHUD_KeySkillsPerksWhen", "The Pip-Boy's STAT page, with Legends of the Wasteland. A controller gets a hint button.")});
        Add({"scrapItemsKey", Text("$FusionHUD_KeyScrapItems", "Scrap Items"), 'Z', 0, FUSIONUI_PAD_BACK, workbench,
             Text("$FusionHUD_KeyScrapItemsWhen", "[Workbench] bScrapItems on; a weapons or armor bench's item list. Switches it to your junk and back.")});
        Add({"scrapAllJunkKey", Text("$FusionHUD_KeyScrapAllJunk", "Scrap All Junk"), 'T', 0, FUSIONUI_PAD_Y, workbench,
             Text("$FusionHUD_KeyScrapAllJunkWhen", "[Workbench] bScrapItems on; a bench's junk list (Scrap Items).")});
        Add({"workbenchCraftableKey", Text("$FusionHUD_KeyCraftableOnly", "Craftable Only"), 'Q', 0, FUSIONUI_PAD_BACK, workbench,
             Text("$FusionHUD_KeyCraftableOnlyWhen", "A workbench's mod list.")});
        Add({"renameItemKey", Text("$FusionHUD_KeyRenameItem", "Rename Item"), 'V', 0, FUSIONUI_PAD_Y, inspect,
             Text("$FusionHUD_KeyRenameItemWhen", "Rename in Inspect on; inspecting a weapon or armor in the Pip-Boy.")});
        const auto [history, historyMods] = CarriedKey("Dialogue", "sHistoryKey", "72,0");
        Add({"dialogueHistoryKey", Text("$FusionHUD_OptHistoryKey", "History Key"), history, historyMods, FUSIONUI_PAD_RS, {"Dialogue"},
             Text("$FusionHUD_KeyHistoryWhen", "Dialogue History on; in a conversation.")});
        static constexpr std::array kPicks{"dialoguePick1", "dialoguePick2", "dialoguePick3", "dialoguePick4", "dialoguePick5",
                                           "dialoguePick6", "dialoguePick7", "dialoguePick8", "dialoguePick9"};
        const auto pickLabel = Text("$FusionHUD_KeyDialogueOption", "Dialogue Option");
        const auto pickWhen = Text("$FusionHUD_KeyDialoguePickWhen", "The dialogue list; picks that numbered option.");
        for (int i = 0; i < 9; ++i) {
            Add({kPicks[static_cast<std::size_t>(i)], std::format("{} {}", pickLabel, i + 1), '1' + i, 0, kNoPad, {"Dialogue"}, pickWhen});
        }
        Add({"respawnKey", Text("$FusionHUD_KeyRespawn", "Respawn"), VK_SPACE, 0, FUSIONUI_PAD_A, {"Death"},
             Text("$FusionHUD_KeyRespawnWhen", "The death screen. Activate and Enter respawn too.")});
        const std::vector<std::string> looks{"Looks"};
        const auto looksWhen = Text("$FusionHUD_KeyLooksWhen", "The looks menu.");
        Add({"looksRandomizeKey", Text("$FusionHUD_LooksRandomize", "Randomize"), 'R', 0, FUSIONUI_PAD_X, looks,
             Text("$FusionHUD_KeyLooksRandomizeWhen", "The looks menu. Hold Shift (LT on a controller) to randomize everything.")});
        Add({"looksUndoKey", Text("$FusionHUD_LooksUndo", "Undo"), 'T', 0, FUSIONUI_PAD_Y, looks, looksWhen});
        Add({"looksDoneKey", Text("$FusionHUD_LooksConfirm", "Done"), VK_SPACE, 0, FUSIONUI_PAD_BACK, looks, looksWhen});
        Add({"looksChangeSexKey", Text("$FusionHUD_KeyLooksChangeSex", "Change Sex"), 'F', 0, FUSIONUI_PAD_RS, looks, looksWhen});
        Add({"looksFilterKey", Text("$FusionHUD_LooksFilter", "Filter"), VK_OEM_2, 0, FUSIONUI_PAD_LS, looks,
             Text("$FusionHUD_KeyLooksFilterWhen", "The looks menu, a list with a filter. The Search key works too.")});
        Add({"looksDeletePresetKey", Text("$FusionHUD_KeyLooksDeletePreset", "Delete Preset"), VK_DELETE, 0, FUSIONUI_PAD_LT, looks,
             Text("$FusionHUD_KeyLooksPresetWhen", "The looks menu, a saved preset selected.")});
        Add({"looksBackKey", Text("$FusionHUD_Back", "Back"), VK_ESCAPE, 0, FUSIONUI_PAD_B, looks, looksWhen});
        Add({"looksPrevTabKey", Text("$FusionHUD_KeyServicePrevTab", "Previous Tab"), 'Q', 0, FUSIONUI_PAD_LB, looks, looksWhen});
        Add({"looksNextTabKey", Text("$FusionHUD_KeyServiceNextTab", "Next Tab"), 'E', 0, FUSIONUI_PAD_RB, looks, looksWhen});
        Add({"terminalHolotapeKey", Text("$FusionHUD_KeyPlayHolotape", "Play Holotape"), 'R', 0, FUSIONUI_PAD_X, {"Terminal"},
             Text("$FusionHUD_KeyTerminalWhen", "A terminal with a holotape in it.")});
        Add({"makeLegendaryKey", Text("$FusionHUD_MakeLegendary", "Make Legendary"), 'R', 0, FUSIONUI_PAD_X, {"Perk Tree"},
             Text("$FusionHUD_KeyMakeLegendaryWhen", "A skill's perk tree that can be made legendary.")});
        RegisterWorkshopKeys();
        RegisterTradeKeys();
        RegisterMenuKeys();
    }
}
