#include "pch.h"
#include "hud/Mwb.h"
#include "hud/FusionHost.h"
#include "hud/ItemTint.h"
#include "fusionui/fo76/WheelArt.h"
#include "styles/Controls.h"
#include "inspect/core/Card.h"
#include "fusionframework/Translations.h"
#include "fusionui/Icons.h"
#include "fusionui/fo76/Theme.h"
#include "hud/MwbCounts.h"
#include "hud/ItemIcons.h"
#include "hud/Settings.h"
#include "hud/UiText.h"
#include "fusionhud/Hud.h"
#include "fusionui/FusionUI.h"
#include "fusionui/fo4/Hud.h"
#include "fusionui/screens/DynamicWheel.h"

#include <chrono>
#include <mutex>

namespace fusionhud::mwb {
namespace {
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
namespace radial = fusionui::screens::radial;
using i18n::Text;

struct Status {
    std::string label, mode;
    bool gun{};
    int capacity{}, clip{}, reserve{};
    bool always{};
    Clock::time_point updated{};
};
struct Check {
    int level = -1, kind{};
    float x{}, y{};
    bool counter{};
    Clock::time_point updated{};
};
std::mutex statusLock;
Status status;
Check check;
std::atomic<Clock::time_point> lastFrame{};

bool Active() { return Clock::now() - lastFrame.load() < 300ms; }

void Weapon(const char* name, const char* mode, int capacity, int clip, int reserve, bool always) {
    std::scoped_lock lock(statusLock);
    status.label = name;
    status.gun = *mode != 0;
    status.capacity = capacity;
    status.clip = clip;
    status.reserve = reserve;
    status.always = always;
    status.updated = Clock::now();
}

void Magazine(int level, int kind, float x, float y, bool counter) {
    std::scoped_lock lock(statusLock);
    check = {level, kind, x, y, counter, Clock::now()};
}

struct Item {
    fusionui::screens::wheel::Slot slot;
    std::string count, damage, rawName, rawDamage;
    float age = 10.F;
};

std::string Damage(const char* source) {
    std::string result = Text("$MWB_FusionHUD_MwbDamage", "Damage") + "  " + source;
    const auto replace = [&](std::string_view key, const std::string& value) {
        const auto pos = result.find(key);
        if (pos != std::string::npos) result.replace(pos, key.size(), value);
    };
    replace("$MWB_AmmoDamage_Poison", Text("$MWB_FusionHUD_MwbPoison", "Poison"));
    replace("$MWB_AmmoDamage_Fire", Text("$MWB_FusionHUD_MwbFire", "Fire"));
    replace("$MWB_AmmoDamage_Energy", Text("$MWB_FusionHUD_MwbEnergy", "Energy"));
    replace("$MWB_AmmoDamage_Frost", Text("$MWB_FusionHUD_MwbFrost", "Frost"));
    replace("$MWB_AmmoDamage_Radiation", Text("$MWB_FusionHUD_MwbRadiation", "Radiation"));
    for (std::size_t pos = 0; (pos = result.find('\n', pos)) != std::string::npos; pos += 5)
        result.replace(pos, 1, "  /  ");
    return result;
}

void Label(ImDrawList& draw, ImVec2 center, const std::string& text, float size, float limit, ImU32 color) {
    auto* font = ImGui::GetFont();
    auto box = font->CalcTextSizeA(size, FLT_MAX, 0, text.c_str());
    if (box.x > limit) {
        size *= limit / box.x;
        box = font->CalcTextSizeA(size, FLT_MAX, 0, text.c_str());
    }
    const ImVec2 origin{center.x - box.x / 2, center.y - box.y / 2};
    if (color != IM_COL32_BLACK) draw.AddText(font, size, {origin.x + 1, origin.y + 1}, IM_COL32_BLACK, text.c_str());
    draw.AddText(font, size, origin, color, text.c_str());
}

struct Wheel final : fusionui::Client {
    std::mutex lock;
    std::vector<Item> items;
    int selected{}, action{}, previous{-1};
    float age{};
    bool registered{}, toggle{}, pointer{};
    std::atomic_bool lostFocus{};
    float lastX{}, lastY{};
    Clock::time_point drawn{};
    std::uint32_t translationGeneration{};
    using RefreshFn = bool (*)();
    RefreshFn refreshSource{};

    void OnFocusChanged(bool focused) override {
        if (!focused) lostFocus = true;
    }

    void OnContextCreated(const fusionui::FrameContext&) override { fusionui::fo4::InitContext(); }

    void Draw(const fusionui::FrameContext& frame) override {
        const auto generation = fusionframework::translations::Generation();
        if (generation != translationGeneration && refreshSource) refreshSource();
        std::scoped_lock guard(lock);
        const int count = static_cast<int>(items.size());
        if (count < 2 || action || !frame.focused || lostFocus) return;
        drawn = Clock::now();
        const float x = frame.width / 2, y = frame.height / 2;
        const float scale = std::min(frame.width / 1280.F, frame.height / 720.F);
        if (scale <= 0) return;
        const auto key = [](ImGuiKey k) { return ImGui::IsKeyPressed(k, false); };
        const auto& io = ImGui::GetIO();
        if (key(ImGuiKey_Escape) || key(ImGuiKey_Tab) || key(ImGuiKey_GamepadFaceRight) || ImGui::IsMouseClicked(1)) {
            action = -1;
            return;
        }
        if (frame.device == fusionui::Device::Gamepad) {
            const int sector = radial::Sector(frame.rightStickX, -frame.rightStickY, .35F, count);
            if (sector >= 0) selected = sector;
        } else if (!pointer || frame.cursorX != lastX || frame.cursorY != lastY) {
            const int sector = radial::Sector(frame.cursorX - x, frame.cursorY - y, 98 * scale, count);
            if (sector >= 0) selected = sector;
            pointer = true;
            lastX = frame.cursorX;
            lastY = frame.cursorY;
        }
        if (io.MouseWheel > 0 || key(ImGuiKey_LeftArrow) || key(ImGuiKey_GamepadDpadLeft)) selected = radial::Step(selected, -1, count);
        if (io.MouseWheel < 0 || key(ImGuiKey_RightArrow) || key(ImGuiKey_GamepadDpadRight)) selected = radial::Step(selected, 1, count);
        if (ImGui::IsMouseClicked(0) || key(ImGuiKey_Space) || key(ImGuiKey_Enter) || key(ImGuiKey_GamepadFaceDown)) action = 1;

        fusionui::icons::Load(frame.d3d);
        namespace art = fusionui::fo76::wheel::art;
        namespace draw = fusionui::fo76::hud::draw;
        namespace fo4 = fusionui::fo4;
        namespace theme = fusionui::fo76::theme;
        const fusionui::screens::wheel::Palette palette;
        const auto ink = theme::Hud(palette.ink), accent = theme::Hud(palette.accent);
        const fusionui::screens::wheel::Palette colors{ink, accent};
        fo4::hud::Begin("##MWB-ammunition", fo4::kFo76Stage);
        art::Disk(1.F);
        age += frame.deltaSeconds;
        const float alpha = art::RingAlpha(age);
        const float half = radial::tau / (2.F * count);
        const float h0 = half - std::min(half * .15F, radial::tau / 24 - art::kHalfIn);
        const float h1 = half - std::min(half * .1F, radial::tau / 24 - art::kHalfOut);
        for (int i = 0; i < count; ++i) {
            auto& item = items[i];
            const bool hot = selected == i;
            item.age = selected != previous && (hot || previous == i) ? 0.F : item.age + frame.deltaSeconds;
            const float theta = radial::Angle(i, count);
            if (item.slot.equipped)
                fo4::Canvas()->AddCircleFilled(art::Polar(art::kWedgeOut + 10.F, theta), fo4::Px(3.5F), accent, 16);
            const float box = std::min(art::kIconBox, art::kIconR * half * 1.4F);
            art::FavoriteSlot(item.slot, theta, hot, item.age, colors, alpha, h0, h1, box);
        }
        previous = selected;
        const auto& item = items[selected];
        fo4::Canvas()->AddCircleFilled(fo4::Stage(art::kDiscX, art::kDiscY), fo4::Px(art::kDiscR), art::Alpha(art::Backer(), .5F), 96);
        art::CenterArt(item.slot, colors, alpha);
        draw::Box(885.9F, 625.6F, 1037.3F, 648.6F, art::Alpha(art::Backer(), .3F * alpha));
        draw::FilteredCaps(fusionui::fo76::kTextShadow, 892.4F, 633.5F, 9.5F,
                           Text("$MWB_FusionHUD_MwbQuantity", "Quantity"), ink, alpha);
        draw::FilteredCaps(fusionui::fo76::kTextShadow, 1030.F, 631.F, 12.F, item.count, accent, alpha, true, fo4::Align::Right);
        const float title = 32.7F * std::min(1.F, 900.F / std::max(1.F, draw::CapsWidth(32.7F, item.slot.name, true)));
        draw::Caps(960, 836, title, item.slot.name, accent, true, fo4::Align::Center, 0, draw::kDrop);
        draw::Caps(960, 885, 18.5F, item.damage, ink, true, fo4::Align::Center, 0, draw::kDrop);
        auto* canvas = fo4::Canvas();
        const int first = canvas->VtxBuffer.Size;
        fusionui::fo76::CornerPlate(Text("$MWB_FusionHUD_MwbAmmoSwitch", "Ammo Switch"));
        for (int i = first; i < canvas->VtxBuffer.Size; ++i)
            canvas->VtxBuffer[i].col = art::Alpha(canvas->VtxBuffer[i].col, alpha);
        const auto select = toggle ? Text("$MWB_FusionHUD_MwbConfirm", "Select") : Text("$MWB_FusionHUD_MwbRelease", "Release to select");
        const auto cancel = Text("$MWB_FusionHUD_MwbCancel", "Cancel");
        const fo4::Hint hints[]{{FUSIONUI_PAD_A, "Space", select.c_str()}, {FUSIONUI_PAD_B, "Tab", cancel.c_str()}};
        fusionui::styles::controls::ScreenHints(hints, ink, false);
        fo4::hud::End();
    }
} wheel;

bool Open(const mwbui::Choice* choices, std::uint32_t n, bool toggle) {
    if (!wheel.registered || !choices || n < 2 || settings::MenuStandby() || fusionui::IsOpen(wheel)) return false;
    std::vector<Item> items;
    int current = 0;
    for (std::uint32_t i = 0; i < n; ++i) {
        const auto& c = choices[i];
        if (c.current) current = static_cast<int>(i);
        auto* ammo = RE::TESForm::GetFormByID<RE::TESAmmo>(c.form);
        if (!ammo) return false;
        const auto tint = itemtint::Colored() ? itemtint::OfGlyph(itemtint::GlyphOf(ammo)) : 0;
        auto art = itemicons::OrStandIn(itemicons::StackRuns(*ammo, nullptr), c.form);
        Item item{{.name = c.name, .icon = "item.type.ammo", .runs = std::move(art), .tint = tint, .equipped = c.current},
                  std::to_string(c.count), Damage(c.damage), c.name, c.damage};
        items.push_back(std::move(item));
    }
    wheel.lostFocus = false;
    if (!fusionui::Open(wheel)) return false;
    std::scoped_lock guard(wheel.lock);
    wheel.items = std::move(items);
    wheel.selected = current;
    wheel.age = 0;
    wheel.previous = -1;
    wheel.toggle = toggle;
    wheel.pointer = false;
    wheel.action = 0;
    wheel.drawn = Clock::now();
    wheel.translationGeneration = fusionframework::translations::Generation();
    return true;
}

int Poll() {
    if (wheel.lostFocus || !fusionui::IsOpen(wheel) || settings::MenuStandby()) return -1;
    std::scoped_lock guard(wheel.lock);
    return Clock::now() - wheel.drawn > 2s ? -1 : wheel.action;
}

int Close(bool confirm) {
    const bool canSelect = confirm && !wheel.lostFocus && fusionui::IsOpen(wheel);
    int selected;
    {
        std::scoped_lock guard(wheel.lock);
        selected = canSelect && wheel.action >= 0 ? wheel.selected : -1;
        wheel.items.clear();
    }
    fusionui::Close(wheel);
    return selected;
}

bool Update(const mwbui::Choice* choices, std::uint32_t n) {
    if (!choices || n < 2 || !fusionui::IsOpen(wheel)) return false;
    std::vector<Item> items;
    items.reserve(n);
    for (std::uint32_t i = 0; i < n; ++i) {
        const auto& c = choices[i];
        auto* ammo = RE::TESForm::GetFormByID<RE::TESAmmo>(c.form);
        if (!ammo) return false;
        const auto tint = itemtint::Colored() ? itemtint::OfGlyph(itemtint::GlyphOf(ammo)) : 0;
        auto art = itemicons::OrStandIn(itemicons::StackRuns(*ammo, nullptr), c.form);
        items.push_back({{.name = c.name, .icon = "item.type.ammo", .runs = std::move(art), .tint = tint, .equipped = c.current},
                         std::to_string(c.count), Damage(c.damage), c.name, c.damage});
    }
    std::scoped_lock guard(wheel.lock);
    wheel.items = std::move(items);
    wheel.translationGeneration = fusionframework::translations::Generation();
    return true;
}
}

void Install() {
    auto* module = GetModuleHandleW(L"MWB.dll");
    if (!module) return;
    fusionframework::translations::Load("ModernWeaponBehavior");
    const auto bind = reinterpret_cast<mwbui::BindV2>(GetProcAddress(module, "MWB_BindFusionHUD_v2"));
    if (!bind) return;
    wheel.registered = fusionui::Register(wheel, {.name = "FusionHUD.MWB", .modal = true, .pausesGame = false, .padPointer = false});
    wheel.refreshSource = reinterpret_cast<Wheel::RefreshFn>(GetProcAddress(module, "MWB_RefreshFusionHUD_v2"));
    static const mwbui::HostV2 host{sizeof(mwbui::HostV2), Active, Weapon, Magazine, Open, Poll, Close, Update};
    spdlog::info("MWB integration v2: bound={}, wheel={}, refresh={}", bind(&host), wheel.registered, wheel.refreshSource != nullptr);
}

void SampleMode(bool automatic, bool hold, float seconds) {
    if (!Active()) return;
    const auto key = inspect::FireModeKey({.automatic = automatic, .holdToCharge = hold, .fullPowerSeconds = seconds});
    auto mode = inspect::StatLabel(key, fusionframework::translations::Translate);
    std::scoped_lock lock(statusLock);
    status.mode = std::move(mode);
}

void Drawing(bool active) {
    if (active) lastFrame.store(Clock::now());
    else if (lastFrame.exchange({}) != Clock::time_point{}) {
        std::scoped_lock lock(statusLock);
        status = {};
        check = {};
    }
}

void Apply(fusionui::screens::hud::Frame& frame) {
    auto& right = frame.right;
    if (!right.ammo || frame.powerArmor) return;
    std::scoped_lock lock(statusLock);
    if (Clock::now() - status.updated > 250ms || status.label.empty()) return;
    right.weaponLabel = status.label;
    if (status.gun && !status.mode.empty()) right.weaponLabel += "   /   " + status.mode;
    if (status.always) frame.fades.ammo = 1.F;
    ApplyCounts(right, status.capacity, status.clip, status.reserve);
}

void DrawCheck(unsigned color) {
    Check view;
    {
        std::scoped_lock lock(statusLock);
        view = check;
    }
    if (view.level < 0 || view.level > 5 || Clock::now() - view.updated > 250ms) return;
    const auto size = ImGui::GetIO().DisplaySize;
    const float scale = std::min(size.x / 1280.F, size.y / 720.F);
    if (scale <= 0) return;
    const float x = std::clamp(view.x * size.x + (view.counter ? -65.F : 28.F) * scale, 28 * scale, size.x - 38 * scale);
    const float y = std::clamp(view.y * size.y, 56 * scale, size.y - 56 * scale);
    auto& draw = *ImGui::GetForegroundDrawList();
    const float w = (view.kind == 1 ? 9.F : view.kind == 3 ? 17.F : 12.F) * scale;
    const float radius = (view.kind == 2 ? 8.F : 2.F) * scale;
    const auto ink = color | IM_COL32_A_MASK;
    draw.AddRectFilled({x-w, y-34*scale}, {x+w, y+34*scale}, IM_COL32(8, 10, 12, 215), radius);
    draw.AddRect({x-w, y-34*scale}, {x+w, y+34*scale}, ink, radius);
    for (int i = 0; i < std::min(4, view.level); ++i) {
        const auto bottom = y + (30 - 16*i) * scale;
        draw.AddRectFilled({x-w+3*scale, bottom-12*scale}, {x+w-3*scale, bottom}, ink);
    }
    if (view.level == 5) Label(draw, {x, y-45*scale}, "+1", 15*scale, 40*scale, ink);
}
}
