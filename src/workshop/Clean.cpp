#include "pch.h"
#include "workshop/Clean.h"
#include "workshop/Modify.h"
#include "GameIDs.h"
#include "fusionframework/WorkshopJournal.h"

#include <RE/E/ExtraAliasInstanceArray.h>
#include <RE/W/Workshop.h>
#include <RE/W/WorkshopMenu.h>

#include <chrono>

namespace fusionhud::workshop::clean {
    namespace {
        using Clock = std::chrono::steady_clock;

        struct Plan {
            RE::ObjectRefHandle workshop;
            std::string settlement;
            std::vector<RE::ObjectRefHandle> refs;
            Counts counts;
            std::size_t next{};
            std::uint32_t scrapped{};
            bool running{};
        };
        std::optional<Plan> g_plan;

        RE::BGSKeyword* Keyword(RE::TESFormID id) { return RE::TESForm::GetFormByID<RE::BGSKeyword>(id); }

        bool HasItems(const RE::TESObjectREFR& ref) {
            if (!ref.inventoryList) return false;
            const RE::BSAutoReadLock lock{ref.inventoryList->rwLock};
            for (const auto& item : ref.inventoryList->data)
                for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get())
                    if (stack->count) return true;
            return false;
        }

        bool InQuestAlias(const RE::TESObjectREFR& ref) {
            auto* aliases = ref.extraList ? ref.extraList->GetByType<RE::ExtraAliasInstanceArray>() : nullptr;
            if (!aliases) return false;
            const RE::BSAutoReadLock lock{aliases->aliasArrayLock};
            return !aliases->aliasArray.empty();
        }

        const RE::TESObjectREFR* Held() {
            const auto* data = RE::Workshop::GetCurrentPlacementItemData();
            return data && data->isSet ? data->placementItem.get().get() : nullptr;
        }

        Facts FactsOf(RE::TESObjectREFR& ref, RE::TESObjectREFR& workshop, const RE::TESObjectREFR* held) {
            static auto* const workshopItem = Keyword(0x054BA6);       // WorkshopItemKeyword
            static auto* const workshopKeyword = Keyword(0x054BA7);    // WorkshopKeyword
            static auto* const linkContainer = Keyword(0x02682F);      // WorkshopLinkContainer
            static auto* const workshopContainer = Keyword(0x249FC6);  // WorkshopContainerKeyword
            static auto* const powerArmor = Keyword(0x03430B);         // FurnitureTypePowerArmor
            Facts f;
            auto* base = ref.GetObjectReference();
            f.gone = !base || ref.IsDeleted() || ref.IsDisabled() || !ref.Get3D();
            if (f.gone) return f;
            const auto* furniture = base->As<RE::TESFurniture>();
            f.actor = ref.As<RE::Actor>() != nullptr;
            f.workbench = &ref == &workshop || (workshopKeyword && ref.HasKeyword(workshopKeyword)) ||
                          (workshopContainer && ref.HasKeyword(workshopContainer)) || (linkContainer && workshop.GetLinkedRef(linkContainer) == &ref) ||
                          (furniture && furniture->wbData.type != RE::WorkbenchData::Type::kNone);
            f.powerArmor = powerArmor && ref.HasKeyword(powerArmor);
            f.quest = InQuestAlias(ref);
            const auto* owner = workshopItem ? ref.GetLinkedRef(workshopItem) : nullptr;
            f.otherWorkshop = owner && owner != &workshop;
            f.built = owner == &workshop;
            f.strandsItems = base->GetFormType() != RE::ENUM_FORM_ID::kCONT && HasItems(ref);
            f.ownPower = !ref.IsCreated() && RE::PowerUtils::ItemIsPowerConnection(&ref);
            f.held = &ref == held;
            if (Protected(f)) return f;
            static REL::Relocation<bool (*)(const RE::TESObjectREFR&, bool)> canScrap{ids::Workshop::WorkshopCanScrapRef};
            static REL::Relocation<bool (*)(const RE::TESObjectREFR&, const RE::TESObjectREFR&)> within{ids::Workshop::IsReferenceWithinBuildableArea};
            f.scrappable = canScrap(ref, false);
            f.inBuildArea = f.scrappable && within(workshop, ref);
            return f;
        }

        std::string SettlementName(RE::TESObjectREFR& workshop) {
            if (const auto* location = workshop.GetCurrentLocation())
                if (const auto name = RE::TESFullName::GetFullName(*location); !name.empty()) return std::string(name);
            const char* name = workshop.GetDisplayFullName();
            return name ? name : "";
        }

        void Finish() {
            if (!g_plan) return;
            const auto& plan = *g_plan;
            if (plan.running) {
                modify::RecordUndo();
                const auto total = plan.counts.Total();
                const auto text = plan.next >= plan.refs.size()
                                      ? std::vformat(fusionhud::i18n::Text("$FusionHUD_CleanDone", "Scrapped {0} objects."), std::make_format_args(plan.scrapped))
                                      : std::vformat(fusionhud::i18n::Text("$FusionHUD_CleanStopped", "Clean Workshop stopped: scrapped {0} of {1} objects."),
                                                     std::make_format_args(plan.scrapped, total));
                RE::SendHUDMessage::ShowHUDMessage(text.c_str(), nullptr, false, false);
                spdlog::info("workshop clean: scrapped {} of {} listed ({} built, {} found)", plan.scrapped, plan.refs.size(), plan.counts.built,
                             plan.counts.found);
            }
            g_plan.reset();
        }
    }

    Counts Ask(RE::TESObjectREFR& workshop) {
        g_plan.reset();
        auto* tes = RE::TES::GetSingleton();
        if (!tes) return {};
        Plan plan{.workshop = workshop.GetHandle(), .settlement = SettlementName(workshop)};
        const auto* held = Held();
        const auto started = Clock::now();
        std::uint32_t seen{};
        // The cells FO4's own workshop mode treats as the settlement: the interior, or the attached grid and the sky cell.
        tes->ForEachReference([&](RE::TESObjectREFR* ref) {
            ++seen;
            if (const auto verdict = ref ? Judge(FactsOf(*ref, workshop, held)) : Verdict::Keep; verdict != Verdict::Keep) {
                plan.refs.push_back(ref->GetHandle());
                plan.counts.Add(verdict);
            }
            return RE::BSContainer::ForEachResult::kContinue;
        });
        spdlog::info("workshop clean: {:08X} ({}) lists {} built and {} found of {} references in {:.1f} ms", workshop.GetFormID(), plan.settlement,
                     plan.counts.built, plan.counts.found, seen, std::chrono::duration<double, std::milli>(Clock::now() - started).count());
        const auto counts = plan.counts;
        if (counts.Total()) g_plan = std::move(plan);
        else
            RE::SendHUDMessage::ShowHUDMessage(
                std::vformat(fusionhud::i18n::Text("$FusionHUD_CleanNothing", "Nothing in {0} can be scrapped."), std::make_format_args(plan.settlement)).c_str(),
                nullptr, false, false);
        return counts;
    }

    std::string Asking() { return g_plan && !g_plan->running ? Question(g_plan->settlement, g_plan->counts) : std::string{}; }

    void Drop() {
        if (g_plan && !g_plan->running) g_plan.reset();
    }

    void Start() {
        if (!g_plan || g_plan->running) return;
        g_plan->running = true;
        // A clean leaves no undo: found clutter can never be built back, and rebuilding the rest would charge it all again.
        // Recording stops for the clean and starts again empty.
        fusionframework::workshop::journal::SetLimit(0);
        RE::UIUtils::PlayMenuSound("UIWorkshopModeItemScrapGeneric");
        spdlog::info("workshop clean: started on {} objects", g_plan->refs.size());
    }

    bool Running() { return g_plan && g_plan->running; }

    std::string Progress() {
        if (!Running()) return {};
        const auto done = static_cast<std::uint32_t>(g_plan->next), total = static_cast<std::uint32_t>(g_plan->refs.size());
        return std::vformat(fusionhud::i18n::Text("$FusionHUD_CleanProgress", "Scrapping {0} of {1}..."), std::make_format_args(done, total));
    }

    void Tick(RE::TESObjectREFR* current) {
        if (!Running()) return;
        auto& plan = *g_plan;
        const auto workshop = plan.workshop.get();
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!workshop || workshop.get() != current || !player || !player->parentCell) return Finish();
        static REL::Relocation<void (*)(const RE::Workshop::ContextData&, RE::NiPointer<RE::TESObjectREFR>&, void*)> scrap{RE::ID::Workshop::ScrapReference};
        const RE::Workshop::ContextData context(player);
        // FO4 notes each emptied container on the HUD, one notice after another; the question already said where items go.
        auto* settings = RE::GameSettingCollection::GetSingleton();
        auto* notice = settings ? settings->GetSetting("sWorkshopContainerContentsTransferred") : nullptr;
        char* const shown = notice ? const_cast<char*>(notice->GetString().data()) : nullptr;
        static char quiet[] = "";
        if (notice) notice->SetString(quiet);
        const auto* held = Held();
        const auto started = Clock::now();
        std::uint32_t tried{}, scrapped{};
        while (plan.next < plan.refs.size() && MoreThisFrame(tried, std::chrono::duration<double, std::milli>(Clock::now() - started).count())) {
            ++tried;
            // Checked again: scrapping an object takes its wires with it, and the player may have picked one up since.
            auto ref = plan.refs[plan.next++].get();
            if (!ref || Judge(FactsOf(*ref, *workshop, held)) == Verdict::Keep) continue;
            scrap(context, ref, nullptr);
            ++scrapped;
        }
        if (notice) notice->SetString(shown);
        plan.scrapped += scrapped;
        if (scrapped) RE::BSUIMessageData::SendUIStringMessage(RE::WorkshopMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kUserEvent, "ItemScrapped");
        if (plan.next >= plan.refs.size()) Finish();
    }

    void Stop() { Finish(); }
}
