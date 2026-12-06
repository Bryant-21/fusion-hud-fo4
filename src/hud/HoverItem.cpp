#include "pch.h"
#include "hud/HoverItem.h"
#include "hud/ItemIcons.h"
#include "core/HoverCardRules.h"
#include "hud/ItemTint.h"
#include "hud/Pull.h"
#include "lists/ItemSorter.h"
#include "lists/Lists.h"
#include "GameIDs.h"

#include <RE/B/BGSObjectInstance.h>
#include <RE/E/ExtraInstanceData.h>
#include <RE/T/TESValueForm.h>
#include <RE/T/TESWeightForm.h>

#include <cmath>

namespace fusionhud::hoveritem {
    namespace {
        namespace hud = fusionui::screens::hud;

        RE::NiPointer<RE::TESObjectREFR> Pick() {
            static REL::Relocation<void**> caster{ids::ViewCaster::Singleton};
            static REL::Relocation<RE::ObjectRefHandle* (*)(void*, RE::ObjectRefHandle*)> pick{ids::ViewCaster::QActivatePickRef};
            if (!*caster) return {};
            RE::ObjectRefHandle handle;
            return pick(*caster, &handle)->get();
        }

        bool Item(const RE::TESBoundObject& object) {
            using Type = RE::ENUM_FORM_ID;
            return object.Is(Type::kWEAP, Type::kARMO, Type::kAMMO, Type::kALCH, Type::kINGR, Type::kMISC, Type::kBOOK, Type::kNOTE,
                             Type::kKEYM, Type::kSLGM);
        }

        // The reference's instance data: its ExtraInstanceData, else built from its attached mods (ExamineMenu's way),
        // else the base form's. `built` keeps a built one alive.
        const RE::TBO_InstanceData* InstanceOf(const RE::TESBoundObject& object, RE::ExtraDataList* extra,
                                               RE::BSTSmartPointer<RE::TBO_InstanceData>& built) {
            if (const auto* data = extra ? extra->GetByType<RE::ExtraInstanceData>() : nullptr; data && data->data) return data->data.get();
            if (const auto* mods = extra ? extra->GetByType<RE::BGSObjectInstanceExtra>() : nullptr) {
                mods->CreateBaseInstanceData(object, built);
                if (built) return built.get();
            }
            return object.GetBaseInstanceData();
        }

        // nsInventoryUserUIInterface::GetInventoryDisplayDamageHelper: the item card's damage for the instance.
        float Damage(RE::TESObjectWEAP& weapon, const RE::TBO_InstanceData* instance, RE::ExtraDataList* extra) {
            using Display = float (*)(const RE::BGSObjectInstanceT<RE::TESObjectWEAP>&, const RE::TESAmmo*, float);
            static REL::Relocation<Display> display{RE::ID::CombatFormulas::GetWeaponDisplayDamage};
            const auto* data = static_cast<const RE::TESObjectWEAP::InstanceData*>(instance);
            const auto* ammo = data && data->ammo ? data->ammo : weapon.weaponData.ammo;
            const RE::BGSObjectInstanceT<RE::TESObjectWEAP> object{&weapon, const_cast<RE::TBO_InstanceData*>(instance)};
            return display(object, ammo, extra ? extra->GetHealthPerc() : 1.0F);
        }

        hud::ItemHover Facts(RE::TESObjectREFR& reference, RE::TESBoundObject& object) {
            auto* extra = reference.extraList.get();
            RE::BSTSmartPointer<RE::TBO_InstanceData> built;
            const auto* instance = InstanceOf(object, extra, built);
            const char* shown = reference.GetDisplayFullName();
            const auto sorted = itemsorter::Of(&object, shown ? shown : "");
            const auto glyph = itemsorter::GlyphOf(&object, sorted);
            hud::ItemHover item{.components = lists::ComponentParts(&object), .tint = itemtint::Colored() ? itemtint::OfGlyph(glyph) : 0};
            if (!item.components.empty()) item.icon = "item.junk";
            const auto weight = RE::TESWeightForm::GetFormWeight(&object, instance);
            item.weight = std::isfinite(weight) && weight >= 0 ? weight : -1;
            item.value = static_cast<int>(RE::TESValueForm::GetFormValue(&object, instance));
            if (auto* weapon = object.As<RE::TESObjectWEAP>()) {
                const auto damage = Damage(*weapon, instance, extra);
                if (std::isfinite(damage) && damage > 0) item.damage = damage;
            } else if (object.Is(RE::ENUM_FORM_ID::kARMO) && instance) {
                item.armor = static_cast<const RE::TESObjectARMO::InstanceData*>(instance)->rating;
            }
            const FUSIONHUD_ItemSubject subject{sizeof(FUSIONHUD_ItemSubject), &object, extra, &reference, nullptr, 0, 0,
                                                FUSIONHUD_LIST_WORLD};
            const auto provided = pull::ItemRowOf(subject);
            item.condition = provided.condition.value_or(-1.0F);
            item.stars = provided.stars;
            item.unique = provided.unique;
            if (provided.weight) item.weight = *provided.weight;
            if (!provided.icon.empty()) item.icon = provided.icon;
            const auto tag = itemsorter::IconKey(sorted);
            item.runs = tag.empty() ? itemicons::StackRuns(object, extra) : itemicons::Find(tag).runs;
            if (item.icon.empty()) item.icon = hovercard::GlyphIcon(glyph);
            return item;
        }
    }

    std::optional<hud::ItemHover> Read() {
        const auto reference = Pick();
        auto* object = reference ? reference->GetObjectReference() : nullptr;
        if (!object || !Item(*object)) return std::nullopt;
        // The prompt stays up for many frames on one item; it is read once per pick.
        static const RE::TESObjectREFR* lastReference{};
        static const RE::ExtraDataList* lastExtra{};
        static const RE::TESBoundObject* lastObject{};
        static std::uint64_t lastRevision{};
        static hud::ItemHover last;
        if (reference.get() != lastReference || reference->extraList.get() != lastExtra || object != lastObject ||
            itemicons::Revision() != lastRevision) {
            lastRevision = itemicons::Revision();
            last = Facts(*reference, *object);
            lastReference = reference.get();
            lastExtra = reference->extraList.get();
            lastObject = object;
        }
        // Tags change in the workbench or Pip-Boy while the pick stays the same: the components' tags are read each time.
        last.components = lists::ComponentParts(object);
        return last;
    }
}
