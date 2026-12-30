#include "pch.h"
#include "dialogue/DialogueMenu.h"
#include "dialogue/Journal.h"
#include "styles/common/Dialogue.h"
#include "GameIDs.h"
#include "fusionframework/Hooks.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Icons.h"
#include "fusionui/fo4/Hud.h"
#include "fusionui/fo4/MenuRefs.h"
#include "fusionui/fo4/Style.h"
#include "hud/Client.h"
#include "hud/Keybinds.h"
#include "hud/Settings.h"
#include "hud/Style.h"
#include "inspect/GameCursor.h"
#include "pipboy/core/HotkeyPads.h"
#include "pipboy/core/Keys.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <mutex>
#include <optional>

namespace fusionhud::dialogue {
    namespace {
        using Value = Scaleform::GFx::Value;
        using Clock = std::chrono::steady_clock;
        namespace menurefs = fusionui::fo4::menurefs;
        namespace cursor = inspect::cursor;
        constexpr std::string_view kMenu = "DialogueMenu";
        constexpr auto kCovered = "another menu is open over the conversation";

        using Advance = void (*)(RE::IMenu*, float, std::uint64_t);
        using SetButtonTextFn = void* (*)(std::uint8_t, const RE::BSStringT<char>&, std::uint8_t, bool);
        using Evaluate = void (*)(RE::TESTopicInfo*, std::uint8_t, RE::TESTopicInfo*, RE::TESQuest*);
        using InputFn = void (*)(RE::MenuControls*, const RE::InputEvent*);
        REL::Relocation<Advance> g_advance;
        Evaluate g_evaluate{};
        SetButtonTextFn g_setButtonText{};
        InputFn g_input{};

        struct Shared {
            bool active{};
            bool ownWheelKeys{};  // the wheel over XDI's movie picks by slot itself
            bool hotkeys = true;
            View view;
            int highlight = -1;
            int hover = -1;  // the option under the cursor, from the render thread
            bool cursor{};
            bool centred{};
            std::optional<int> pick;  // an index into view.options for the main thread to select
            bool historyOn{};
            pipboy::keys::Chord historyChord;
            std::string historyKey;
            bool overHistory{};       // the cursor is over the panel, from the render thread
            FreshPress press;
            std::string blocked;
        };
        std::mutex g_mutex;
        Shared g_shared;
        ChoiceResult g_choice{.state = Chosen::Dropped};  // under g_mutex, kept across menus
        // Under g_mutex, across conversations (Reset keeps them).
        bool g_historyShown{};
        int g_historySteps{};  // scrolled since the overlay last drew
        bool g_historyNewest = true;  // start again at the newest line
        WheelNotches g_wheel;

        struct Slot {
            std::string prompt, raw, text;  // raw: the text before its tags are filled in
            int difficulty{};
            bool said{}, endsScene{};
        };
        // What the game last offered, kept across menus: it sends the texts before the menu's first advance, or not at all
        // to a menu it reopens while the choices stay live. MenuTopicManager::allowInput says whether they still count.
        // Under g_mutex: the actor update job sends them, the UI job reads them.
        std::array<std::optional<Slot>, kSlots> g_slots;
        // The actor update job only.
        std::array<RE::TESTopicInfo*, kSlots> g_infos{}, g_responses{};

        // The UI job only.
        RE::IMenu* g_menu{};
        bool g_skip{}, g_hidden{};
        Opener g_opener;
        std::optional<Clock::time_point> g_passStart;
        std::optional<Clock::time_point> g_stuckSince;
        int g_offeredAgain{};
        bool g_coverLogged{};
        std::string g_signature;  // the options last shown; a new set starts the highlight over
        std::vector<Option> g_options;
        Layout g_layout{};
        struct XdiSettings {
            bool read{};
            IconSettings icons;
            bool dim = true, numbers{}, hotkeys = true, framework{};
        } g_xdi;

        bool Enabled() { return settings::Effective()->GetBool("Dialogue", "bEnabled", true); }
        LayoutSetting LayoutChoice() { return ParseLayout(settings::Effective()->GetString("Dialogue", "sLayout", "auto")); }
        bool HistoryEnabled() { return settings::Effective()->GetBool("Dialogue", "bHistory", true); }
        constexpr const char* kHistoryKeyID = "dialogueHistoryKey";

        pipboy::keys::Chord HistoryChord() {
            const auto [vk, modifiers] = keybinds::Key(kHistoryKeyID);
            return {vk, modifiers};
        }

        // The XInput button of a hotkey's controller binding (ButtonEvent::idCode), 0 for none.
        std::uint32_t PadCode(const char* id) { return pipboy::hotkeypads::FromGlyph(keybinds::Pad(id)) & 0xFFFF; }

        std::string PickID(std::size_t row) { return std::format("dialoguePick{}", row + 1); }

        // A topic's barter or inventory result opens its menu over the conversation, which stays open underneath and returns
        // to the options when the trade closes.
        bool Blocked() {
            return menurefs::IsOpen<RE::PauseMenu>() || menurefs::IsOpen<RE::Console>() || menurefs::IsOpen<RE::BarterMenu>() ||
                   menurefs::IsOpen<RE::ContainerMenu>();
        }

        bool Flag(const Value& object, const char* name) {
            Value value;
            return object.IsObject() && object.GetMember(name, &value) && value.IsBoolean() && value.GetBoolean();
        }
        int Int(const Value& object, const char* name, int fallback = 0) {
            Value value;
            if (!object.IsObject() || !object.GetMember(name, &value)) return fallback;
            return value.IsInt() ? value.GetInt() : value.IsUInt() ? static_cast<int>(value.GetUInt()) : value.IsNumber() ? static_cast<int>(value.GetNumber()) : fallback;
        }
        std::string String(const Value& object, const char* name) {
            Value value;
            return object.IsObject() && object.GetMember(name, &value) && value.IsString() ? value.GetString() : std::string{};
        }

        // Read each advance; the nine settings are found once, as the engine never drops one.
        template <std::size_t Level>
        Rgb Tint(Rgb fallback) {
            static constexpr std::array kLevels{"Easy", "Med", "Hard"};
            static const auto settings = [] {
                std::array<const RE::Setting*, 3> found{};
                for (std::size_t i = 0; i < found.size(); ++i)
                    found[i] = RE::GetINISetting(std::format("iDialogueSC_{}_Tint{}:Interface", kLevels[Level], "RGB"[i]));
                return found;
            }();
            const auto channel = [&](std::size_t i, std::uint8_t value) {
                return settings[i] ? static_cast<std::uint8_t>(std::clamp(settings[i]->GetInt(), 0, 255)) : value;
            };
            return {channel(0, fallback.r), channel(1, fallback.g), channel(2, fallback.b)};
        }

        // TESTopicInfo::GetResponseList walks to the info holding the lines; the player's whole line is every response.
        bool EndsScene(RE::TESTopicInfo* info) { return info && info->IsEndRunningScene(); }

        std::string Speaker() {
            const auto* topics = RE::MenuTopicManager::GetSingleton();
            const auto speaker = topics ? topics->speaker.get() : nullptr;
            const char* name = speaker ? speaker->GetDisplayFullName() : nullptr;
            return name ? name : "";
        }

        bool ModSetting(Value& code, const char* name, bool fallback) {
            Value result, arg{name};
            if (!code.IsObject() || !code.HasMember("GetModSetting") || !code.Invoke("GetModSetting", &result, &arg, 1)) return fallback;
            if (result.IsBoolean()) return result.GetBoolean();
            if (result.IsNumber()) return result.GetNumber() != 0;
            if (result.IsInt()) return result.GetInt() != 0;
            if (result.IsUInt()) return result.GetUInt() != 0;
            if (result.IsString()) return std::string_view(result.GetString()) == "1" || std::string_view(result.GetString()) == "true";
            return fallback;
        }

        void ReadXdiSettings(Value& code) {
            if (g_xdi.read) return;
            g_xdi.read = true;
            g_xdi.icons = {.showIcons = ModSetting(code, "bShowIcons:DialogueMenu", true),
                           .showQuestionIcon = ModSetting(code, "bShowQuestionIcon:DialogueMenu", true)};
            g_xdi.dim = ModSetting(code, "bDimSpokenOptions:DialogueMenu", true);
            g_xdi.numbers = ModSetting(code, "bShowOptionNumbers:DialogueMenu", false);
            g_xdi.hotkeys = ModSetting(code, "bEnableOptionHotkeys:DialogueMenu", true);
            Value framework;
            g_xdi.framework = code.HasMember("IsFrameworkActive") && code.Invoke("IsFrameworkActive", &framework) && framework.IsBoolean() && framework.GetBoolean();
            spdlog::info("dialogue: XDI found (icons {}, framework {})", g_xdi.icons.showIcons, g_xdi.framework);
        }

        struct XdiList {
            bool up{};
            std::vector<Option> options;
            std::vector<int> types, optionIds;
        };

        // XDI's List_mc.entryList: its filtered, ordered options (populateArray), what itemPressed(index) picks from.
        XdiList ReadXdi(const Value& root) {
            XdiList list;
            Value listClip, entries;
            if (!root.GetMember("List_mc", &listClip) || !listClip.IsObject()) return list;
            list.up = !Flag(listClip, "disableInput");
            if (!listClip.GetMember("entryList", &entries) || !entries.IsArray()) return list;
            for (std::uint32_t i = 0; i < entries.GetArraySize(); ++i) {
                Value entry;
                if (!entries.GetElement(i, &entry) || !entry.IsObject()) continue;
                const int challengeResult = Int(entry, "challengeResult", -1), challengeLevel = Int(entry, "challengeLevel");
                const IconFacts facts{.icon = Int(entry, "icon", kDeriveIcon),
                                      .challengeLevel = challengeLevel,
                                      .challengeResult = challengeResult,
                                      .barter = Flag(entry, "isBarterOption"),
                                      .inventory = Flag(entry, "isInventoryOption"),
                                      .endsScene = Flag(entry, "endsScene"),
                                      .linkedToSelf = Flag(entry, "linkedToSelf")};
                const int color = Int(entry, "iTextColor", kDeriveIcon);
                list.options.push_back({.id = static_cast<int>(i),
                                        .text = String(entry, "text"),
                                        .difficulty = challengeResult == -1 ? challengeLevel : 0,
                                        .said = Flag(entry, "said"),
                                        .icon = IconOf(facts, g_xdi.icons),
                                        .textColor = color >= 0 && color < kDeriveIcon ? std::optional<std::uint32_t>(static_cast<std::uint32_t>(color)) : std::nullopt});
                list.types.push_back(Int(entry, "type"));
                list.optionIds.push_back(Int(entry, "optionID", -1));
            }
            return list;
        }

        class Overlay final : public Client {
        public:
            void OnContextCreated(const fusionui::FrameContext& frame) override {
                fusionui::fo4::InitContext();
                fusionui::icons::Load(frame.d3d);
            }

            void Draw(const fusionui::FrameContext& frame) override {
                fusionui::DrawsHud();
                Shared shared;
                HistoryView history;
                {
                    std::lock_guard lock(g_mutex);
                    shared.active = g_shared.active;
                    shared.view = g_shared.view;
                    shared.highlight = g_shared.highlight;
                    shared.cursor = g_shared.cursor && g_shared.active && frame.device == fusionui::Device::KeyboardMouse;
                    shared.centred = !shared.cursor || std::exchange(g_shared.centred, true);
                    shared.historyOn = g_shared.historyOn;
                    history.shown = g_historyShown;
                    history.toggleKey = g_shared.historyKey;
                    history.togglePad = keybinds::Pad(kHistoryKeyID);
                    if (shared.historyOn && history.shown) {
                        auto recent = journal::RecentLines();
                        history.entries = std::move(recent.entries);
                        history.added = recent.added;
                        history.steps = std::exchange(g_historySteps, 0);
                        if (std::exchange(g_historyNewest, false)) scroll_ = {.seen = history.added};
                    }
                }
                if (!shared.active) shared.view.options.clear();
                shared.view.gamepad = fusionui::common::ActiveDevice() == FUSIONUI_DEVICE_GAMEPAD;
                const bool showCursor = shared.cursor;
                auto pointer = showCursor ? std::optional<ImVec2>{{frame.cursorX, frame.cursorY}} : std::nullopt;
                fusionui::fo4::hud::Begin("##fusionhud-dialogue", fusionui::fo4::kFo76Stage);
                if (!shared.centred) {
                    pointer = dialogue::Centre();
                    fusionui::SetCursor(pointer->x, pointer->y);
                }
                const int hovered = dialogue::Draw(shared.view, shared.highlight, pointer);
                const bool overHistory = shared.historyOn && dialogue::DrawHistory(history, scroll_, pointer);
                fusionui::fo4::hud::End();
                if (showCursor) cursor::Draw(frame);
                // The pointer moves the one highlight only when it moves, so it never fights the keys.
                const bool moved = pointer && (pointer->x != last_.x || pointer->y != last_.y);
                if (pointer) last_ = *pointer;
                std::lock_guard lock(g_mutex);
                g_shared.overHistory = overHistory;
                g_shared.hover = hovered;
                if (moved && hovered >= 0) g_shared.highlight = hovered;
            }

        private:
            ImVec2 last_{-1, -1};
            history::Scroll scroll_;
        };
        Overlay g_overlay;

        void ShowStock(RE::IMenu& menu, bool shown) {
            if (!menu.uiMovie) return;
            // Asked of the movie each time: shown again by anything else, it would stand beside ours.
            if (shown ? g_hidden : menu.uiMovie->GetVisible()) menu.uiMovie->SetVisible(shown);
            g_hidden = !shown;
        }

        // Holding the lock.
        void DropPick() {
            if (g_shared.pick) g_choice = {.state = Chosen::Dropped};
            g_shared.pick.reset();
        }

        void SetActive(bool active) {
            std::lock_guard lock(g_mutex);
            g_shared.active = active;
            if (!active) {
                DropPick();
                g_shared.press.Clear();
            }
        }

        void Suspend(std::string why) {
            SetActive(false);
            std::lock_guard lock(g_mutex);
            g_shared.historyOn = false;
            g_shared.blocked = std::move(why);
        }

        void Reset() {
            fusionui::Close(g_overlay);
            cursor::Cover(cursor::kDialogue, false);
            g_menu = nullptr;
            g_skip = g_hidden = false;
            g_opener = {};
            g_passStart.reset();
            g_stuckSince.reset();
            g_offeredAgain = 0;
            g_coverLogged = false;
            g_signature.clear();
            g_options.clear();
            g_xdi = {};
            std::lock_guard lock(g_mutex);
            DropPick();
            g_shared = {};
        }

        void Select(RE::IMenu& menu, Value& root, Value& code, const Option& option, bool xdi) {
            if (xdi) {
                // XDI's own path: SetXDIResult, its OptionReturned event, listToggle and then the engine.
                Value index{static_cast<std::int32_t>(option.id)};
                root.Invoke("itemPressed", nullptr, &index, 1);
            } else if (code.IsObject()) {
                // What the stock movie's onButtonRelease calls: MenuTopicManager::OnMenuButtonPress through DialogueMenu::Call.
                Value slot{static_cast<std::uint32_t>(option.slot)};
                code.Invoke("onButtonRelease", nullptr, &slot, 1);
            }
            spdlog::debug("dialogue: picked {} on {}", option.id, menu.menuName.c_str());
        }

        // A menu that stays without its choices while the game waits for one: ask for a fresh offer, as looking away and back
        // does. The game sends the texts and "show buttons" again as soon as it finds allowInput off.
        void OfferAgainWhenStuck(RE::MenuTopicManager* topics, const Facts& facts, Show show) {
            if (facts.live && facts.covered && !std::exchange(g_coverLogged, true)) spdlog::info("dialogue: choices are live under another menu; the box waits for it to close");
            if (!Stuck(facts, show)) {
                g_stuckSince.reset();
                if (facts.live && show == Show::Ours) g_offeredAgain = 0;
                return;
            }
            // Longer than the half second XDI's movie waits before it fills its list.
            constexpr auto kPatience = std::chrono::milliseconds(1500);
            constexpr int kOffers = 2;
            const auto now = Clock::now();
            if (!g_stuckSince) g_stuckSince = now;
            if (now - *g_stuckSince < kPatience || g_offeredAgain >= kOffers) return;
            ++g_offeredAgain;
            g_stuckSince.reset();
            spdlog::warn("dialogue: choices are live but {} (menu told {}, list up {}, options {}); asking the game to offer them again",
                         show == Show::Ours ? "the stock menu never got them" : show == Show::Stock ? "have no text, stock box shown" : "nothing is drawn",
                         facts.told, facts.listUp, facts.options);
            topics->allowInput = false;
        }

        void Refresh(RE::IMenu& menu) {
            if (g_menu != &menu) {
                Reset();
                g_menu = &menu;
                g_skip = !Enabled();
                if (!g_skip) spdlog::info("dialogue: native options over {}", kMenu);
            }
            if (g_skip || !menu.menuObj.IsObject() || !menu.uiMovie) return;
            auto& dialogue = static_cast<RE::DialogueMenu&>(menu);
            Value root, code;
            menu.uiMovie->GetVariable(&root, "root");
            menu.menuObj.GetMember("BGSCodeObj", &code);

            // XDI's movie without its DLL shows XDI's own error; it stays up.
            const bool xdiMovie = root.IsObject() && root.HasMember("XDI_Init");
            const bool xdi = xdiMovie && Flag(root, "xdiinit");
            if (xdiMovie && !xdi) {
                Suspend("Extended Dialogue Interface's DLL is not loaded; its own menu is shown");
                ShowStock(menu, true);
                fusionui::Close(g_overlay);
                return;
            }
            if (xdi) ReadXdiSettings(code);

            std::optional<int> pick;
            {
                std::lock_guard lock(g_mutex);
                pick = std::exchange(g_shared.pick, std::nullopt);
            }
            auto* topics = RE::MenuTopicManager::GetSingleton();
            const auto live = [&] { return topics && topics->menuOpen && topics->allowInput; };
            if (pick) {
                ChoiceResult result{.state = Chosen::Dropped};
                if (live() && *pick >= 0 && *pick < static_cast<int>(g_options.size())) {
                    const auto& option = g_options[static_cast<std::size_t>(*pick)];
                    Select(menu, root, code, option, xdi);
                    result = {.state = Chosen::Taken, .text = option.text};
                }
                std::lock_guard lock(g_mutex);
                g_choice = std::move(result);
            }

            decltype(g_slots) slots;
            {
                std::lock_guard lock(g_mutex);
                slots = g_slots;
            }
            auto xdiList = xdi ? ReadXdi(root) : XdiList{};
            for (std::size_t i = 0; i < xdiList.options.size(); ++i)
                if (const int slot = xdiList.optionIds[i]; slot >= 0 && slot < kSlots && slots[static_cast<std::size_t>(slot)]) {
                    auto& option = xdiList.options[i];
                    // XDI fills in <Global=...> and the like only in scenes it runs. A slot may still hold an earlier scene's line.
                    if (option.text == slots[static_cast<std::size_t>(slot)]->raw) option.text = slots[static_cast<std::size_t>(slot)]->text;
                    option.prompt = slots[static_cast<std::size_t>(slot)]->prompt;
                    FillText(option);
                    option.prompt.clear();
                }
            const bool fitsWheel = xdi && !g_xdi.framework && xdiList.options.size() <= kSlots &&
                                   std::ranges::all_of(xdiList.optionIds, [](int id) { return id >= 0 && id < kSlots; });
            const auto choice = LayoutChoice();
            g_layout = ResolveLayout(choice, style::Family() == fusionui::modern::theme::Family::Fallout4, xdi, fitsWheel);
            // An XDI value picker is stepped inside XDI's own movie; that list stays XDI's.
            const bool xdiOwn = xdi && NeedsXdiMenu(xdiList.types);

            std::vector<Option> options;
            if (g_layout == Layout::Wheel) {
                for (int slot = 0; slot < kSlots; ++slot) {
                    const auto& source = slots[static_cast<std::size_t>(slot)];
                    if (!source) continue;
                    Option option{.id = slot, .slot = slot, .prompt = source->prompt, .text = source->text, .difficulty = source->difficulty,
                                  .said = source->said, .icon = source->endsScene ? Icon::Exit : Icon::None};
                    if (xdi) {
                        // The slot's XDI row: itemPressed takes its index, and XDI's flags pick the icon.
                        const auto row = std::ranges::find(xdiList.optionIds, slot);
                        if (row == xdiList.optionIds.end()) continue;
                        const auto& entry = xdiList.options[static_cast<std::size_t>(row - xdiList.optionIds.begin())];
                        option.id = entry.id;
                        option.icon = entry.icon;
                        option.said = entry.said;
                    }
                    if (FillText(option)) options.push_back(std::move(option));
                }
            } else if (xdi) {
                options = xdiList.options;
            } else {
                std::array<std::optional<Option>, kSlots> offered;
                for (int slot = 0; slot < kSlots; ++slot)
                    if (const auto& source = slots[static_cast<std::size_t>(slot)])
                        offered[static_cast<std::size_t>(slot)] = Option{.id = slot, .slot = slot, .prompt = source->prompt, .text = source->text,
                                                                         .difficulty = source->difficulty, .said = source->said,
                                                                         .icon = source->endsScene ? Icon::Exit : Icon::None};
                options = VanillaList(offered);
            }
            if (const auto* values = RE::ActorValue::GetSingleton(); values) {
                auto* player = RE::PlayerCharacter::GetSingleton();
                const std::array special{values->strength, values->perception, values->endurance, values->charisma,
                                         values->intelligence, values->agility, values->luck};
                std::array<std::string, 7> names;
                for (std::size_t i = 0; i < names.size(); ++i)
                    if (special[i]) names[i] = RE::TESFullName::GetFullName(*special[i]);
                for (auto& option : options)
                    MarkTag(option, names, [&](int i) {
                        const auto* value = special[static_cast<std::size_t>(i)];
                        return player && value ? static_cast<int>(player->GetActorValue(*value)) : 0;
                    });
            }
            // XDI fills its list when the menu is told of the choices; before that it still holds the last ones.
            const Facts facts{.covered = Blocked(), .xdiOwn = xdiOwn, .live = live(), .told = dialogue.areButtonsShown,
                              .listUp = !xdi || (dialogue.areButtonsShown && xdiList.up), .options = !options.empty()};
            const auto show = Decide(facts);
            const bool shown = show == Show::Ours;
            OfferAgainWhenStuck(topics, facts, show);

            // The stock speech-check clip (FadeHolder_mc.SpeechChallengeAnim_mc) is visible while it plays.
            Value fade, anim;
            const bool passing = menu.menuObj.GetMember("FadeHolder_mc", &fade) && fade.IsObject() && fade.GetMember("SpeechChallengeAnim_mc", &anim) &&
                                 Flag(anim, "visible");
            if (passing && !g_passStart) g_passStart = Clock::now();
            const float passed = g_passStart ? std::chrono::duration<float>(Clock::now() - *g_passStart).count() : -1.0F;
            if (!passing && passed > 3.0F) g_passStart.reset();

            std::string signature;
            for (const auto& option : options) signature += option.text + '\x1f' + option.prompt + '\x1e';
            const bool fresh = shown && signature != g_signature;
            if (shown) g_signature = std::move(signature);
            g_options = options;

            // DialogueMenu::UpdateInputContext sets kUsesCursor (bUseDialogueCursor, mouse, buttons up); it never sets kUpdateUsesCursor.
            const bool usesCursor = menu.UsesCursor();
            // Looking away gives the player the game's controls back with the menu still open; its keys are theirs again.
            const bool inControl = dialogue.currentContext == RE::UserEvents::INPUT_CONTEXT_ID::kMultiActivate;
            const bool historyOn = !xdiOwn && !facts.covered && inControl && HistoryEnabled();
            const auto historyChord = historyOn ? HistoryChord() : pipboy::keys::Chord{};
            {
                std::lock_guard lock(g_mutex);
                g_shared.ownWheelKeys = (xdi || !facts.told) && g_layout == Layout::Wheel;
                g_shared.hotkeys = !xdi || g_xdi.hotkeys;
                g_shared.blocked = show == Show::Stock ? "the choices have no text; the stock box is shown" : "";
                g_shared.cursor = usesCursor;
                auto& view = g_shared.view;
                view.layout = g_layout;
                view.options = std::move(options);
                view.speaker = g_layout == Layout::List ? Speaker() : std::string{};
                view.numbers = g_layout == Layout::List && (choice == LayoutSetting::List || (xdi && g_xdi.numbers));
                view.dim = !xdi || g_xdi.dim;
                view.passed = passed;
                view.tints = {Tint<0>(kEasyTint), Tint<1>(kMediumTint), Tint<2>(kHardTint)};
                if (fresh) g_shared.highlight = g_layout == Layout::List ? 0 : -1;
                if (g_shared.highlight >= static_cast<int>(view.options.size())) g_shared.highlight = static_cast<int>(view.options.size()) - 1;
                g_shared.historyOn = historyOn;
                if (historyOn && historyChord != g_shared.historyChord) {
                    g_shared.historyChord = historyChord;
                    g_shared.historyKey = keybinds::KeyName(kHistoryKeyID);
                }
            }

            if (xdiOwn || facts.covered) {
                Suspend(facts.covered ? kCovered : "XDI's own value picker is up");
                cursor::Cover(cursor::kDialogue, false);
                if (xdiOwn) ShowStock(menu, true);
                fusionui::Close(g_overlay);
                g_opener = {};
                return;
            }
            ShowStock(menu, show == Show::Stock);
            SetActive(shown);
            cursor::Cover(cursor::kDialogue, shown && usesCursor);
            if (g_opener.Step(g_overlay) == Opener::State::Failed) {
                spdlog::warn("dialogue: FusionUI could not open the overlay; using the stock menu");
                Suspend("Fusion HUD's dialogue box could not open; the stock menu is shown");
                cursor::Cover(cursor::kDialogue, false);
                ShowStock(menu, true);
                fusionui::Close(g_overlay);
                g_skip = true;
            }
        }

        Device DeviceOf(const RE::InputEvent& event) {
            switch (event.device.get()) {
            case RE::INPUT_DEVICE::kKeyboard: return Device::Keyboard;
            case RE::INPUT_DEVICE::kMouse: return Device::Mouse;
            case RE::INPUT_DEVICE::kGamepad: return Device::Gamepad;
            default: return Device::Other;
            }
        }

        // Holding the lock; false when the button should still reach the game.
        bool Apply(const Routed& routed) {
            auto& s = g_shared;
            const int count = static_cast<int>(s.view.options.size());
            const auto bySlot = [&](int slot) {
                for (int i = 0; i < count; ++i)
                    if (s.view.options[static_cast<std::size_t>(i)].slot == slot) return i;
                return -1;
            };
            switch (routed.action) {
            case Action::Previous: s.highlight = Step(s.highlight, -1, count); break;
            case Action::Next: s.highlight = Step(s.highlight, 1, count); break;
            case Action::Accept:
                if (s.highlight >= 0 && s.highlight < count) s.pick = s.highlight;
                break;
            case Action::Pick:
                if (const int index = s.view.layout == Layout::Wheel ? bySlot(routed.index) : routed.index; index >= 0 && index < count) {
                    s.highlight = index;
                    s.pick = index;
                }
                break;
            case Action::Press:
                if (const int index = bySlot(routed.index); index >= 0) s.highlight = index;
                break;
            case Action::Click:
                if (s.hover >= 0) s.pick = s.hover;
                break;
            case Action::None: break;
            }
            if (s.view.layout == Layout::Wheel && routed.index < 0 && routed.consume) return s.hover >= 0;
            return routed.consume;
        }

        // Holding the lock.
        void ApplyHistory(const RE::InputEvent* head) {
            const auto down = [](int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; };
            const int held = (down(VK_SHIFT) ? 1 : 0) | (down(VK_CONTROL) ? 2 : 0) | (down(VK_MENU) ? 4 : 0);
            const auto padToggle = PadCode(kHistoryKeyID);
            for (auto* event = head; event; event = event->next) {
                const auto* button = event->handled != RE::InputEvent::HANDLED_RESULT::kStop ? event->As<RE::ButtonEvent>() : nullptr;
                if (!button) continue;
                const auto key = history::ReadKey(DeviceOf(*event), static_cast<std::uint32_t>(button->idCode), g_shared.historyChord.vk,
                                                  g_shared.historyChord.modifiers, held, g_historyShown, g_shared.overHistory,
                                                  g_shared.view.layout == Layout::Wheel, padToggle);
                if (key == history::Key::None) continue;
                const_cast<RE::InputEvent*>(event)->handled = RE::InputEvent::HANDLED_RESULT::kStop;
                if (!button->QJustPressed()) continue;
                if (key == history::Key::Toggle) {
                    g_historyShown = !g_historyShown;
                    g_historyNewest = true;
                    g_historySteps = 0;
                } else if (DeviceOf(*event) == Device::Mouse) {
                    g_historySteps += g_wheel.Take(button->value);
                } else {
                    g_historySteps += key == history::Key::Older ? 1 : -1;
                }
            }
        }

        void HandleInput(RE::MenuControls* receiver, const RE::InputEvent* head) {
            {
                std::lock_guard lock(g_mutex);
                if (g_shared.historyOn) ApplyHistory(head);
                std::array<int, 9> picks{};
                std::array<std::uint32_t, 9> padPicks{};
                for (std::size_t i = 0; g_shared.active && i < picks.size(); ++i) {
                    picks[i] = keybinds::Key(PickID(i).c_str()).first;
                    padPicks[i] = PadCode(PickID(i).c_str());
                }
                if (g_shared.active)
                    for (auto* event = head; event; event = event->next) {
                        const auto* button = event->handled != RE::InputEvent::HANDLED_RESULT::kStop ? event->As<RE::ButtonEvent>() : nullptr;
                        if (!button) continue;
                        const auto device = DeviceOf(*event);
                        const auto code = static_cast<std::uint32_t>(button->idCode);
                        auto read = g_shared.view.layout == Layout::List
                                        ? ReadListButton(device, code, button->QJustPressed(), button->QReleased(), g_shared.hotkeys, picks)
                                        : ReadWheelButton(device, code, button->QJustPressed(), button->QReleased(), g_shared.ownWheelKeys);
                        // A row's controller button, when the player gave it one, acts on release as its key does.
                        if (const auto pad = std::ranges::find(padPicks, code); device == Device::Gamepad && code && pad != padPicks.end() &&
                                                                               g_shared.view.layout == Layout::List && g_shared.hotkeys)
                            read = {button->QReleased() ? Action::Pick : Action::None, static_cast<int>(pad - padPicks.begin()), true};
                        const auto routed = g_shared.press.Filter(read, device, code, button->QJustPressed());
                        const bool scroll = device == Device::Mouse && (routed.action == Action::Previous || routed.action == Action::Next);
                        const int times = scroll ? std::abs(g_wheel.Take(button->value)) : 1;
                        bool consume = routed.consume;
                        for (int i = 0; i < times; ++i) consume = Apply(routed);
                        if (consume) const_cast<RE::InputEvent*>(event)->handled = RE::InputEvent::HANDLED_RESULT::kStop;
                    }
            }
            g_input(receiver, head);
        }

        void EvaluateSpeechChallengeText(RE::TESTopicInfo* info, std::uint8_t button, RE::TESTopicInfo* response, RE::TESQuest* quest) {
            if (button < kSlots) {
                g_infos[button] = info;
                g_responses[button] = response;
            }
            g_evaluate(info, button, response, quest);
        }

        void* SetButtonText(std::uint8_t button, const RE::BSStringT<char>& text, std::uint8_t difficulty, bool said) {
            if (button < kSlots) {
                Slot slot{.prompt = text.c_str() ? text.c_str() : "",
                          .raw = journal::RawText(g_infos[button]),
                          .text = journal::FullText(g_infos[button]),
                          .difficulty = difficulty,
                          .said = said,
                          .endsScene = EndsScene(g_infos[button]) || EndsScene(g_responses[button])};
                std::lock_guard lock(g_mutex);
                g_slots[button] = std::move(slot);
            }
            return g_setButtonText(button, text, difficulty, said);
        }

        void AdvanceDialogue(RE::IMenu* menu, float delta, std::uint64_t time) {
            g_advance(menu, delta, time);
            Refresh(*menu);
        }

        // Every spoken line sends its info's begin (TESTopicInfo::RunResult, from the speaking actor's voice update; the player's
        // lines too), and a shared response a second begin for the info holding its lines. While a conversation runs, the
        // player's and the speaker's lines go to the journal, which the history panel shows the end of.
        // shortcut: other actors in a multi-actor scene are left out unless the engine makes them MenuTopicManager's speaker;
        // take the scene's actors if players miss their lines.
        class LineWatch : public RE::BSTEventSink<RE::TESTopicInfoEvent> {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::TESTopicInfoEvent& event, RE::BSTEventSource<RE::TESTopicInfoEvent>*) override {
                const auto* topics = RE::MenuTopicManager::GetSingleton();
                auto* speaker = event.speakerRef.get();
                if (*event.eventType != RE::TESTopicInfoEvent::EventType::kBegin || !topics || !topics->menuOpen || !speaker) return RE::BSEventNotifyControl::kContinue;
                const bool player = speaker == RE::PlayerCharacter::GetSingleton();
                const auto partner = topics->speaker.get();
                if (!player && speaker != partner.get()) return RE::BSEventNotifyControl::kContinue;
                journal::Add(*speaker, RE::TESForm::GetFormByID<RE::TESTopicInfo>(event.topicInfoFormID), player, partner.get());
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        class CloseWatch : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
                if (!event.opening && event.menuName == kMenu) Reset();
                if (event.opening && event.menuName == kMenu) {
                    journal::Begin();
                    std::lock_guard lock(g_mutex);
                    g_historyNewest = true;
                    g_historySteps = 0;
                }
                // The dialogue menu may not advance under the trade menu, pause menu or console, so Refresh would not see it open.
                if (event.opening && g_menu && !g_skip &&
                    (event.menuName == RE::BarterMenu::MENU_NAME || event.menuName == RE::ContainerMenu::MENU_NAME ||
                     event.menuName == RE::PauseMenu::MENU_NAME || event.menuName == RE::Console::MENU_NAME)) {
                    Suspend(kCovered);  // their keys (H, Page Up / Down) are theirs again
                    cursor::Cover(cursor::kDialogue, false);
                    fusionui::Close(g_overlay);
                    g_opener = {};
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }

    Offer Offered() {
        const bool enabled = Enabled();
        std::lock_guard lock(g_mutex);
        Offer offer{.ready = g_shared.active, .blocked = enabled ? g_shared.blocked : "Fusion HUD's dialogue box is off ([Dialogue] bEnabled)",
                    .layout = g_shared.view.layout};
        if (offer.ready) offer.options = g_shared.view.options;
        return offer;
    }

    bool Choose(int index) {
        std::lock_guard lock(g_mutex);
        if (!g_shared.active || index < 0 || index >= static_cast<int>(g_shared.view.options.size())) return false;
        g_shared.highlight = index;
        g_shared.pick = index;
        g_choice = {.state = Chosen::Waiting};
        return true;
    }

    ChoiceResult LastChoice() {
        std::lock_guard lock(g_mutex);
        return g_choice;
    }

    bool ListsFourOptions() {
        return Enabled() && LayoutChoice() == LayoutSetting::List;
    }

    void Install() {
        auto* ui = RE::UI::GetSingleton();
        auto* controls = RE::MenuControls::GetSingleton();
        if (!ui || !controls) return;
        const std::array hooks{
            fusionframework::hooks::Hook{ids::Dialogue::EvaluateSpeechChallengeText, reinterpret_cast<void*>(&EvaluateSpeechChallengeText), reinterpret_cast<void**>(&g_evaluate)},
            fusionframework::hooks::Hook{ids::Dialogue::SetButtonText, reinterpret_cast<void*>(&SetButtonText), reinterpret_cast<void**>(&g_setButtonText)}};
        if (!fusionframework::hooks::Install(hooks, "dialogue")) {
            spdlog::warn("dialogue: the choices' texts are not hooked; the stock dialogue menu stays");
            return;
        }
        fusionui::Register(g_overlay, {.name = "FusionHUDDialogue", .modal = false});
        static CloseWatch watch;
        ui->RegisterSink<RE::MenuOpenCloseEvent>(&watch);
        if (auto* lines = RE::TESTopicInfoEvent::GetEventSource()) {
            static LineWatch lineWatch;
            lines->RegisterSink(&lineWatch);
        } else {
            spdlog::warn("dialogue: no topic info events; the history panel stays empty");
        }
        REL::Relocation<std::uintptr_t> vtable{RE::VTABLE::DialogueMenu[0]};
        ArmAndWrite(vtable, 0x04, g_advance, AdvanceDialogue);
        REL::Relocation<std::uintptr_t> inputTable{*reinterpret_cast<std::uintptr_t*>(controls)};
        ArmAndWrite(inputTable, 0x0, g_input, &HandleInput);
        spdlog::info("dialogue: hooked to DialogueMenu ([Dialogue] bEnabled, [Dialogue] sLayout)");
        InstallRemoteControl();
    }
}
