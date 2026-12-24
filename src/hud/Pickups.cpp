#include "pch.h"
#include "hud/Pickups.h"
#include "hud/Pull.h"
#include "hud/Rewards.h"
#include "hud/Settings.h"
#include "hud/StatusHud.h"
#include "hud/Style.h"
#include "inspect/Inspect.h"
#include "GameIDs.h"
#include "fusionframework/Api.h"
#include "fusionframework/Hooks.h"
#include "fusionframework/Items.h"
#include "fusionframework/contracts/B21Legendary.h"
#include "lists/ItemSorter.h"

#include <RE/B/BGSInventoryInterface.h>
#include <RE/I/InventoryInterface.h>

#include <algorithm>
#include <cmath>
#include <deque>
#include <mutex>

namespace fusionhud::pickups {
    namespace {
        namespace hud = fusionui::screens::hud;
        using Show = void (*)(const RE::ObjectRefHandle&, const RE::InventoryInterface::Handle&, std::uint32_t, bool, bool, bool);

        struct Pickup {
            std::uint32_t id{};
            std::string title;
            std::vector<std::string> lines;
            std::string grant;  // a magazine's perk, a bobblehead's bonus
            int stars{}, count{1};
            bool fresh{};    // FO4 flags the item new: the banner's NEW! header
            bool labeled{};  // the title went through the providers' label (UI thread)
            RE::TESBoundObject* object{};
            RE::BSTSmartPointer<RE::ExtraDataList> extra;
            float age{};
        };

        std::mutex mutex;
        std::deque<Pickup> queue;
        std::uint32_t sequence{};
        Show originalShow{};

        hud::Reward Facts(const Pickup& row) {
            return {.kind = hud::RewardKind::Item, .header = row.fresh ? "$NEW" : "", .title = row.title, .lines = row.lines,
                    .stars = row.stars, .description = row.grant, .age = row.age, .id = row.id, .form = row.object, .extra = row.extra.get(), .count = row.count};
        }

        // Game thread. Stars and effect lines are read now, while the stack is the one picked up.
        bool Add(RE::TESBoundObject* object, RE::BSTSmartPointer<RE::ExtraDataList> extra, const char* title, int count, bool fresh) {
            if (!object || !title || !*title) return false;
            Pickup row{.title = title, .count = std::max(count, 1), .fresh = fresh, .object = object, .extra = std::move(extra)};
            auto legendary = fusionframework::items::Legendary(object, row.extra.get());
            row.stars = legendary.stars;
            // Starred effects by slot, then the unstarred lines (unique bonuses).
            std::ranges::stable_sort(legendary.effects, {}, [](const auto& effect) { return effect.stars == 0 ? 6 : effect.stars; });
            for (auto& effect : legendary.effects) row.lines.push_back(std::move(effect.text));
            row.grant = inspect::Grant(*object).second;
            std::scoped_lock lock(mutex);
            if (std::ranges::any_of(queue, [&](const Pickup& queued) { return queued.object == object && queued.extra.get() == row.extra.get(); }))
                return true;
            if (queue.size() >= 32) return false;
            row.id = ++sequence;
            queue.push_back(std::move(row));
            return true;
        }

        bool QueueFeatured(const RE::ObjectRefHandle& owner, const RE::InventoryInterface::Handle& handle, std::uint32_t stackID, bool fresh) {
            const auto reference = owner.get();
            auto* inventory = reference ? reference->inventoryList : nullptr;
            auto* api = RE::BGSInventoryInterface::GetSingleton();
            if (!inventory || !api) return false;
            {
                RE::BSAutoReadLock lock{inventory->rwLock};
                const auto* item = api->RequestInventoryItem(handle.id);
                auto* stack = item ? item->stackData.get() : nullptr;
                for (std::uint32_t i = 0; stack && i < stackID; ++i) stack = stack->nextStack.get();
                if (!item || !item->object || !stack || !stack->count ||
                    !Add(item->object, stack->extra, item->GetDisplayFullName(stackID), static_cast<int>(stack->count), fresh))
                    return false;
            }
            // FO4 marks a featured stack seen when its Inspect closes (~ExamineMenu); unmarked, the next pickup of the same
            // base reports this stack again. Outside the inventory lock: the mark writes the stack.
            using Taken = void (*)(RE::BGSInventoryInterface*, const std::uint32_t&, std::uint32_t);
            static REL::Relocation<Taken> taken{ids::Inspect::SetPlayerHasTakenStack};
            taken(api, handle.id, stackID);
            return true;
        }

        // ExamineMenu::ShowInspectMenu: `featured` is FO4's popup for a legendary or unique item, bobblehead or magazine just
        // picked up. Fusion HUD's own calls (Transfer, the favorites wheel) are never featured.
        void ShowInspect(const RE::ObjectRefHandle& owner, const RE::InventoryInterface::Handle& handle, std::uint32_t stackID,
                         bool single, bool featured, bool fresh) {
            if (featured && !settings::Standby() && rewards::Current() == rewards::Presentation::Banner && statushud::RewardsShown() &&
                QueueFeatured(owner, handle, stackID, fresh)) {
                spdlog::info("reward banner: featured pickup (stack {}) shows as Fusion HUD's banner", stackID);
                return;
            }
            originalShow(owner, handle, stackID, single, featured, fresh);
        }

        // B21_Legendary added a generated legendary item straight to the player: no pickup, so no FO4 popup either. With
        // sRewardPresentation traditional the banner becomes FO4's "<item> added" line.
        void Granted(RE::TESBoundObject* object, const RE::ExtraDataList* extra) {
            if (!object || settings::Standby()) return;
            RE::BGSInventoryItem view;
            view.object = object;
            Add(object, RE::BSTSmartPointer<RE::ExtraDataList>{const_cast<RE::ExtraDataList*>(extra)}, view.GetDisplayFullName(extra), 1, false);
        }
    }

    void Install() {
        if (!fusionframework::hooks::Install(
                {ids::Inspect::ShowInspectMenu, reinterpret_cast<void*>(&ShowInspect), reinterpret_cast<void**>(&originalShow)}, "reward banner"))
            spdlog::error("reward banner: featured pickups keep FO4's Inspect popup (hook unavailable)");
        static const B21Legendary_Provider provider{.size = sizeof(B21Legendary_Provider), .itemGranted = Granted};
        const auto* legendary = fusionframework::api::Find<B21Legendary_Api>(kB21LegendaryApi);
        if (FUSIONFRAMEWORK_API_HAS(legendary, addProvider) && legendary->addProvider) legendary->addProvider(&provider);
        spdlog::info("reward banner: featured pickups{} ([Notifications] sRewardPresentation)",
                     legendary ? " and B21_Legendary grants" : "");
    }

    void Clear() {
        std::scoped_lock lock(mutex);
        queue.clear();
    }

    std::optional<hud::Reward> Advance(float delta, bool gameplay) {
        std::scoped_lock lock(mutex);
        if (queue.empty()) return std::nullopt;
        auto& row = queue.front();
        if (!std::exchange(row.labeled, true)) row.title = itemsorter::Of(nullptr, pull::LabelOf(row.title).text).name;
        auto facts = Facts(row);
        const auto shown = rewards::Present(facts, rewards::Current(), true);
        const float life = shown.banner ? hud::RewardLife(*shown.banner, style::Family()) : 0.0F;
        // Checked before it ages, so a traditional pickup line gets its one frame to post.
        if (row.age > life) {
            queue.pop_front();
            return std::nullopt;
        }
        if (gameplay && std::isfinite(delta)) row.age += std::clamp(delta, 0.0F, 0.1F);
        return facts;
    }
}
