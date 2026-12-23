#include "pch.h"
#include "messagebox/QuickConfirm.h"
#include "messagebox/core/QuickConfirmRules.h"
#include "GameIDs.h"
#include "fusionframework/Items.h"
#include "fusionui/fo4/MenuRefs.h"
#include "hud/Settings.h"
#include "lists/Parts.h"

namespace fusionhud::messagebox::quick {
    namespace {
        // The decorated class name of a polymorphic engine object; empty for a class another module (a mod) defines.
        std::string_view GameClass(const void* object) {
            if (!object) return {};
            const auto locator = (*static_cast<const std::uintptr_t* const*>(object))[-1];
            // An x64 CompleteObjectLocator: typeDescriptor RVA at 0x0C, its own RVA at 0x14.
            const auto base = locator - *reinterpret_cast<const std::uint32_t*>(locator + 0x14);
            if (base != reinterpret_cast<std::uintptr_t>(::GetModuleHandleW(nullptr))) return {};
            return reinterpret_cast<const char*>(base + *reinterpret_cast<const std::uint32_t*>(locator + 0x0C) + 0x10);
        }

        bool HoldsItems(const RE::TESObjectREFR* ref) {
            if (!ref) return true;
            if (!ref->inventoryList) return ref->GetObjectReference() && ref->GetObjectReference()->Is(RE::ENUM_FORM_ID::kCONT);
            const RE::BSAutoReadLock lock{ref->inventoryList->rwLock};
            for (const auto& item : ref->inventoryList->data)
                for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get())
                    if (stack->count) return true;
            return false;
        }

        // The workshop callbacks keep their object right after the base's eight bytes (OG 1.10.163 and AE 1.11.240):
        // RequestScrapCallback its handle, RequestStoreCallback a smart pointer.
        Facts FactsOf(Prompt prompt, const void* callback) {
            Facts facts;
            const auto* member = static_cast<const std::byte*>(callback) + 0x10;
            if (prompt == Prompt::WorkshopScrap) facts.holdsItems = HoldsItems(reinterpret_cast<const RE::ObjectRefHandle*>(member)->get().get());
            if (prompt == Prompt::WorkshopStore) facts.holdsItems = HoldsItems(*reinterpret_cast<RE::TESObjectREFR* const*>(member));
            if (prompt == Prompt::TakeAll) {
                const auto container = fusionui::fo4::menurefs::Get<RE::ContainerMenu>();
                // ContainerMenuBase's mode: 1 steal, 2 pickpocket.
                const auto mode = container ? container->menuMode.underlying() : 1;
                facts.stealing = mode == 1 || mode == 2;
            }
            if (prompt == Prompt::ItemScrap) {
                const auto bench = fusionui::fo4::menurefs::Get<RE::ExamineMenu>();
                const auto stack = bench ? itemlocks::ExamineStack(*bench) : std::nullopt;
                if (!stack) return {.locked = true};
                facts.legendary = fusionframework::items::ReadLegendary(stack->object, stack->extra) > 0;
                facts.favorite = stack->extra && stack->extra->GetByType<RE::ExtraFavorite>();
                facts.locked = itemlocks::Locked(stack->object, stack->extra);
            }
            return facts;
        }

        bool Answers(const void* callback) {
            const auto options = Read();
            if (!options.on || !callback) return false;
            const auto prompt = Classify(GameClass(callback));
            return Skips(prompt, options, FactsOf(prompt, callback));
        }
    }

    Options Read() {
        const auto config = settings::Effective();
        return {.on = config->GetBool("MessageBoxes", "bQuickConfirm", false),
                .trading = config->GetBool("MessageBoxes", "bQuickConfirmTrading", true),
                .workbench = config->GetBool("MessageBoxes", "bQuickConfirmWorkbench", true),
                .workshop = config->GetBool("MessageBoxes", "bQuickConfirmWorkshop", true)};
    }

    bool SkipsMessage(RE::IMenu& messageBoxMenu) {
        const auto* message = static_cast<RE::MessageBoxMenu&>(messageBoxMenu).GetCurrentMessage();
        return message && Answers(message->callback.get());
    }

    bool SkipsExamineConfirm() {
        static REL::Relocation<void**> callback{ids::ExamineConfirmMenu::ConfirmCallback};
        return Answers(*callback);
    }
}
