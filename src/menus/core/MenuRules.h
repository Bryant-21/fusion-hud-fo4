#pragma once
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fusionhud::menus {
    struct MovieState {
        bool listFound{};         // MainPanel_mc.List_mc.entryList is where vanilla keeps it
        std::string_view state;   // MainMenu.currentState
        bool panelVisible{};      // MainPanel_mc.visible: false on the splash screen and while a mod's panel replaces it
        bool focusInPanel{};      // stage.focus is empty or inside MainPanel_mc: a mod's sub-panel (MCM) takes the focus
        std::string_view returnState;  // ConfirmPanel_mc.returnType: the page a confirmation was asked from
        bool helpListVisible{};   // HelpPanel_mc.HelpList_mc.visible: MCM borrows HELP_STATE for its own page without showing the stock list
    };

    constexpr bool Confirming(std::string_view state) { return state.ends_with("_CONFIRM_STATE"); }

    // Credits are not a page: the stock opens CreditsMenu over the main list (see CreditsText).
    enum class Page { None, Main, SaveLoad, Characters, SettingsCategories, SettingsOptions, Controls, Help, InstalledContent, AddOns };

    constexpr std::string_view StockPanel(Page page) {
        switch (page) {
        case Page::Main: return "MainPanel_mc";
        case Page::SaveLoad: return "SaveLoadHolder_mc";
        case Page::Characters: return "CharacterSelectList_mc";
        case Page::SettingsCategories: return "SettingsPanel_mc";
        case Page::SettingsOptions: return "OptionsPanel_mc";
        case Page::Controls: return "ControlsPanel_mc";
        case Page::Help: return "HelpPanel_mc";
        case Page::InstalledContent: return "InstalledContentPanel_mc";
        case Page::AddOns: return "DLCPanel_mc";
        case Page::None: break;
        }
        return {};
    }
    // Includes the settings pages' version line (F4SE appends its own version to it).
    inline constexpr std::array<const char*, 17> kHiddenStock{
        "ButtonHintBar_mc",
        "MainPanel_mc",     "BackgroundAndBrackets_mc", "SaveLoadHolder_mc", "CharacterSelectList_mc", "SettingsPanel_mc",
        "OptionsPanel_mc",  "ControlsPanel_mc",         "ConfirmPanel_mc",   "VersionText_tf",         "HelpPanel_mc",
        "BackgroundAndBracketsHelpTopic_mc", "InstalledContentPanel_mc", "BackgroundAndBracketsInstalledContentTopic_mc",
        "DLCPanel_mc",      "DLCImageLoader",           "RemapPrompt_mc"};
    constexpr Page PageOf(const MovieState& s) {
        if (!s.listFound) return Page::None;
        if (s.state == "MAIN_STATE") return s.panelVisible && s.focusInPanel ? Page::Main : Page::None;
        if (s.state == "SAVE_LOAD_STATE" || s.state == "SAVE_LOAD_CONFIRM_STATE" || s.state == "DELETE_SAVE_CONFIRM_STATE")
            return Page::SaveLoad;
        if (s.state == "SETTINGS_CATEGORY_STATE") return Page::SettingsCategories;
        if (s.state == "OPTIONS_LISTS_STATE") return Page::SettingsOptions;
        if (s.state == "INPUT_MAPPING_STATE") return Page::Controls;
        if (s.state == "HELP_STATE") return s.helpListVisible ? Page::Help : Page::None;
        if (s.state == "INSTALLED_CONTENT_STATE") return Page::InstalledContent;
        if (s.state == "DLC_STATE") return Page::AddOns;
        // Load's first step when the saves belong to several characters (and Pause > Load > SELECT CHARACTER).
        if (s.state == "CHARACTER_SELECT_STATE") return Page::Characters;
        // Continue, new game and quit are asked over the main list (the focus moves off it); reset to defaults over the
        // settings or controls page it came from.
        if (s.state == "CONTINUE_CONFIRM_STATE" || s.state == "NEW_CONFIRM_STATE" || s.state == "QUIT_CONFIRM_STATE")
            return s.panelVisible ? Page::Main : Page::None;
        if (s.state == "DEFAULT_SETTINGS_CONFIRM_STATE")
            return s.returnState == "OPTIONS_LISTS_STATE" ? Page::SettingsOptions : s.returnState == "INPUT_MAPPING_STATE" ? Page::Controls : Page::None;
        return Page::None;
    }

    // FO4 SettingsOptionItem.movieType: 0 slider, 1 stepper, 2 checkbox.
    enum class OptionKind { Slider, Stepper, Toggle, Unknown };
    constexpr OptionKind OptionKindOf(int movieType) {
        return movieType == 0 ? OptionKind::Slider : movieType == 1 ? OptionKind::Stepper : movieType == 2 ? OptionKind::Toggle : OptionKind::Unknown;
    }

    // A Scaleform number of any type. StartMenuBase::SendGameplayOptions sends the difficulty row's value as a UInt and
    // AS3 int properties (TextField.scrollV) arrive as Int, so reading only Number showed them as 0.
    template <class Value>
    double NumberOf(const Value& value) {
        if (value.IsInt()) return value.GetInt();
        if (value.IsUInt()) return value.GetUInt();
        return value.IsNumber() ? value.GetNumber() : 0.0;
    }

    // The Display page's HUD Color R / G / B sliders (their untranslated text): greyed out while [General] sColorScheme
    // "fo76" ignores the HUD colour.
    constexpr bool HudColorOption(std::string_view text) { return text == "$HUDColorR" || text == "$HUDColorG" || text == "$HUDColorB"; }

    // FO4 SaveLoadListEntry: playTime is "d.h.m.d.h.m" (play time, then time since the save); the list shows the first
    // three, dropping a zero day, as vanilla does. Anything else shows vanilla's placeholder.
    inline std::string PlayTimeText(std::string_view playTime) {
        std::vector<std::string_view> parts;
        for (std::size_t start = 0;;) {
            const auto dot = playTime.find('.', start);
            parts.push_back(playTime.substr(start, dot == std::string_view::npos ? std::string_view::npos : dot - start));
            if (dot == std::string_view::npos) break;
            start = dot + 1;
        }
        if (parts.size() != 6) return "-d -h -m";
        std::string text;
        if (!parts[0].starts_with('0')) text.append(parts[0]).append(" ");
        return text.append(parts[1]).append(" ").append(parts[2]);
    }

    // StartSaveLoadListLoading pushes every save row empty; UpdateSaveLoadListLoading fills them in order, three rows
    // at a time.
    template <class Row, class Read>
    std::size_t FillSaveRows(std::vector<Row>& rows, std::size_t filled, std::size_t count, bool restart, const Row& blank, Read&& read) {
        if (restart) rows.assign(count, blank), filled = 0;
        for (; filled < count; ++filled) {
            auto row = read(filled);
            if (!row) break;
            rows[filled] = *std::move(row);
        }
        return filled;
    }

    // Where a stock save row sits in BGSSaveLoadManager::saveGameList (oldest first; the rows run newest first), as
    // UISaveLoadManager::DeleteSave and PrepSaveGameScreenshot map it. Row 0 of a save page is [NEW SAVE].
    constexpr std::optional<std::size_t> SaveListIndex(int row, std::size_t saves, bool saving) {
        const int save = saving ? row - 1 : row;
        if (save < 0 || static_cast<std::size_t>(save) >= saves) return std::nullopt;
        return saves - static_cast<std::size_t>(save) - 1;
    }

    // Waits for the selection to rest on a save before reading its picture, as vanilla's screenshot timer does. Keyed by
    // the save's file, because deleting a row puts the next save under an unchanged selectedIndex. `save` is emptied when
    // the page is left, so coming back to the same save reads it again.
    struct SaveShotWait {
        std::optional<std::string> save;
        bool pending{};
        std::chrono::steady_clock::time_point since;
        bool Ready(std::string_view selected, std::chrono::steady_clock::time_point now) {
            if (save != selected) save = selected, pending = true, since = now;
            if (!pending || now - since <= std::chrono::milliseconds(150)) return false;
            pending = false;
            return true;
        }
    };

    // MainMenu.as entry indices: HELP 7, SETTINGS 8, CREW 9, QUIT 10, platform HELP 11 are the title menu's small rows.
    // fusionui::pause::AddEntry rows (MOD SETTINGS) carry this index; on the title menu they sit with SETTINGS.
    constexpr int kAddedRowIndex = -210077;
    constexpr bool SmallTitleRow(int index) { return (index >= 7 && index <= 11) || index == kAddedRowIndex; }
    // The rows that start or load a game: CONTINUE 0, NEW 1, LOAD 4 (MainMenu.as *_INDEX).
    constexpr bool StartsGame(int index) { return index == 0 || index == 1 || index == 4; }
    // A main list entry's disabled / waitingForLoad flags. While fusionframework::busy has a task (F4FS compiling
    // shaders) the rows that start a game wait as the stock $AUDIO row does: MainMenu.as onMainListItemPress refuses a
    // disabled entry, whichever key, click or native press reached it.
    struct RowFlags {
        bool disabled{}, waiting{};
        constexpr bool operator==(const RowFlags&) const = default;
    };
    // DLC (MainMenu.as DLC_INDEX) waits for the game data too: backing out of its page (MainMenu::Call ReturnFromDLC) looks the
    // DLC masters up in TESDataHandler, which is null on the title menu before kGameDataReady, and crashed there.
    constexpr bool WaitsForData(int index) { return index == 5; }
    constexpr RowFlags GatedRow(int index, RowFlags stock, bool busy, bool loading = false) {
        return (busy && StartsGame(index)) || (loading && WaitsForData(index)) ? RowFlags{true, true} : stock;
    }
    constexpr std::string_view TitleImage(int index) {
        switch (index) {
        case 0: return "mainmenu.face.continue";
        case 1: return "mainmenu.face.new";
        case 4: return "mainmenu.face.load";
        case 5:
        case 12: return "mainmenu.face.shop";
        case 6: return "mainmenu.face.creations";
        case 8:
        case kAddedRowIndex: return "mainmenu.face.settings";
        case 9: return "mainmenu.face.crew";
        case 10: return "mainmenu.face.quit";
        case 14: return "mainmenu.face.installed";
        default: return "mainmenu.face.other";
        }
    }
    // The provider art label (FUSIONHUD_MenuArt::label) of a TitleImage icon key: the ABI's names, not the face's.
    constexpr std::string_view ArtLabel(std::string_view iconKey) {
        if (!iconKey.starts_with("mainmenu.face.")) return {};
        if (iconKey == "mainmenu.face.new" || iconKey == "mainmenu.face.load") return "character";
        if (iconKey == "mainmenu.face.shop") return "store";
        if (iconKey == "mainmenu.face.creations") return "friends";
        if (iconKey == "mainmenu.face.installed") return "challenges";
        return "play";
    }

    // A provider's media file: a relative path under Data with the given extension (case-insensitive), no drive, no
    // parent step. Either slash.
    inline bool ValidDataPath(std::string_view path, std::string_view extension) {
        if (path.size() <= extension.size() || path.front() == '/' || path.front() == '\\' ||
            path.find(':') != std::string_view::npos || path.find("..") != std::string_view::npos)
            return false;
        return std::ranges::equal(path.substr(path.size() - extension.size()), extension,
                                  [](char a, char b) { return (a | 0x20) == (b | 0x20); });
    }

    // sMainMenuMusic's form, as the stock default "\Data\Music\Special\MUS_MainTheme.xwm".
    inline std::string MusicSetting(std::string_view dataPath) {
        std::string value = "\\Data\\";
        value.append(dataPath);
        std::ranges::replace(value, '/', '\\');
        return value;
    }

    // uMainMenuMusicAttnmB (hundredths of a dB) for a 0..1 volume on top of the stock attenuation.
    inline std::uint32_t MusicAttenuation(std::uint32_t stock, float volume) {
        return stock + static_cast<std::uint32_t>(-2000.0 * std::log10(std::clamp(volume, 0.01F, 1.0F)));
    }

    struct Cell {
        float u0{}, v0{}, u1{1}, v1{1};
    };
    inline Cell SheetCell(int frames, int columns, float fps, bool loop, float seconds) {
        frames = std::max(1, frames), columns = std::clamp(columns, 1, frames);
        const int played = static_cast<int>(std::max(0.0F, seconds) * fps);
        const int frame = loop ? played % frames : std::min(played, frames - 1);
        const int rows = (frames + columns - 1) / columns;
        const float u = 1.0F / static_cast<float>(columns), v = 1.0F / static_cast<float>(rows);
        const float u0 = static_cast<float>(frame % columns) * u, v0 = static_cast<float>(frame / columns) * v;
        return {u0, v0, u0 + u, v0 + v};
    }

    // CreditsMenu scrolls the lines of Interface\Credits.txt (CreditsStrings, markup included) past a window. The native
    // roll lays out the same lines in its own units and follows the stock position, so a wheel scroll, the stock speed
    // and the stock end all carry over.
    inline std::string CreditsLine(std::string_view raw) {
        constexpr std::array<std::pair<std::string_view, char>, 5> entities{
            {{"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''}}};
        std::string text;
        for (std::size_t i = 0; i < raw.size(); ++i) {
            if (raw[i] == '<') {
                const auto close = raw.find('>', i);
                if (close == std::string_view::npos) break;
                i = close;
                continue;
            }
            if (raw[i] == '&') {
                const auto entity = std::ranges::find_if(entities, [&](const auto& e) { return raw.substr(i).starts_with(e.first); });
                if (entity != entities.end()) {
                    text += entity->second;
                    i += entity->first.size() - 1;
                    continue;
                }
            }
            text += raw[i];
        }
        const auto first = text.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) return {};
        return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
    }

    inline bool CreditsHeading(std::string_view line) {
        bool letters = false;
        for (const char c : line) {
            if (c >= 'a' && c <= 'z') return false;
            letters = letters || (c >= 'A' && c <= 'Z');
        }
        return letters;
    }

    // The lines in roll units: 1 is a text line, a blank line is half of one, and the first line (the stock draws the game
    // logo there) is four. `starts` holds each line's top, then the roll's total height, so it has one more entry.
    struct CreditsText {
        std::vector<std::string> lines;
        std::vector<float> starts{0.0F};
        float Weight(std::size_t index) const { return starts[index + 1] - starts[index]; }
    };
    inline CreditsText MakeCreditsText(std::span<const std::string> raw) {
        CreditsText text;
        for (const auto& line : raw) {
            text.lines.push_back(CreditsLine(line));
            const float weight = text.lines.size() == 1 ? 4.0F : text.lines.back().empty() ? 0.5F : 1.0F;
            text.starts.push_back(text.starts.back() + weight);
        }
        return text;
    }

    // Where the stock roll is, as a line index with a fraction: `last` is the newest line the stock has laid out, at
    // stage y `lastTop` and `lastHeight` tall, and `bottom` is where the stock window starts. The fraction keeps growing
    // as the roll moves, and past the last line it goes on until the stock closes the menu.
    inline double CreditsIndex(int last, double lastTop, double lastHeight, double bottom) {
        return last + (bottom - lastTop) / std::max(lastHeight, 1.0);
    }

    // Past the last line the last line's weight goes on.
    inline float CreditsHeightAt(const CreditsText& text, double at) {
        if (text.lines.empty() || at <= 0) return 0.0F;
        const auto count = static_cast<double>(text.lines.size());
        if (at >= count) return text.starts.back() + static_cast<float>(at - count) * text.Weight(text.lines.size() - 1);
        const auto index = static_cast<std::size_t>(at);
        return text.starts[index] + static_cast<float>(at - static_cast<double>(index)) * text.Weight(index);
    }

    inline std::size_t CreditsFirstShown(const CreditsText& text, float top) {
        const auto after = std::ranges::upper_bound(text.starts, top);
        return after == text.starts.begin() ? 0 : static_cast<std::size_t>(after - text.starts.begin()) - 1;
    }

    // Where a FO4 save's screenshot sits in its .fos file. The file opens with "FO4_SAVEGAME", a u32 header size and the
    // header: version, save number, player name, level, location, play time, race (u16-length strings), sex (u16), two
    // experience floats, the file time (u64) and the screenshot's width and height. The screenshot follows the header:
    // RGBA from version 11, RGB before.
    struct SaveShot {
        std::uint32_t width{}, height{}, bytesPerPixel{};
        std::size_t offset{};
    };
    inline std::optional<SaveShot> ParseSaveShot(std::span<const std::uint8_t> head) {
        constexpr std::string_view magic = "FO4_SAVEGAME";
        std::size_t at = 0;
        const auto take = [&](std::size_t size) -> const std::uint8_t* {
            if (at + size > head.size()) return nullptr;
            return head.data() + std::exchange(at, at + size);
        };
        const auto u32 = [&](std::uint32_t& out) {
            const auto* p = take(4);
            if (p) out = p[0] | p[1] << 8 | p[2] << 16 | static_cast<std::uint32_t>(p[3]) << 24;
            return p != nullptr;
        };
        const auto string = [&] {
            const auto* p = take(2);
            return p && take(static_cast<std::size_t>(p[0] | p[1] << 8));
        };
        const auto* tag = take(magic.size());
        if (!tag || std::string_view(reinterpret_cast<const char*>(tag), magic.size()) != magic) return std::nullopt;
        std::uint32_t headerSize{}, version{}, skip{};
        SaveShot shot;
        if (!u32(headerSize) || !u32(version) || !u32(skip) || !string() || !u32(skip) || !string() || !string() || !string() ||
            !take(2 + 4 + 4 + 8) || !u32(shot.width) || !u32(shot.height))
            return std::nullopt;
        if (shot.width == 0 || shot.height == 0 || shot.width > 4096 || shot.height > 4096) return std::nullopt;
        shot.bytesPerPixel = version >= 11 ? 4 : 3;
        shot.offset = magic.size() + 4 + headerSize;
        return shot;
    }

    // Pixels from the screen's left edge; `rowsLeft > rowsRight` means no rows.
    struct TitleRect {
        float x0{}, y0{}, x1{}, y1{};
    };
    constexpr bool RowsOnRight(float rowsLeft, float rowsRight, float displayWidth) {
        return rowsRight > rowsLeft && rowsLeft + rowsRight > displayWidth;
    }
    // Beside a right-hand column (FO3 / FNV) the logo stands at the left, centred on the screen height, as vanilla New Vegas
    // shows it: 600 stage units wide like the top-centre logo, narrower if the column leaves less room. nullopt: rows on
    // the left (the fo4, fo76, skyrim and starfield styles), where the logo stays top centre.
    inline std::optional<TitleRect> LogoBesideRows(float rowsLeft, float rowsRight, float displayWidth, float displayHeight, float px,
                                                   float logoWidth, float logoHeight) {
        if (!RowsOnRight(rowsLeft, rowsRight, displayWidth) || !(logoWidth > 0 && logoHeight > 0)) return std::nullopt;
        const float margin = 96.0F * px, width = std::min(600.0F * px, rowsLeft - 2 * margin);
        if (!(width > 0)) return std::nullopt;
        const float height = width * logoHeight / logoWidth, top = (displayHeight - height) / 2;
        return TitleRect{margin, top, margin + width, top + height};
    }

    enum class Screen { None, Title, List, Settings, Topics, Credits };
    // Over the title its images stay: without them FO4's own title video and news showed until the loading screen drew.
    constexpr Screen StepAsideScreen(bool title) { return title ? Screen::Title : Screen::None; }
    constexpr bool TitleImagesDraw(Screen shown, bool title, bool loadingCovers) {
        return title && shown != Screen::None && shown != Screen::Credits && !loadingCovers;
    }
}
