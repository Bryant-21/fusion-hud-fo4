#pragma once
// FO4 sends four options, one per button (BUTTON index: 0 Positive / A / Down, 1 Negative / B / Right,
// 2 Neutral / X / Left, 3 Question / Y / Up); Extended Dialogue Interface (XDI) replaces them with its own
// list of any length. Selection always goes back through the engine (or XDI's itemPressed), so topic
// conditions, scripts and speech checks stay the game's.
#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fusionhud::dialogue {
    inline constexpr int kSlots = 4;

    // DialogueMenu::SetClipColorByDifficulty: 1 / 4 / 5 Easy, 2 / 6 Medium, 3 / 7 Hard; 0 (no check, or already tried) keeps
    // the HUD colour.
    enum class Check { None, Easy, Medium, Hard };
    inline Check CheckOf(int difficulty) {
        switch (difficulty) {
        case 1: case 4: case 5: return Check::Easy;
        case 2: case 6: return Check::Medium;
        case 3: case 7: return Check::Hard;
        default: return Check::None;
        }
    }

    // [Interface] iDialogueSC_<Easy|Med|Hard>_Tint<R|G|B> as Fallout4.exe ships them; the game's INI values win in game.
    struct Rgb {
        std::uint8_t r{}, g{}, b{};
        friend bool operator==(Rgb, Rgb) = default;
    };
    inline constexpr Rgb kEasyTint{240, 255, 57}, kMediumTint{240, 164, 22}, kHardTint{238, 86, 55};
    // The brightness SetClipColorByDifficulty gives an option already said.
    inline constexpr float kSaidBrightness = 0.65F;

    // XDI's DialogueListEntry icons (DLG_ICON_*); kDerive (XDI's 80000000) lets the option's flags pick one.
    // Special and Lie are ours, for a line's own check tag (TagOf); XDI never sends them.
    enum class Icon { None = 0, Barter = 1, Exit, Quest, QuestInProgress, Speech, Loop, QuestionBubble, Back, Inventory, Special, Lie, Key };  // Key: the button of `slot`
    inline constexpr int kDeriveIcon = 80000000;

    struct IconFacts {
        int icon = kDeriveIcon;  // XDI's "Icon" from the topic prompt's JSON, 0 for none
        int challengeLevel{};
        int challengeResult = -1;  // -1 not tried yet
        bool barter{}, inventory{}, endsScene{}, linkedToSelf{};
    };
    // XDI's MCM [DialogueMenu] bShowIcons / bShowQuestionIcon; without XDI both stay on.
    struct IconSettings {
        bool showIcons = true, showQuestionIcon = true;
    };

    // XDI's SetEntryText order: an explicit icon, else a pending speech check, barter, inventory, scene end, a topic
    // looping to itself. With icons off only the speech check keeps its icon.
    inline Icon IconOf(const IconFacts& facts, IconSettings settings) {
        if (facts.icon == 0) return Icon::None;
        const bool check = facts.challengeLevel > 0 && facts.challengeResult == -1;
        if (!settings.showIcons) return check ? Icon::Speech : Icon::None;
        if (facts.icon != kDeriveIcon) return facts.icon >= 1 && facts.icon <= 9 ? static_cast<Icon>(facts.icon) : Icon::None;
        if (check) return Icon::Speech;
        if (facts.barter) return Icon::Barter;
        if (facts.inventory) return Icon::Inventory;
        if (facts.endsScene) return Icon::Exit;
        if (facts.linkedToSelf && settings.showQuestionIcon) return Icon::QuestionBubble;
        return Icon::None;
    }

    // Converted lines carry their check at the start of the text, in whatever language the strings are:
    // "[Charisma 2+]" (a SPECIAL name and the rank it needs) or a bare tag ("[Lie]", "[Intimidate]"), shown as a lie.
    enum class Tag { None, Special, Lie };
    struct Tagged {
        Tag tag{};
        int special = -1;  // S P E C I A L, 0-6; -1 for a name neither list has
        int need{};
    };
    inline constexpr std::array<std::string_view, 7> kSpecialNames{"Strength", "Perception", "Endurance", "Charisma",
                                                                   "Intelligence", "Agility", "Luck"};
    // `names`: the SPECIAL names as the game shows them, tried before the English ones (strings and game language can differ).
    inline Tagged TagOf(std::string_view text, std::span<const std::string, 7> names) {
        const auto open = text.find_first_not_of(' ');
        if (open == std::string_view::npos || text[open] != '[') return {};
        const auto close = text.find(']', open);
        if (close == std::string_view::npos || close == open + 1) return {};
        const auto inside = text.substr(open + 1, close - open - 1);
        if (const auto space = inside.rfind(' '); space != std::string_view::npos) {
            auto rank = inside.substr(space + 1);
            if (rank.ends_with('+')) rank.remove_suffix(1);
            int need = 0;
            const auto [end, error] = std::from_chars(rank.data(), rank.data() + rank.size(), need);
            if (error == std::errc{} && end == rank.data() + rank.size() && need > 0) {
                const auto word = inside.substr(0, space);
                for (std::size_t i = 0; i < kSpecialNames.size(); ++i)
                    if (word == names[i] || word == kSpecialNames[i]) return {.tag = Tag::Special, .special = static_cast<int>(i), .need = need};
                return {.tag = Tag::Special, .need = need};
            }
        }
        return {.tag = Tag::Lie};
    }

    struct Option {
        int id{};             // vanilla: the button slot; XDI: the entry's index in its list (what itemPressed takes)
        int slot = -1;        // the wheel button it sits on, -1 for an XDI option with none
        std::string prompt;   // the wheel's short line
        std::string text;     // the full line a list shows
        int difficulty{};     // 0-7, as the engine sends it
        bool said{};
        Icon icon{};
        std::optional<std::uint32_t> textColor;  // XDI's per-option RRGGBB
    };

    // A tagged line takes its tag's icon (over none or the question bubble) and, unless the engine or XDI colours it, FO4's
    // speech-check tints: a SPECIAL check the player meets easy, one they don't hard, a lie (or an unknown SPECIAL) medium.
    // `have(i)` is SPECIAL i.
    template <class Have>
    void MarkTag(Option& option, std::span<const std::string, 7> names, Have&& have) {
        const auto tagged = TagOf(option.text.empty() ? option.prompt : option.text, names);
        if (tagged.tag == Tag::None) return;
        if (option.icon == Icon::None || option.icon == Icon::QuestionBubble) option.icon = tagged.tag == Tag::Lie ? Icon::Lie : Icon::Special;
        if (option.textColor || CheckOf(option.difficulty) != Check::None) return;
        const auto tint = tagged.tag == Tag::Lie || tagged.special < 0 ? kMediumTint : have(tagged.special) >= tagged.need ? kEasyTint : kHardTint;
        option.textColor = static_cast<std::uint32_t>(tint.r) << 16 | static_cast<std::uint32_t>(tint.g) << 8 | tint.b;
    }

    // Silent-player mods blank lines and prompts with a space rather than an empty string.
    inline bool Blank(std::string_view text) { return text.find_first_not_of(" \t\r\n") == std::string_view::npos; }

    // Either text stands in for the other; false when the option has none to show.
    inline bool FillText(Option& option) {
        if (Blank(option.text)) option.text = option.prompt;
        if (Blank(option.prompt)) option.prompt = option.text;
        return !Blank(option.text);
    }

    // Whenever the game takes a choice (`live`), something is drawn: our box, or the stock one when there is nothing of
    // ours to draw.
    enum class Show { Nothing, Ours, Stock };
    struct Facts {
        bool covered{};   // a menu opened over the conversation
        bool xdiOwn{};    // XDI's value picker
        bool live{};      // MenuTopicManager::allowInput, what the game itself checks before it takes a choice
        bool told{};      // the menu got its "show buttons"; one opened while the choices were already live never does
        bool listUp = true;  // XDI's list takes input
        bool options{};
    };
    inline Show Decide(const Facts& facts) {
        if (facts.covered) return Show::Nothing;
        if (facts.xdiOwn) return Show::Stock;
        if (!facts.live || !facts.listUp) return Show::Nothing;
        return facts.options ? Show::Ours : facts.told ? Show::Stock : Show::Nothing;
    }
    // Live choices the menu cannot show or take by itself.
    inline bool Stuck(const Facts& facts, Show show) { return facts.live && !facts.covered && !facts.xdiOwn && (!facts.told || show != Show::Ours); }

    // The keys 1-4 of FO4's multi-activate context are Y, X, B, A (ControlMap: MultiActivateY 0x31 ... MultiActivateA 0x34),
    // so a numbered list of the vanilla options runs in that order.
    inline constexpr std::array<int, kSlots> kListOrder{3, 2, 1, 0};

    inline std::vector<Option> VanillaList(std::span<const std::optional<Option>, kSlots> slots) {
        std::vector<Option> list;
        for (const int slot : kListOrder)
            if (auto option = slots[static_cast<std::size_t>(slot)]; option && FillText(*option)) list.push_back(std::move(*option));
        return list;
    }

    enum class LayoutSetting { Auto, Wheel, List };
    enum class Layout { Wheel, List };

    inline LayoutSetting ParseLayout(std::string_view value) {
        return value == "wheel" ? LayoutSetting::Wheel : value == "list" ? LayoutSetting::List : LayoutSetting::Auto;
    }

    // Automatic is the style's own game: FO4's wheel, every other game's list; with XDI installed its list. The wheel holds
    // XDI only while XDI's options are the plain four buttons (no framework topics, no more than four).
    inline Layout ResolveLayout(LayoutSetting setting, bool fo4Style, bool xdi, bool xdiFitsWheel) {
        switch (setting) {
        case LayoutSetting::Wheel: return !xdi || xdiFitsWheel ? Layout::Wheel : Layout::List;
        case LayoutSetting::List: return Layout::List;
        case LayoutSetting::Auto: break;
        }
        return xdi || !fo4Style ? Layout::List : Layout::Wheel;
    }

    // XDI's own list stays up for an option natively we cannot drive: a value picker (prompt JSON Type 1, stepped with
    // left / right inside XDI's movie).
    inline bool NeedsXdiMenu(std::span<const int> entryTypes) {
        return std::ranges::any_of(entryTypes, [](int type) { return type == 1; });
    }

    inline int Step(int highlight, int delta, int count) {
        if (count <= 0) return 0;
        return std::clamp(highlight + delta, 0, count - 1);
    }

    // The first row of a list too long to show whole. It stays where it was and moves only as far as the highlight needs:
    // re-centring on every highlight change slid the rows under a resting pointer, which then lit another row and slid
    // them again. `heights` are the rows' heights; each takes `gap` more.
    inline std::size_t ScrollWindow(std::span<const float> heights, float gap, float maxHeight, int highlight, std::size_t first) {
        if (heights.empty()) return 0;
        const auto at = static_cast<std::size_t>(std::clamp(highlight, 0, static_cast<int>(heights.size()) - 1));
        first = std::min({first, at, heights.size() - 1});
        float total = heights[at] + gap;
        std::size_t lowest = at;
        while (lowest > 0 && total + heights[lowest - 1] + gap <= maxHeight) total += heights[--lowest] + gap;
        first = std::max(first, lowest);
        float shown = 0;
        for (std::size_t i = first; i < heights.size(); ++i) shown += heights[i] + gap;
        while (first > 0 && shown + heights[first - 1] + gap <= maxHeight) shown += heights[--first] + gap;
        return first;
    }

    // Codes: keyboard virtual keys, mouse button ids (0x800 / 0x900 the wheel), XInput masks.

    // The game sends a wheel press every frame the wheel moved, carrying that frame's raw delta, so a precision wheel or a
    // touchpad (a notch of 120 spread over several frames) gave a press a frame. Whole notches of delta count instead.
    struct WheelNotches {
        float rest{};
        // `delta` > 0 is up; returns whole notches, up positive.
        int Take(float delta) {
            if (delta * rest < 0) rest = 0;
            rest += delta;
            const int notches = static_cast<int>(rest / 120);
            rest -= static_cast<float>(notches) * 120;
            return notches;
        }
    };

    enum class Device { Keyboard, Mouse, Gamepad, Other };
    enum class Action { None, Previous, Next, Accept, Click, Pick, Press };
    struct Routed {
        Action action = Action::None;
        int index = -1;  // Pick: the list row (or wheel slot); Press: the wheel slot
        bool consume{};
    };

    // List: every key that would reach the hidden movie (the arrows and 1-4 pick a wheel button, XDI picks its own row) is
    // taken. Rows act on release, as XDI's do, so the release cannot reach the next menu.
    inline constexpr std::array<int, 9> kDigitPicks{0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39};

    // `picks`: the keyboard keys that pick rows 1-9 (the Keybindings page's, the digits by default); the keypad's digits always do.
    inline Routed ReadListButton(Device device, std::uint32_t code, bool pressed, bool released, bool hotkeys = true,
                                 const std::array<int, 9>& picks = kDigitPicks) {
        const auto edge = [&](Action action, bool onPress, int index = -1) {
            return Routed{(onPress ? pressed : released) ? action : Action::None, index, true};
        };
        switch (device) {
        case Device::Keyboard:
            if (code == 0x26) return edge(Action::Previous, true);
            if (code == 0x28) return edge(Action::Next, true);
            if (code == 0x25 || code == 0x27) return {Action::None, -1, true};
            if (code == 0x0D || code == 0x45) return edge(Action::Accept, false);
            for (std::size_t i = 0; i < picks.size(); ++i)
                if (picks[i] && static_cast<int>(code) == picks[i])
                    return hotkeys ? edge(Action::Pick, false, static_cast<int>(i)) : Routed{Action::None, -1, true};
            if (code >= 0x61 && code <= 0x69) return hotkeys ? edge(Action::Pick, false, static_cast<int>(code - 0x61)) : Routed{};
            return {};
        case Device::Gamepad:
            if (code == 0x1) return edge(Action::Previous, true);
            if (code == 0x2) return edge(Action::Next, true);
            if (code == 0x4 || code == 0x8 || code == 0x2000 || code == 0x4000 || code == 0x8000) return {Action::None, -1, true};
            if (code == 0x1000) return edge(Action::Accept, false);
            return {};
        case Device::Mouse:
            if (code == 0x0) return edge(Action::Click, false);
            if (code == 0x800) return edge(Action::Previous, true);
            if (code == 0x900) return edge(Action::Next, true);
            return {};
        case Device::Other: break;
        }
        return {};
    }

    // Rows act on release, and a key pressed to skip the line before was released on a choice the player had not seen:
    // only a key pressed since the choices came up picks one.
    class FreshPress {
    public:
        void Clear() { pressed_.reset(); }
        Routed Filter(Routed routed, Device device, std::uint32_t code, bool pressed) {
            const std::pair key{device, code};
            if (pressed) pressed_ = key;
            else if ((routed.action == Action::Accept || routed.action == Action::Pick || routed.action == Action::Click) && pressed_ != key)
                routed.action = Action::None;
            return routed;
        }

    private:
        std::optional<std::pair<Device, std::uint32_t>> pressed_;
    };

    // The wheel's buttons: vanilla lets the stock menu pick (its ProcessUserEvent calls the engine), so nothing is taken and
    // a press only lights the option. Over XDI's movie (`own`) the keys would pick XDI's highlighted row, so they are taken
    // and picked here by slot.
    inline Routed ReadWheelButton(Device device, std::uint32_t code, bool pressed, bool released, bool own) {
        int slot = -1;
        if (device == Device::Keyboard) {
            constexpr std::array<std::pair<std::uint32_t, int>, 8> kKeys{{{0x28, 0}, {0x34, 0}, {0x27, 1}, {0x33, 1},
                                                                         {0x25, 2}, {0x32, 2}, {0x26, 3}, {0x31, 3}}};
            for (const auto& [key, button] : kKeys)
                if (code == key) slot = button;
        } else if (device == Device::Gamepad) {
            slot = code == 0x1000 ? 0 : code == 0x2000 ? 1 : code == 0x4000 ? 2 : code == 0x8000 ? 3 : -1;
        } else if (device == Device::Mouse && code == 0x0) {
            return {released ? Action::Click : Action::None, -1, true};
        }
        if (slot < 0) return {};
        if (pressed) return {Action::Press, slot, own};
        return {own && released ? Action::Pick : Action::None, slot, own};
    }
}
