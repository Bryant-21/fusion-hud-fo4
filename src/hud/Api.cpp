#include "pch.h"
#include "fusionhud/Abi.h"
#include "fusionhud/Codec.h"
#include "fusionhud/QuickLootPlace.h"
#include "core/StockNotices.h"
#include "hud/Currency.h"
#include "hud/ItemIcons.h"
#include "hud/Providers.h"
#include "hud/Rewards.h"
#include "hud/StatusHud.h"
#include "death/DeathScreen.h"
#include "exchange/Exchange.h"
#include "repair/Repair.h"
#include "loading/LoadScreen.h"
#include "inspect/Inspect.h"
#include "lists/Lists.h"
#include "lists/Parts.h"
#include "lists/Typing.h"
#include "pipboy/Pipboy.h"
#include "transfer/Preview.h"
#include "workshop/BuildCamera.h"
#include "workshop/Icons.h"
#include "workshop/Workshop.h"

#include <algorithm>
#include <cstring>

namespace {
    int32_t RegisterProvider(const FUSIONHUD_Provider* provider) {
        const bool ok = fusionhud::providers::Register(provider);
        if (ok) spdlog::info("provider registered: {} (priority {})", provider->name, provider->priority);
        else spdlog::warn("a malformed provider was refused");
        return ok;
    }

    void UnregisterProvider(const char* name) {
        fusionhud::providers::Unregister(name);
        if (name) spdlog::info("provider unregistered: {}", name);
    }

    int32_t FrameDrawing() { return fusionhud::statushud::IsReady(); }

    uint32_t ObjectiveText(uint32_t handle, char* out, uint32_t capacity) {
        const auto text = fusionhud::statushud::FloatingObjectiveText(handle);
        if (out && capacity) {
            const auto copied = std::min<std::size_t>(text.size(), capacity - 1);
            std::memcpy(out, text.data(), copied);
            out[copied] = '\0';
        }
        return static_cast<uint32_t>(text.size());
    }

    float RewardLife(const FUSIONHUD_Reward* reward) {
        auto copy = fusionhud::codec::From(reward);
        if (!copy) return 0.0F;
        const auto kind = copy->kind;
        const auto shown = fusionhud::rewards::Present(std::move(*copy), fusionhud::rewards::Current());
        return fusionhud::notices::ProviderNoticeLife(kind, fusionhud::statushud::StockQuestNotices(),
                                                      shown.banner ? fusionui::screens::hud::RewardLife(*shown.banner) : 0.0F);
    }

    int32_t RewardsShown() { return fusionhud::statushud::RewardsShown(); }

    float ChallengeLife() { return fusionui::screens::hud::ChallengeFlyoutLife(); }

    uint32_t NewItems(uint32_t* out, uint32_t capacity) { return fusionhud::pipboy::NewItems(out, capacity); }

    int32_t InspectCard() { return fusionhud::inspect::Enabled(); }

    int32_t WorkshopMenu() { return fusionhud::workshop::Active(); }

    int32_t WorkshopPlacing() { return fusionhud::workshop::modify::Placing(); }

    int32_t WorkshopCamera() { return fusionhud::workshop::camera::IsActive(); }
    const char* WorkshopThumbnail(const void* form) {
        static std::string file;
        file = fusionhud::workshop::icons::Thumbnail(static_cast<const RE::TESForm*>(form));
        return file.empty() ? nullptr : file.c_str();
    }

    int32_t DeathScreen() { return fusionhud::death::Enabled(); }

    int32_t LoadScreen() { return fusionhud::loading::Enabled(); }

    uint32_t ItemIconKey(const void* object, const void* extra, int32_t request, char* out, uint32_t capacity) {
        auto* item = static_cast<RE::TESBoundObject*>(const_cast<void*>(object));
        const auto key = item ? fusionhud::itemicons::Key(*item, static_cast<const RE::ExtraDataList*>(extra), request != 0) : std::string{};
        if (out && capacity) {
            const auto copied = std::min<std::size_t>(key.size(), capacity - 1);
            std::memcpy(out, key.data(), copied);
            out[copied] = '\0';
        }
        return static_cast<uint32_t>(key.size());
    }

    void ItemIcon(const char* key, uint32_t grid, FUSIONHUD_Icon* out) {
        thread_local std::vector<FUSIONHUD_IconRun> runs;
        if (!key || !out || out->size < sizeof(FUSIONHUD_Icon)) return;
        const auto found = fusionhud::itemicons::Find(key, static_cast<int>(grid));
        if (!found.known) return;
        if (found.pending) {
            out->pending = 1;
            out->set |= FUSIONHUD_ICON_PENDING;
            return;
        }
        runs.clear();
        for (const auto& run : found.runs) runs.push_back({run.x, run.y, run.length, run.alpha});
        out->grid = grid == 128 ? 128 : 64;
        out->count = static_cast<uint32_t>(runs.size());
        out->runs = runs.data();
        out->set |= FUSIONHUD_ICON_RUNS;
    }

    uint64_t ItemIconRevision() { return fusionhud::itemicons::Revision(); }

    int32_t ItemLocked(const void* object, const void* extra) {
        return fusionhud::itemlocks::Locked(static_cast<const RE::TESBoundObject*>(object), static_cast<const RE::ExtraDataList*>(extra));
    }

    void ImportItemLocks(const uint32_t* triples, uint32_t count) { fusionhud::itemlocks::Import(triples, count); }

    void ListOptions(FUSIONHUD_ListOptions* out) {
        if (!out || out->size < sizeof(uint32_t)) return;
        const auto options = fusionhud::lists::Settings();
        FUSIONHUD_ListOptions full{sizeof(FUSIONHUD_ListOptions), options.enabled, true, options.icons, options.iconColors,
                                   options.search, options.pipboy, options.container, options.trade, options.quickLoot,
                                   static_cast<int32_t>(options.sort), options.descending, options.remember};
        // A caller built against a shorter struct gets the fields it has.
        const auto size = out->size;
        std::memcpy(out, &full, std::min<std::size_t>(size, sizeof(full)));
        out->size = size;
    }

    void QuickLootTakeSelected(void* model) { fusionhud::quickloot::TakeSelected(model); }

    using fusionhud::transfer::Preview;
    void* PreviewCreate() { return new Preview(); }
    void PreviewDestroy(void* preview) { delete static_cast<Preview*>(preview); }
    int32_t PreviewShow(void* preview, const void* object, const void* extra, float x, float y, float screenSize, const char* renderer,
                        int32_t depth, int32_t postAA) {
        if (!preview || !object || !renderer) return 0;
        // A preview up while the icon renderer works loses its model for good; nothing else ticks that queue in standby.
        if (fusionhud::itemicons::Rendering()) {
            static_cast<Preview*>(preview)->Close();
            fusionhud::itemicons::Tick();
            return 0;
        }
        return static_cast<Preview*>(preview)->Show(static_cast<RE::TESBoundObject*>(const_cast<void*>(object)),
                                                    static_cast<const RE::ExtraDataList*>(extra), x, y, renderer,
                                                    static_cast<RE::UI_DEPTH_PRIORITY>(depth), screenSize, postAA != 0);
    }
    void PreviewDisplay(void* preview) {
        if (preview) static_cast<Preview*>(preview)->Display();
    }
    void PreviewHide(void* preview) {
        if (preview) static_cast<Preview*>(preview)->Hide();
    }
    void PreviewClose(void* preview) {
        if (preview) static_cast<Preview*>(preview)->Close();
    }
    void* PreviewModel(void* preview, const void* object, const void* extra, const char* renderer) {
        if (!preview || !object || !renderer) return nullptr;
        return static_cast<Preview*>(preview)->PollModel(static_cast<RE::TESBoundObject*>(const_cast<void*>(object)),
                                                         static_cast<const RE::ExtraDataList*>(extra), renderer);
    }

    int32_t PipboySelection(FUSIONHUD_PipboySelection* out) {
        if (!out || out->size < sizeof(FUSIONHUD_PipboySelection) ||
            fusionhud::lists::typing::Active(fusionhud::lists::typing::Target::Pipboy))
            return 0;
        const auto stack = fusionhud::itemlocks::PipboyStack();
        if (!stack) return 0;
        out->object = stack->object;
        out->extra = stack->extra;
        out->stackIndex = stack->stackIndex;
        return 1;
    }

    void CurrencyChange(const char* icon, uint32_t before, uint32_t after, int32_t separate, const void* appearSound,
                        const void* disappearSound) {
        if (icon && *icon) fusionhud::currency::Report({icon, before, after, 0, 0, appearSound, disappearSound}, separate != 0);
    }

    constexpr FUSIONHUD_Api kApi{sizeof(FUSIONHUD_Api), FUSIONHUD_ABI_VERSION, RegisterProvider, UnregisterProvider, FrameDrawing,
                                 ObjectiveText, RewardLife, ChallengeLife, NewItems, InspectCard, WorkshopMenu,
                                 DeathScreen, LoadScreen, RewardsShown, ItemIconKey, ItemIcon, ItemIconRevision,
                                 ItemLocked, ImportItemLocks, ListOptions, QuickLootTakeSelected,
                                 fusionhud::exchange::Show, fusionhud::exchange::Hide, PreviewCreate, PreviewDestroy, PreviewShow,
                                 PreviewDisplay, PreviewHide, PreviewClose, PreviewModel, WorkshopPlacing, WorkshopCamera,
                                 WorkshopThumbnail, PipboySelection, fusionhud::repair::Show, fusionhud::repair::Hide,
                                 CurrencyChange, sizeof(FUSIONHUD_RepairFrame)};
}

namespace fusionhud {
    bool DllsReady();
}

// Null while FusionFramework.dll is missing: the API's calls draw through them.
extern "C" __declspec(dllexport) const FUSIONHUD_Api* FUSIONHUD_GetApi() { return fusionhud::DllsReady() ? &kApi : nullptr; }

extern "C" __declspec(dllexport) void FUSIONHUD_QuickLootPlace(float* x, float* y) {
    if (!x || !y) return;
    // Its place is in screen pixels of the drawing context: called from anywhere else there is none to measure.
    if (!fusionhud::DllsReady() || !ImGui::GetCurrentContext()) {
        *x = *y = 0;
        return;
    }
    const auto lists = fusionhud::lists::Settings();
    const bool below = lists.quickLootComponents != "inline" && lists.quickLootComponents != "selected";
    const auto at = fusionhud::quicklootplace::ScreenTopLeft({lists.quickLootRows, below, lists.iconScale});
    *x = at.x;
    *y = at.y;
}
