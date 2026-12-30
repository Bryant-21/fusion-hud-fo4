#include "pch.h"
#include "fusionui/FusionUI.h"
#include "fusionui/fo4/MenuRefs.h"
#include "fusionui/UiColors.h"
#include "hud/Keybinds.h"
#include "hud/ButtonBar.h"
#include "hud/Pull.h"
#include "hud/Settings.h"
#include "hud/Style.h"
#include "inspect/core/Card.h"
#include "lists/Lists.h"
#include "lists/Parts.h"
#include "pipboy/Parts.h"
#include "pipboy/Scaleform.h"
#include "pipboy/core/HotkeyPads.h"
#include "pipboy/core/Keys.h"
#include "RE/H/HUDMenuUtils.h"
#include "fusionui/Common.h"
#include "hud/HintKeys.h"
#include "lists/Typing.h"
#include "repair/Repair.h"
#include "hud/InputHandlers.h"

#include <RE/C/ControlMap.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <iterator>
#include <mutex>

// AFTER_CLOSE hints close the Pip-Boy and call back once nothing blocks gameplay.
namespace fusionhud::pipboy::hotkeys {
namespace {
using Value = Scaleform::GFx::Value;
namespace menurefs = fusionui::fo4::menurefs;
constexpr const char* kName = "FusionHUDPipboyHotkeys";

struct Pending {
    std::string provider, id;
    std::uint32_t flags{};
};
std::mutex g_mutex;
std::optional<Pending> g_pending;
hintkeys::MenuLetters g_letters;

bool LettersAllowed()
{
    return hintkeys::MenuLetters::Allowed() && !repair::Showing() &&
           !lists::typing::Active(lists::typing::Target::Pipboy);
}

std::vector<pull::Hotkey> g_hotkeys;  // this frame's hints, for the input thread
std::vector<hotkeypads::Pad> g_pads;  // what the pad fires now: [0] the view switch, [i] hint i - 1; empty: nothing
std::atomic_uint64_t g_generation{};
std::atomic_bool g_viewVisible{};
std::atomic_uint32_t g_modifier{hotkeypads::kBack};

bool IsPending()
{
    std::lock_guard lock(g_mutex);
    return g_pending.has_value();
}

void Hide()
{
    if (auto* queue = RE::UIMessageQueue::GetSingleton()) queue->AddMessage(kName, RE::UI_MESSAGE_TYPE::kHide);
}

std::uint32_t HintColor()
{
    const auto packed = [](ImU32 rgb) { return (rgb >> IM_COL32_R_SHIFT & 0xFF) << 16 | (rgb >> IM_COL32_G_SHIFT & 0xFF) << 8 | (rgb >> IM_COL32_B_SHIFT & 0xFF); };
    if (const ImU32 main = fusionui::uicolors::Picked(fusionui::uicolors::Role::Main); main && !settings::MenuStandby()) return packed(main);
    // Under the 76 colour scheme the Pip-Boy draws in the scheme's default HUD colour, and so do its hints.
    if (!settings::MenuStandby() && style::Scheme(style::Family()) == fusionui::fo76::theme::ColorScheme::Fo76)
        return packed(fusionui::fo76::theme::kFo76DefaultHud);
    const auto color = RE::HUDMenuUtils::GetGameplayHUDColor();
    const auto channel = [](float value) { return static_cast<std::uint32_t>(std::lround(std::clamp(value, 0.0F, 1.0F) * 255.0F)); };
    return channel(color.r) << 16 | channel(color.g) << 8 | channel(color.b);
}

bool GameplayUnblocked()
{
    const auto* ui = RE::UI::GetSingleton();
    const auto* main = RE::Main::GetSingleton();
    return ui && !menurefs::IsOpen<RE::PipboyMenu>() && ui->menuMode == 0 && ui->itemMenuMode.load_unchecked() == 0 &&
           !(main && main->freezeTime);
}

// The device the player last used (a connected pad may sit idle).
bool GamepadInUse()
{
    return fusionui::ActiveDevice() == fusionui::Device::Gamepad;
}

bool Focused()
{
    const auto* ui = RE::UI::GetSingleton();
    if (!ui) return false;
    const auto pipboy = menurefs::Get<RE::PipboyMenu>();
    if (!pipboy || !pipboy->OnStack() || pipboy->disableInputCounter != 0 || pipboy->showingModalMessage || pipboy->pipboyHiddenByAnotherMenu)
        return false;
    RE::BSAutoReadLock lock{RE::UI::GetMenuMapRWLock()};
    for (const auto& [name, entry] : ui->menuMap) {
        const auto& menu = entry.menu;
        if (!menu || !menu->OnStack() || name == RE::PipboyMenu::MENU_NAME || name == kName || name == "HUDMenu" || name == "ButtonBarMenu" ||
            name == "CursorMenu")
            continue;
        if (menu->menuFlags.any(RE::UI_MENU_FLAGS::kPausesGame, RE::UI_MENU_FLAGS::kModal, RE::UI_MENU_FLAGS::kUsesMenuContext,
                                RE::UI_MENU_FLAGS::kInventoryItemMenu))
            return false;
    }
    return true;
}

bool OnStatPage()
{
    const auto pipboy = RE::UI::GetSingleton() ? menurefs::Get<RE::PipboyMenu>() : nullptr;
    Value page;
    if (!pipboy || !pipboy->dataObj.IsObject() || !pipboy->dataObj.GetMember("CurrentPage", &page)) return false;
    return (page.IsUInt() && page.GetUInt() == 0) || (page.IsInt() && page.GetInt() == 0) || (page.IsNumber() && page.GetNumber() == 0.0);
}

std::uint32_t ChordModifier()
{
    const auto* map = RE::ControlMap::GetSingleton();
    return hotkeypads::Modifier(map ? map->GetMappedKey("Select", RE::INPUT_DEVICE::kGamepad, RE::ControlMap::InputContextID::kVirtualController)
                                    : 0);
}

bool Answers(std::uint32_t flags) { return keys::Answers((flags & FUSIONHUD_HOTKEY_STAT) != 0, Focused(), OnStatPage()); }

constexpr const char* kHost = "FusionHUD";
std::optional<pull::Hotkey> LockHint()
{
    const auto stack = itemlocks::Installed() ? itemlocks::PipboyStack() : std::nullopt;
    if (!stack) return std::nullopt;
    const bool locked = itemlocks::Locked(stack->object, stack->extra);
    return pull::Hotkey{.provider = kHost, .id = "lock", .key = itemlocks::LockKeyName(),
                        .label = locked ? lists::Text("$FusionHUD_Unlock", "Unlock") : lists::Text("$FusionHUD_Lock", "Lock"),
                        .enabled = true};
}

std::optional<pull::Hotkey> SearchHint()
{
    if (!pipboylist::SearchAvailable()) return std::nullopt;
    return pull::Hotkey{.provider = kHost, .id = "search", .key = keybinds::KeyName("listSearchKey"),
                        .label = pipboylist::HasQuery() ? lists::Text("$FusionHUD_ClearSearch", "Clear Search")
                                                        : lists::Text("$FusionHUD_Search", "Search"),
                        .enabled = true};
}

std::optional<pull::Hotkey> ColumnsHint()
{
    if (!pipboylist::HasColumnPages()) return std::nullopt;
    const auto key = keybinds::Key("pipboyNextColumnsKey").first;
    if (!key) return std::nullopt;
    return pull::Hotkey{.provider = kHost, .id = "columns", .key = keybinds::KeyName("pipboyNextColumnsKey"),
                        .label = lists::Text("$FusionHUD_NextColumns", "Next Columns"),
                        .enabled = true, .flags = FUSIONHUD_HOTKEY_KEYBOARD, .keyboard = static_cast<std::uint32_t>(key)};
}

bool IsColumns(const pull::Hotkey& hotkey) { return hotkey.provider == kHost && hotkey.id == "columns"; }
bool IsSearch(const pull::Hotkey& hotkey) { return hotkey.provider == kHost && hotkey.id == "search"; }
bool IsLock(const pull::Hotkey& hotkey) { return hotkey.provider == kHost && hotkey.id == "lock"; }
// Read tracking's read and mark hints (readmarks::AddHints).
bool IsRead(const pull::Hotkey& hotkey) { return hotkey.provider == kHost && hotkey.id == "read"; }
bool IsMark(const pull::Hotkey& hotkey) { return hotkey.provider == kHost && hotkey.id == "mark"; }

bool AnyPagePad(const pull::Hotkey& hotkey)
{
    return IsSearch(hotkey) || IsColumns(hotkey) || IsLock(hotkey) || IsRead(hotkey) || IsMark(hotkey) || (hotkey.flags & FUSIONHUD_HOTKEY_PAD);
}

bool AsksPad(const pull::Hotkey& hotkey, bool stat) { return AnyPagePad(hotkey) || (stat && (hotkey.flags & FUSIONHUD_HOTKEY_STAT)); }

bool ReadsKey(const pull::Hotkey& hotkey) { return (hotkey.flags & FUSIONHUD_HOTKEY_KEYBOARD) && !(hotkey.flags & FUSIONHUD_HOTKEY_STAT); }

bool HintsLive(std::uint32_t flags)
{
    if (!Answers(flags)) return false;
    const auto hints = menurefs::Get(kName);
    return hints && hints->OnStack() && hints->menuObj.IsObject();
}
bool StatHintsLive() { return HintsLive(FUSIONHUD_HOTKEY_STAT); }

// The keyboard keys the page on screen may use.
std::vector<std::uint32_t> PageKeys()
{
    auto keys = hintkeys::MenuKeys();
    keys.append_range(providertabs::ShownKeys());
    for (const auto& key : buttonbar::StockKeys()) keys.push_back(hintkeys::KeyOf(key));
    for (const auto key : {RE::BS_BUTTON_CODE::kHome, RE::BS_BUTTON_CODE::kEnd}) keys.push_back(static_cast<std::uint32_t>(key));  // pipboylist
    return keys;
}

// A KEYBOARD hint that loses its key (hintkeys::Winners) is left to the mouse.
void AssignKeys(std::vector<pull::Hotkey>& hotkeys, const std::string& viewKey)
{
    if (std::ranges::none_of(hotkeys, ReadsKey)) return;
    auto page = PageKeys();
    page.push_back(hintkeys::KeyOf(viewKey));
    std::vector<hintkeys::Claim> claims;
    for (const auto& hotkey : hotkeys)
        claims.push_back({hotkey.provider, hotkey.keyboard ? hotkey.keyboard : hintkeys::KeyOf(hotkey.key), ReadsKey(hotkey)});
    const auto winners = hintkeys::Winners(claims, page);
    for (std::size_t i = 0; i < hotkeys.size(); ++i) {
        if (winners[i].empty()) continue;
        hintkeys::LogClash(hotkeys[i].provider, hotkeys[i].id, hotkeys[i].key, winners[i]);
        hotkeys[i].keyboard = 0;
        hotkeys[i].key = hintkeys::kClick;
    }
}

void Press(const pull::Hotkey& hotkey)
{
    if (IsSearch(hotkey)) {
        F4SE::GetTaskInterface()->AddUITask([pad = GamepadInUse()] { pipboylist::Search(pad); });
        return;
    }
    if (IsColumns(hotkey)) {
        pipboylist::NextColumns();
        return;
    }
    if (hotkey.provider == kHost) {
        F4SE::GetTaskInterface()->AddUITask([id = hotkey.id] {
            if (id != "lock") {
                readmarks::Press(id);
                return;
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (const auto stack = itemlocks::PipboyStack(); stack && player) itemlocks::ToggleStack(*player, stack->object, stack->stackIndex);
        });
        return;
    }
    if (!(hotkey.flags & FUSIONHUD_HOTKEY_AFTER_CLOSE)) {
        F4SE::GetTaskInterface()->AddUITask([provider = hotkey.provider, id = hotkey.id] { pull::PressHotkey(provider, id); });
        return;
    }
    {
        std::lock_guard lock(g_mutex);
        if (g_pending) return;
        g_pending = Pending{hotkey.provider, hotkey.id, hotkey.flags};
    }
    const auto epoch = g_generation.load();
    F4SE::GetTaskInterface()->AddUITask([epoch, id = hotkey.id, flags = hotkey.flags] {
        if (g_generation != epoch || !IsPending()) return;
        auto* queue = RE::UIMessageQueue::GetSingleton();
        if (!Answers(flags) || !queue) {
            std::lock_guard lock(g_mutex);
            g_pending.reset();
            return;
        }
        spdlog::info("Pip-Boy hotkeys: {} closes the Pip-Boy first", id);
        queue->AddMessage(RE::PipboyMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
    });
}

bool PressIndex(std::size_t index)
{
    if (index == 0) return g_viewVisible && !IsPending() && quickboy::ToggleView();
    std::optional<pull::Hotkey> hotkey;
    {
        std::lock_guard lock(g_mutex);
        if (index - 1 < g_hotkeys.size()) hotkey = g_hotkeys[index - 1];
    }
    if (!hotkey || !hotkey->enabled) return false;
    Press(*hotkey);
    return true;
}

// A pad hint's key is a BSButtonHintData name ("Xenon_L3") or a chord of two ("Xenon_Select+Xenon_X"); anything else
// ("Ctrl+F") is a keyboard key.
std::uint32_t HintPad(std::string_view key)
{
    const auto one = [](std::string_view name) {
        if (!name.starts_with("Xenon_") && !name.starts_with("_DPad_")) return hintbar::kNoPad;
        const auto pad = inspect::PadButton(name);
        return pad < FUSIONUI_PAD_COUNT ? pad : hintbar::kNoPad;
    };
    const auto plus = key.find('+');
    if (plus == std::string_view::npos) return one(key);
    const auto first = one(key.substr(0, plus)), second = one(key.substr(plus + 1));
    return first == hintbar::kNoPad || second == hintbar::kNoPad ? hintbar::kNoPad : fusionui::common::PadChord(first, second);
}

// The view switch (when it takes a pad) and AsksPad's hints get their pad buttons from hotkeypads::Assign against the
// buttons this page's stock hints and its provider tab use: the view switch the modifier's tap, Lock and Search its
// chords with X and Y, the list's columns with D-pad Right, read and mark with LB and RB, the providers' the button they
// ask for. The other hints keep theirs.
hotkeypads::Pad AssignPads(std::vector<pull::Hotkey>& hotkeys, bool viewPad, bool stat, std::uint32_t modifier)
{
    const auto stock = buttonbar::StockPads();
    std::vector<std::uint32_t> taken;
    for (const auto pad : stock) taken.push_back(hotkeypads::FromGlyph(pad));
    // No stock hints read (the Pip-Boy's own bar, not ButtonBarMenu): the page may still use these.
    if (stock.empty()) taken = {hotkeypads::kL3, hotkeypads::kR3, hotkeypads::kLB};
    std::ranges::copy(providertabs::ShownPads(), std::back_inserter(taken));
    std::vector<hotkeypads::Pad> requests;
    // A tap of the modifier (the game's Select, View) switches the view unless the player moved it to another button.
    const auto bound = [](const char* id) { return hotkeypads::FromGlyph(keybinds::Pad(id)); };
    if (viewPad) requests.push_back(keybinds::Pad("quickBoyViewKey") == FUSIONUI_PAD_BACK ? hotkeypads::Pad{modifier, 0} : hotkeypads::Pad{bound("quickBoyViewKey"), 0});
    for (const auto& hotkey : hotkeys)
        if (AsksPad(hotkey, stat))
            requests.push_back(IsLock(hotkey)     ? hotkeypads::Pad{hotkeypads::kX, modifier}
                               : IsSearch(hotkey) ? hotkeypads::Pad{hotkeypads::kY, modifier}
                               : IsColumns(hotkey) ? hotkeypads::Pad{hotkeypads::kDpadRight, modifier}
                               : IsRead(hotkey)   ? hotkeypads::Pad{bound("readToggleKey"), modifier}
                               : IsMark(hotkey)   ? hotkeypads::Pad{bound("readMarkKey"), modifier}
                                                  : hotkeypads::Pad{hotkey.gamepad, hotkey.flags & FUSIONHUD_HOTKEY_CHORD ? modifier : 0});
    const auto pads = hotkeypads::Assign(requests, taken, modifier);
    auto pad = pads.begin();
    const auto view = viewPad ? *pad++ : hotkeypads::Pad{};
    for (auto& hotkey : hotkeys) {
        if (!(hotkey.flags & FUSIONHUD_HOTKEY_STAT) && !AnyPagePad(hotkey)) continue;
        const auto assigned = AsksPad(hotkey, stat) ? *pad++ : hotkeypads::Pad{};
        hotkey.gamepad = assigned.button;
        hotkey.gamepadChord = assigned.chord;
        hotkey.gamepadHold = 0;
    }
    return view;
}

class Menu : public RE::IMenu {
public:
    Menu()
    {
        menuName = kName;
        menuFlags.set(RE::UI_MENU_FLAGS::kRequiresUpdate, RE::UI_MENU_FLAGS::kAllowSaving, RE::UI_MENU_FLAGS::kDontHideCursorWhenTopmost,
                      RE::UI_MENU_FLAGS::kAdvancesUnderPauseMenu);
        inputContext = RE::UserEvents::INPUT_CONTEXT_ID::kNone;
        // Baka's fullscreen Pip-Boy renderer draws at kMessage.
        depthPriority = RE::UI_DEPTH_PRIORITY::kButtonBarMenu;
        auto* manager = RE::BSScaleformManager::GetSingleton();
        if (!manager || !scaleform::Load(*manager, *this, "Interface/Fusion/PipboyHotkeys.swf")) {
            spdlog::error("Pip-Boy hotkeys: hint movie could not load");
            Hide();
        }
    }

    static RE::IMenu* Create(const RE::UIMessage&) { return new Menu(); }
    bool ShouldHandleEvent(const RE::InputEvent*) override { return false; }

    // BGSCodeObj.Press(index): index 0 is the view switch, i > 0 the provider hint i - 1.
    void Call(const Params& params) override
    {
        clicked_ = false;
        if (params.argCount < 1 || (!params.args[0].IsNumber() && !params.args[0].IsInt() && !params.args[0].IsUInt())) return;
        const double raw = params.args[0].IsNumber() ? params.args[0].GetNumber()
                           : params.args[0].IsInt()  ? static_cast<double>(params.args[0].GetInt())
                                                     : static_cast<double>(params.args[0].GetUInt());
        if (!std::isfinite(raw) || raw < 0) return;
        clicked_ = PressIndex(static_cast<std::size_t>(raw));
    }

    RE::UI_MESSAGE_RESULTS ProcessMessage(RE::UIMessage& message) override
    {
        if (*message.type != RE::UI_MESSAGE_TYPE::kScaleformEvent) return RE::IMenu::ProcessMessage(message);
        clicked_ = false;
        if (anyVisible_) RE::IMenu::ProcessMessage(message);
        return clicked_ ? RE::UI_MESSAGE_RESULTS::kHandled : RE::UI_MESSAGE_RESULTS::kPassOn;
    }

    void OnRemovedFromMenuStack() override
    {
        if (menuObj.IsObject()) menuObj.SetMember("BGSCodeObj", Value());
        quickboy::UpdateViewHint(false);
        buttonbar::SetExtraHints({}, nullptr);
        g_viewVisible = anyVisible_ = false;
        {
            std::lock_guard lock(g_mutex);
            g_pads.clear();
        }
        RE::IMenu::OnRemovedFromMenuStack();
    }

    void AdvanceMovie(float delta, std::uint64_t time) override
    {
        RE::IMenu::AdvanceMovie(delta, time);
        Bind();
        const bool pending = IsPending();
        // Under a menu over the Pip-Boy (its Inspect takes View for the next item) the pad fires nothing.
        const bool focused = Focused();
        const bool stat = focused && OnStatPage() && !pending;
        const auto modifier = ChordModifier();
        g_modifier = modifier;
        std::vector<hotkeypads::Pad> pads;
        const bool off = settings::Elements() == config::Elements::Off;
        auto hotkeys = off ? std::vector<pull::Hotkey>{} : pull::PipboyHotkeys();
        std::erase_if(hotkeys, [](const pull::Hotkey& hotkey) { return (hotkey.flags & FUSIONHUD_HOTKEY_PERKCHART) != 0; });
        if (auto lock = off ? std::nullopt : LockHint()) hotkeys.push_back(std::move(*lock));
        if (!off) readmarks::AddHints(hotkeys);
        if (auto search = off ? std::nullopt : SearchHint()) hotkeys.push_back(std::move(*search));
        if (auto columns = off ? std::nullopt : ColumnsHint()) hotkeys.push_back(std::move(*columns));
        if (menuObj.IsObject() && uiMovie) {
            auto view = quickboy::UpdateViewHint(!pending && !off);
            g_viewVisible = view.visible;
            AssignKeys(hotkeys, view.key);
            const auto viewPad = AssignPads(hotkeys, view.visible && !view.padKey.empty(), stat, modifier);
            view.padKey = hotkeypads::Name(viewPad);
            if (focused) {
                pads.push_back(viewPad);
                for (const auto& hotkey : hotkeys)
                    pads.push_back(AsksPad(hotkey, stat) ? hotkeypads::Pad{hotkey.gamepad, hotkey.gamepadChord} : hotkeypads::Pad{});
            }
            const bool gamepad = fusionui::PromptDevice(fusionui::ActiveDevice()) == fusionui::Device::Gamepad;
            std::vector<hintbar::ExtraHint> row;
            Value entries;
            uiMovie->CreateArray(&entries);
            // The movie gets the key of the device the prompts show; the mirror's row gets both and picks at draw time.
            const auto add = [&](std::size_t index, const std::string& key, const std::string& padKey, const std::string& label, bool enabled) {
                row.push_back({key, label, HintPad(padKey), enabled, static_cast<int>(index)});
                Value entry;
                uiMovie->CreateObject(&entry);
                entry.SetMember("index", Value(static_cast<std::uint32_t>(index)));
                entry.SetMember("key", Value((gamepad ? padKey : key).c_str()));
                entry.SetMember("label", Value(label.c_str()));
                entry.SetMember("enabled", Value(enabled));
                entries.PushBack(entry);
            };
            for (std::size_t i = 0; i < hotkeys.size(); ++i) {
                const auto& hotkey = hotkeys[i];
                if (!(hotkey.flags & FUSIONHUD_HOTKEY_STAT) && !AnyPagePad(hotkey))
                    add(i + 1, hotkey.key, hotkey.key, hotkey.label, hotkey.enabled);
                else if (AsksPad(hotkey, stat) && (!gamepad || hotkey.gamepad))
                    add(i + 1, hotkey.key, hotkeypads::Name({hotkey.gamepad, hotkey.gamepadChord}), hotkey.label, hotkey.enabled);
            }
            if (view.visible) add(0, view.key, view.padKey, view.label, true);
            // The stock-bar mirror (sElements = "on") draws these after the stock hints in one row; this bar then stays empty.
            const bool merged = buttonbar::SetExtraHints(menurefs::IsOpen<RE::PipboyMenu>() ? row : std::vector<hintbar::ExtraHint>{},
                                                         [](int index) { PressIndex(static_cast<std::size_t>(index)); });
            if (merged && menurefs::IsOpen<RE::PipboyMenu>()) uiMovie->CreateArray(&entries);
            anyVisible_ = entries.GetArraySize() > 0;
            Value args[]{entries, Value(HintColor())};
            if (!menuObj.Invoke("SetHints", nullptr, args, 2)) Hide();
        }
        hintkeys::MenuLetters::Keys assigned;
        if (focused && !pending && menuObj.IsObject() && uiMovie && LettersAllowed())
            for (const auto& key : hotkeys)
                if (ReadsKey(key) && key.enabled && key.keyboard >= 'A' && key.keyboard <= 'Z')
                    assigned.set(key.keyboard);
        std::optional<pull::Hotkey> fallback;
        {
            std::lock_guard lock(g_mutex);
            const auto fire = g_letters.Sample(assigned);
            if (fire.any())
                for (const auto& key : hotkeys)
                    if (ReadsKey(key) && key.enabled && key.keyboard < fire.size() && fire[key.keyboard]) {
                        fallback = key;
                        break;
                    }
            g_hotkeys = std::move(hotkeys);
            g_pads = std::move(pads);
        }
        if (fallback && HintsLive(fallback->flags)) {
            spdlog::info("Pip-Boy key fallback {}: {} {}", fallback->key, fallback->provider, fallback->id);
            Press(*fallback);
        }
        WaitForGameplay();
        if (RE::UI::GetSingleton() && !menurefs::IsOpen<RE::PipboyMenu>() && !IsPending()) Hide();
    }

private:
    void Bind()
    {
        if (menuObj.IsObject() || !uiMovie) return;
        for (const char* path : {"root1", "root"}) {
            Value root;
            if (uiMovie->GetVariable(&root, path) && root.IsObject() && root.HasMember("SetHints")) {
                menuObj = root;
                Value code, callback;
                uiMovie->CreateObject(&code);
                uiMovie->CreateFunction(&callback, this);
                code.SetMember("Press", callback);
                menuObj.SetMember("BGSCodeObj", code);
                spdlog::info("Pip-Boy hotkeys: hint movie connected");
                return;
            }
        }
        if (++bindFrames_ == 3) {
            spdlog::error("Pip-Boy hotkeys: SetHints root missing");
            Hide();
        }
    }

    void WaitForGameplay()
    {
        std::optional<Pending> request;
        {
            std::lock_guard lock(g_mutex);
            request = g_pending;
        }
        if (!request) {
            waitFrames_ = 0;
            return;
        }
        if (GameplayUnblocked()) {
            {
                std::lock_guard lock(g_mutex);
                g_pending.reset();
            }
            const auto epoch = g_generation.load();
            F4SE::GetTaskInterface()->AddUITask([epoch, request = *request] {
                if (g_generation == epoch && GameplayUnblocked()) pull::PressHotkey(request.provider, request.id);
            });
        } else if (++waitFrames_ >= 180) {
            std::lock_guard lock(g_mutex);
            g_pending.reset();
            spdlog::warn("Pip-Boy hotkeys: {} cancelled while a menu still blocks gameplay", request->id);
        }
    }

    unsigned bindFrames_{};
    unsigned waitFrames_{};
    bool anyVisible_{}, clicked_{};
};

class Watch : public RE::BSTEventSink<RE::MenuOpenCloseEvent>, public RE::BSInputEventUser {
public:
    RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
    {
        if (event.menuName == RE::PipboyMenu::MENU_NAME) {
            if (event.opening) {
                {
                    std::lock_guard lock(g_mutex);
                    g_pending.reset();
                    g_letters.Sample({});
                }
                if (auto* queue = RE::UIMessageQueue::GetSingleton()) queue->AddMessage(kName, RE::UI_MESSAGE_TYPE::kShow);
            } else if (!IsPending()) {
                Hide();
            }
        } else if (event.opening) {
            std::optional<Pending> pending;
            {
                std::lock_guard lock(g_mutex);
                pending = g_pending;
            }
            if (pending && !Answers(pending->flags)) {
                std::lock_guard lock(g_mutex);
                g_pending.reset();
            }
        }
        return RE::BSEventNotifyControl::kContinue;
    }

    bool ShouldHandleEvent(const RE::InputEvent* event) override
    {
        return event && event->eventType == RE::INPUT_EVENT_TYPE::kButton &&
               (event->device == RE::INPUT_DEVICE::kKeyboard || event->device == RE::INPUT_DEVICE::kGamepad);
    }

    void OnButtonEvent(const RE::ButtonEvent* event) override
    {
        if (!event) return;
        const auto code = static_cast<std::uint32_t>(event->GetBSButtonCode());
        auto* writable = const_cast<RE::ButtonEvent*>(event);
        if (event->device == RE::INPUT_DEVICE::kGamepad) {
            OnPad(*writable, code);
            return;
        }
        if (swallow_.Take(code, event->QJustPressed(), event->QReleased())) {
            writable->disabled = true;
            return;
        }
        if (event->disabled || !event->QJustPressed()) return;
        std::optional<pull::Hotkey> pressed;
        {
            std::lock_guard lock(g_mutex);
            for (const auto& hotkey : g_hotkeys)
                if (hotkey.enabled && (hotkey.flags & (FUSIONHUD_HOTKEY_STAT | FUSIONHUD_HOTKEY_KEYBOARD)) && hotkey.keyboard && hotkey.keyboard == code) {
                    if (ReadsKey(hotkey) && !g_letters.Event(code)) return;
                    pressed = hotkey;
                    break;
                }
        }
        if (!pressed || !HintsLive(pressed->flags) || (ReadsKey(*pressed) && hintkeys::Typing())) return;
        if (ReadsKey(*pressed) && code >= 'A' && code <= 'Z' && !LettersAllowed()) return;
        Press(*pressed);
        writable->disabled = true;
        swallow_.Fired(code, event->QReleased());
    }

private:
    // The view switch's pad button is the modifier's tap (Quick-Boy's own hook takes only its keyboard key).
    void OnPad(RE::ButtonEvent& event, std::uint32_t code)
    {
        const auto modifier = g_modifier.load();
        const auto now = hotkeypads::HeldButton::Clock::now();
        if (code == modifier) modifier_.Event(event.QReleased(), now);
        else if (!modifier_.Down(now)) chords_.Lapsed();
        if (jumps_.Take(code, event.QJustPressed(), event.QReleased())) {
            event.disabled = true;
            return;
        }
        std::vector<pull::Hotkey> hotkeys;
        std::vector<hotkeypads::Pad> pads;
        {
            std::lock_guard lock(g_mutex);
            if (g_pads.empty() && !chords_.Owns(code, modifier)) return;
            hotkeys = g_hotkeys;
            pads = g_pads;
        }
        if (event.disabled && !chords_.Owns(code, modifier)) return;
        const auto index = [&](hotkeypads::Pad pad) { return static_cast<std::size_t>(std::ranges::find(pads, pad) - pads.begin()); };
        const auto canFire = [&](hotkeypads::Pad pad) {
            const auto i = index(pad);
            return i == 0 || (i <= hotkeys.size() && (AnyPagePad(hotkeys[i - 1]) || StatHintsLive()));
        };
        const auto step = chords_.Button(code, event.QJustPressed(), event.QReleased(), modifier, pads, canFire);
        if (step.swallow) event.disabled = true;
        // Modifier + D-pad Down / Up jumps to the list's last / first row: the chord pool never hands out Up or Down.
        if (!step.fire && modifier_.Down(now) && !event.disabled && event.QJustPressed() &&
            (code == hotkeypads::kDpadDown || code == hotkeypads::kDpadUp) && pipboylist::Jump(code == hotkeypads::kDpadDown)) {
            event.disabled = true;
            jumps_.Fired(code, event.QReleased());
            return;
        }
        if (!step.fire) return;
        // A greyed hint still takes its chord: the chord's button never reaches the page (View + X never drops).
        if (const auto i = index(*step.fire); i == 0) PressIndex(0);
        else if (hotkeys[i - 1].enabled) Press(hotkeys[i - 1]);
    }

    hotkeypads::Swallow swallow_;  // input thread, keyboard
    hotkeypads::Chords chords_;    // input thread, gamepad
    hotkeypads::Swallow jumps_;    // input thread, gamepad
    hotkeypads::HeldButton modifier_;
};
}

void Install()
{
    static bool installed{};
    if (installed) return;
    auto* ui = RE::UI::GetSingleton();
    auto* controls = RE::MenuControls::GetSingleton();
    if (!ui || !controls || !F4SE::GetTaskInterface()) return;
    static Watch watch;
    ui->RegisterMenu(kName, Menu::Create);
    ui->RegisterSink<RE::MenuOpenCloseEvent>(&watch);
    inputhandlers::Register(&watch);
    installed = true;
    spdlog::info("Pip-Boy hotkeys: hint bar registered");
}

void Reset()
{
    ++g_generation;
    {
        std::lock_guard lock(g_mutex);
        g_pending.reset();
    }
    Hide();
}
}
