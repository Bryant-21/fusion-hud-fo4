#include "pch.h"
#include "hud/HoverItem.h"
#include "hud/ItemIcons.h"
#include "core/HoverCardRules.h"
#include "hud/ItemTint.h"
#include "hud/Pull.h"
#include "lists/ItemSorter.h"
#include "lists/Lists.h"
#include "GameIDs.h"

#include <RE/E/ExtraHealth.h>
#include <RE/T/TESAmmo.h>
#include <RE/T/TESValueForm.h>
#include <RE/T/TESWeightForm.h>

#include <cmath>

namespace fusionhud::hoveritem {
    namespace {
        namespace hud = fusionui::screens::hud;
        constexpr std::int8_t kAmmoNotPlayable = 2;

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

        Card CardOf(RE::TESBoundObject& object, const RE::TBO_InstanceData* instance, RE::ExtraDataList* extra) {
            Card card;
            if (auto* weapon = object.As<RE::TESObjectWEAP>()) {
                const auto damage = lists::DisplayDamage(*weapon, instance, extra);
                if (std::isfinite(damage) && damage > 0) card.damage = damage;
                // As PipboyInventoryData::PopulateItemCardInfo's ammo row.
                const auto* data = static_cast<const RE::TESObjectWEAP::InstanceData*>(instance);
                const auto* ammo = data && data->ammo ? data->ammo : weapon->weaponData.ammo;
                auto* player = RE::PlayerCharacter::GetSingleton();
                if (ammo && player && !(ammo->data.flags & kAmmoNotPlayable)) {
                    const char* name = ammo->shortDesc.QString();
                    card.ammo = itemsorter::Of(nullptr, name && *name ? std::string_view{name} : RE::TESFullName::GetFullName(*ammo)).name;
                    card.ammoCount = static_cast<int>(player->GetInventoryObjectCount(ammo));
                }
            } else if (object.Is(RE::ENUM_FORM_ID::kARMO) && instance) {
                card.armor = static_cast<const RE::TESObjectARMO::InstanceData*>(instance)->rating;
            }
            return card;
        }

        hud::ItemHover Facts(RE::TESObjectREFR& reference, RE::TESBoundObject& object, lists::Stats& stats) {
            auto* extra = reference.extraList.get();
            RE::BSTSmartPointer<RE::TBO_InstanceData> built;
            const auto* instance = lists::InstanceOf(object, extra, built);
            const char* shown = reference.GetDisplayFullName();
            const auto sorted = itemsorter::Of(&object, shown ? shown : "");
            const auto glyph = itemsorter::GlyphOf(&object, sorted);
            hud::ItemHover item{.components = lists::ComponentParts(&object), .tint = itemtint::Colored() ? itemtint::OfGlyph(glyph) : 0};
            if (!item.components.empty()) item.icon = "item.junk";
            const auto weight = RE::TESWeightForm::GetFormWeight(&object, instance);
            item.weight = std::isfinite(weight) && weight >= 0 ? weight : -1;
            item.value = static_cast<int>(RE::TESValueForm::GetFormValue(&object, instance));
            auto card = CardOf(object, instance, extra);
            item.damage = card.damage;
            item.armor = card.armor;
            item.ammo = std::move(card.ammo);
            item.ammoCount = card.ammoCount;
            stats = lists::FormStats(object, extra);
            const FUSIONHUD_ItemSubject subject{sizeof(FUSIONHUD_ItemSubject), &object, extra, &reference, nullptr, 0, 0,
                                                FUSIONHUD_LIST_WORLD};
            const auto provided = pull::ItemRowOf(subject);
            item.condition = provided.condition.value_or(-1.0F);
            item.conditionThreshold = provided.conditionThreshold;
            item.stars = provided.stars;
            item.unique = provided.unique;
            if (provided.weight) {
                item.weight = *provided.weight;
                stats.weight = *provided.weight;
            }
            if (!provided.icon.empty()) item.icon = provided.icon;
            const auto tag = itemsorter::IconKey(&object, sorted);
            item.runs = tag.empty() ? itemicons::StackRuns(object, extra) : itemicons::Find(tag).runs;
            if (item.icon.empty()) item.icon = hovercard::GlyphIcon(glyph);
            return item;
        }
    }

    Card CardOf(RE::TESBoundObject& object, RE::ExtraDataList* extra) {
        RE::BSTSmartPointer<RE::TBO_InstanceData> built;
        return CardOf(object, lists::InstanceOf(object, extra, built), extra);
    }

    std::optional<hud::ItemHover> Read() {
        const auto reference = Pick();
        auto* object = reference ? reference->GetObjectReference() : nullptr;
        if (!object || !Item(*object)) return std::nullopt;
        // The prompt stays up for many frames on one item; it is read once per pick.
        static std::uint32_t lastReference{};  // by form id: a dropped item can take the address of one picked up
        static const RE::ExtraDataList* lastExtra{};
        static const RE::TESBoundObject* lastObject{};
        static std::uint64_t lastRevision{};
        static float lastHealth{};
        static hud::ItemHover last;
        static lists::Stats lastStats;
        // A condition mod can give a world item its health only once it is looked at, in the same extra list.
        const auto* extra = reference->extraList.get();
        const auto* health = extra ? extra->GetByType<RE::ExtraHealth>() : nullptr;
        const float healthNow = health && std::isfinite(health->health) ? health->health : -1.0F;
        if (reference->GetFormID() != lastReference || reference->extraList.get() != lastExtra || object != lastObject ||
            itemicons::Revision() != lastRevision || healthNow != lastHealth) {
            lastRevision = itemicons::Revision();
            last = Facts(*reference, *object, lastStats);
            lastReference = reference->GetFormID();
            lastExtra = reference->extraList.get();
            lastObject = object;
            lastHealth = healthNow;
        }
        // Tags change in the workbench or Pip-Boy while the pick stays the same: the components' tags are read each time.
        last.components = lists::ComponentParts(object);
        last.cardRows.clear();
        auto options = lists::Settings();
        options.cardValuePerWeight = false;  // the card has its own row, [ItemHover] bValuePerWeight
        for (auto& row : lists::CardExtras(options, lastStats, object, false))
            last.cardRows.emplace_back(std::move(row.label), std::move(row.value));
        auto shown = last;
        if (!options.icons) {
            shown.icon.clear();
            shown.runs.clear();
        }
        return shown;
    }
}
