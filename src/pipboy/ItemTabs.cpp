#include "pch.h"
#include "GameIDs.h"
#include "pipboy/Parts.h"
#include "pipboy/core/DataTabOrder.h"
#include "pipboy/core/InvTabOrder.h"
#include "pipboy/core/ProviderTabs.h"

#include <cstring>
#include <mutex>
#include <optional>

namespace fusionhud::pipboy::itemtabs {
namespace {
namespace core = pipboy::core;
using Value = Scaleform::GFx::Value;
using Params = Scaleform::GFx::FunctionHandler::Params;
using CallFn = void (*)(RE::PipboyMenu*, const Params&);
using RotaryHapticFn = void (*)(void*, std::uint32_t, std::uint32_t);
using PlaySoundFn = void (*)(const char*);

struct State {
    std::optional<core::InvLayout> layout;
    core::TabRef current;
    core::TabMemory memory;
    core::TabOwners owners;
};

CallFn g_originalCall{};
std::mutex g_mutex;
State g_state;
std::vector<std::uint32_t> g_dataLayout;
std::uint32_t g_dataCurrent{};
bool g_armed = false;
bool g_warnedRotaryMismatch = false;
// Set right before forwarding an ITEM onNewTab and read (once) by the rotary call-site thunks;
// always touched on the same synchronous call stack, so it needs no lock.
std::optional<core::Direction> g_rotary;

std::uint32_t ReadUInt(const Value& value, std::uint32_t fallback)
{
    if (value.IsUInt()) return value.GetUInt();
    if (value.IsInt()) return static_cast<std::uint32_t>(value.GetInt());
    if (value.IsNumber()) return static_cast<std::uint32_t>(value.GetNumber());
    return fallback;
}

std::uint32_t CurrentPage(RE::PipboyMenu* self)
{
    Value page;
    if (!self || !self->dataObj.IsObject() || !self->dataObj.GetMember("CurrentPage", &page))
        return 0xFFFFFFFFu;
    return ReadUInt(page, 0xFFFFFFFFu);
}

bool Calls(std::uintptr_t site, std::uintptr_t target)
{
    std::int32_t displacement{};
    std::memcpy(&displacement, reinterpret_cast<const void*>(site + 1), sizeof(displacement));
    return *reinterpret_cast<const std::uint8_t*>(site) == 0xE8 && site + 5 + displacement == target;
}

// Both rotary call sites (Right and Left) land here: the engine's own comparison is E-only, so it is unreliable across
// a D-space cluster jump like NEW->WEAPONS; the true direction is g_rotary, computed in D-space by CallHook.
void RotaryHapticThunk(void* self_, std::uint32_t soundId, std::uint32_t arg3)
{
    static REL::Relocation<RotaryHapticFn> original{RE::ID::PlayerControls::DoAction};
    if (g_rotary) soundId = *g_rotary == core::Direction::Right ? 0x82u : 0x83u;
    original.get()(self_, soundId, arg3);
}

void PlaySoundThunk(const char* name)
{
    static REL::Relocation<PlaySoundFn> original{RE::ID::UIUtils::PlayPipboySound};
    if (g_rotary)
        name = *g_rotary == core::Direction::Right ? "UIPipBoyRotaryHorizontalRight" : "UIPipBoyRotaryHorizontalLeft";
    original.get()(name);
}

// Three byte-verified write_call<5> thunks inside PipboyMenu::Call. Skips (logs once, leaves the three calls
// untouched) on any runtime whose bytes don't match either offset table.
void InstallRotaryThunks()
{
    static REL::Trampoline trampoline{"FusionHUD_PipboyRotary"};
    REL::Relocation<std::uintptr_t> call{ids::PipboyMenu::Call};
    REL::Relocation<std::uintptr_t> haptic{RE::ID::PlayerControls::DoAction};
    REL::Relocation<std::uintptr_t> playSound{RE::ID::UIUtils::PlayPipboySound};
    const auto site = [](std::ptrdiff_t og, std::ptrdiff_t ng, std::ptrdiff_t ae) {
        return REX::FModule::IsRuntimeOG() ? og : REX::FModule::IsRuntimeNG() ? ng : ae;
    };
    const auto rightSite = call.address() + site(0x369, 0x4E4, 0x4D9);
    const auto leftSite = call.address() + site(0x37C, 0x4F7, 0x4EC);
    const auto soundSite = call.address() + site(0x388, 0x503, 0x4F8);
    if (!Calls(rightSite, haptic.address()) || !Calls(leftSite, haptic.address()) ||
        !Calls(soundSite, playSound.address())) {
        if (!g_warnedRotaryMismatch) {
            g_warnedRotaryMismatch = true;
            spdlog::error("Pip-Boy tabs: rotary call sites differ from the verified runtime; "
                          "sound/haptic direction left to the engine");
        }
        return;
    }
    trampoline.create(64);
    trampoline.write_call<5>(rightSite, &RotaryHapticThunk);
    trampoline.write_call<5>(leftSite, &RotaryHapticThunk);
    trampoline.write_call<5>(soundSite, &PlaySoundThunk);
    spdlog::info("Pip-Boy tabs: rotary call sites patched");
}

void ForwardTab(RE::PipboyMenu* self, const Params& params, std::uint32_t previousD, std::uint32_t d, std::uint32_t e)
{
    g_rotary = core::DirectionOf(previousD, d);
    const Value forwarded(e);
    Params copy = params;
    copy.args = const_cast<Value*>(&forwarded);
    g_originalCall(self, copy);
    g_rotary.reset();
}

void CallHook(RE::PipboyMenu* self, const Params& params)
{
    const auto functionID = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(params.userData));
    const bool numericArg = params.argCount == 1 && params.args &&
                            (params.args[0].IsUInt() || params.args[0].IsInt() || params.args[0].IsNumber());
    const auto page = CurrentPage(self);
    if (page == core::kDataPage && functionID == core::kOnNewTabFunctionID && numericArg) {
        const auto d = ReadUInt(params.args[0], 0);
        std::uint32_t previousD{};
        std::uint32_t e{};
        {
            std::lock_guard lock(g_mutex);
            if (g_dataLayout.empty()) {
                g_originalCall(self, params);
                return;
            }
            static REL::Relocation<std::uint32_t*> currentTabPerPage{ids::PipboyMenu::CurrentTabPerPage};
            previousD = core::DataDisplayFor(g_dataLayout, g_dataCurrent, currentTabPerPage.get()[core::kDataPage]);
            e = core::DataEngineTabFor(g_dataLayout, d);
            g_dataCurrent = d;
        }
        ForwardTab(self, params, previousD, d, e);
        return;
    }
    if (page != core::kItemPage) {
        g_originalCall(self, params);
        return;
    }

    if (functionID == core::kOnNewTabFunctionID && numericArg) {
        const auto d = ReadUInt(params.args[0], 0);
        std::uint32_t e{};
        std::uint32_t previousD{};
        {
            std::lock_guard lock(g_mutex);
            const core::InvLayout* layoutPtr = g_state.layout ? &*g_state.layout : nullptr;
            static REL::Relocation<std::uint32_t*> currentTabPerPage{ids::PipboyMenu::CurrentTabPerPage};
            previousD = core::DisplayFor(layoutPtr, g_state.current, currentTabPerPage.get()[core::kItemPage]);
            e = core::EngineTabFor(layoutPtr, d);
            const auto next = core::TabRefFor(layoutPtr, d);
            if (!next.IsForeign()) {
                static REL::Relocation<std::int32_t*> storedSelections{ids::PipboyMenu::StoredSelections};
                static REL::Relocation<std::uint32_t*> sortModePerTab{ids::PipboyMenu::SortModePerTab};
                core::ClaimSlot(g_state.memory, g_state.owners, e, next.id,
                                &storedSelections.get()[e], &sortModePerTab.get()[e]);
            }
            g_state.current = next;
        }
        ForwardTab(self, params, previousD, d, e);
        return;
    }

    g_originalCall(self, params);
}
}

bool Install()
{
    if (g_armed) return true;
    ArmAndWrite(REL::Relocation<std::uintptr_t>{RE::VTABLE::PipboyMenu[0]}, 0x01, g_originalCall, CallHook);
    if (!g_originalCall) {
        spdlog::error("Pip-Boy tabs: PipboyMenu::Call vfunc write failed; ITEM tabs disabled");
        return false;
    }
    g_armed = true;
    InstallRotaryThunks();
    spdlog::info("Pip-Boy tabs: ITEM tab boundary installed");
    return true;
}

bool Armed() { return g_armed; }

bool RegisterLayout(const std::vector<std::uint32_t>& ids, const std::vector<std::uint32_t>& engineTabs)
{
    core::InvLayout layout{ids, engineTabs};
    if (!core::ValidateLayout(layout)) return false;
    std::lock_guard lock(g_mutex);
    g_state.layout = std::move(layout);
    return true;
}

void ClearLayout()
{
    std::lock_guard lock(g_mutex);
    g_state.layout.reset();
}

int DisplayTab()
{
    std::lock_guard lock(g_mutex);
    if (!g_state.layout) return -1;
    static REL::Relocation<std::uint32_t*> currentTabPerPage{ids::PipboyMenu::CurrentTabPerPage};
    const auto engineTab = currentTabPerPage.get()[core::kItemPage];
    return static_cast<int>(core::DisplayFor(&*g_state.layout, g_state.current, engineTab));
}

bool ProviderTabShown()
{
    const int shown = DisplayTab();
    std::lock_guard lock(g_mutex);
    return shown >= 0 && g_state.layout && static_cast<std::size_t>(shown) < g_state.layout->Size() &&
           g_state.layout->ids[static_cast<std::size_t>(shown)] >= core::kInvTabFirstId;
}

bool RegisterDataLayout(const std::vector<std::uint32_t>& engineTabs)
{
    if (!core::ValidateDataLayout(engineTabs)) return false;
    std::lock_guard lock(g_mutex);
    g_dataLayout = engineTabs;
    return true;
}

void ClearDataLayout()
{
    std::lock_guard lock(g_mutex);
    g_dataLayout.clear();
}

int DataDisplayTab()
{
    std::lock_guard lock(g_mutex);
    if (g_dataLayout.empty()) return -1;
    static REL::Relocation<std::uint32_t*> currentTabPerPage{ids::PipboyMenu::CurrentTabPerPage};
    g_dataCurrent = core::DataDisplayFor(g_dataLayout, g_dataCurrent, currentTabPerPage.get()[core::kDataPage]);
    return static_cast<int>(g_dataCurrent);
}

void BeforeLoad()
{
    std::lock_guard lock(g_mutex);
    g_dataCurrent = 0;
    g_state.layout.reset();
    g_state.current = core::TabRef{};
    g_state.memory.ClearSelections();
}
}
