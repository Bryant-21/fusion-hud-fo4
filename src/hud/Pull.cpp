#include "hud/Pull.h"
#include "hud/ItemIcons.h"
#include "hud/Providers.h"
#include "menus/ConversionMedia.h"
#include "menus/core/MenuRules.h"
#include "core/ItemCondition.h"
#include "hud/Settings.h"
#include "fusionframework/Items.h"

#include <RE/E/ExtraHealth.h>
#include <RE/E/ExtraInstanceData.h>
#include <RE/P/PowerArmor.h>
#include <RE/T/TESHealthForm.h>

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace fusionhud::pull {
    namespace {
        using providers::Field;
        using P = FUSIONHUD_Provider;

        std::string Copy(const char* text) { return text ? std::string(text) : std::string{}; }
    }

    bool AnyProvider() { return !providers::Snapshot().empty(); }

    void PipboyRow(const FUSIONHUD_PipboyRow& row) {
        for (const auto& entry : providers::Snapshot())
            providers::Call<&P::pipboyRow>(entry, "pipboyRow", &row);
    }

    std::string Style() {
        for (const auto& entry : providers::Snapshot())
            if (const char* style = providers::Call<&P::style>(entry, "style").value_or(nullptr); style && *style) return style;
        return {};
    }

    FUSIONHUD_Actor Actor(const void* actor) {
        static const std::vector<Field> fields{FUSIONHUD_FIELD(FUSIONHUD_Actor, FUSIONHUD_ACTOR_STARS, stars),
                                               FUSIONHUD_FIELD(FUSIONHUD_Actor, FUSIONHUD_ACTOR_BOSS, boss),
                                               FUSIONHUD_FIELD(FUSIONHUD_Actor, FUSIONHUD_ACTOR_TEAMMATE, teammate),
                                               FUSIONHUD_FIELD(FUSIONHUD_Actor, FUSIONHUD_ACTOR_VEHICLE, vehicleHealth)};
        return providers::Merge<FUSIONHUD_Actor>(providers::Snapshot(), fields, [&](const P& p, FUSIONHUD_Actor& out) {
            if (!p.actor) return false;
            p.actor(p.user, actor, &out);
            return true;
        });
    }

    FUSIONHUD_Status Status() {
        static const std::vector<Field> fields{FUSIONHUD_FIELD(FUSIONHUD_Status, FUSIONHUD_STATUS_HUNGER, hunger),
                                               FUSIONHUD_FIELD(FUSIONHUD_Status, FUSIONHUD_STATUS_THIRST, thirst),
                                               FUSIONHUD_FIELD(FUSIONHUD_Status, FUSIONHUD_STATUS_FERAL, feral),
                                               FUSIONHUD_FIELD(FUSIONHUD_Status, FUSIONHUD_STATUS_GLOW, glow),
                                               FUSIONHUD_FIELD(FUSIONHUD_Status, FUSIONHUD_STATUS_NO_NEEDS, noNeeds),
                                               FUSIONHUD_FIELD(FUSIONHUD_Status, FUSIONHUD_STATUS_INSIDE_AREA, insideArea),
                                               FUSIONHUD_FIELD(FUSIONHUD_Status, FUSIONHUD_STATUS_HYGIENE, hygiene),
                                               FUSIONHUD_FIELD(FUSIONHUD_Status, FUSIONHUD_STATUS_TEMPERATURE, temperature),
                                               FUSIONHUD_FIELD(FUSIONHUD_Status, FUSIONHUD_STATUS_AMBIENT_TEMPERATURE, ambientTemperature),
                                               FUSIONHUD_FIELD(FUSIONHUD_Status, FUSIONHUD_STATUS_WIND_SPEED, windSpeed)};
        return providers::Merge<FUSIONHUD_Status>(providers::Snapshot(), fields, [](const P& p, FUSIONHUD_Status& out) {
            if (!p.status) return false;
            p.status(p.user, &out);
            return true;
        });
    }

    std::vector<Encounter> Encounters() {
        std::vector<Encounter> rows;
        FUSIONHUD_EncounterSink sink{&rows, [](void* host, const FUSIONHUD_Encounter* row) {
                                         if (!codec::Readable(row)) return;
                                         const bool target = FUSIONHUD_HAS(FUSIONHUD_Encounter, row, flags) &&
                                                             (row->flags & FUSIONHUD_ENCOUNTER_HOSTILE_TARGET);
                                         static_cast<std::vector<Encounter>*>(host)->push_back({row->id, Copy(row->name), row->health, target});
                                     }};
        for (const auto& entry : providers::Snapshot())
            providers::Call<&P::encounters>(entry, "encounters", &sink);
        return rows;
    }

    FUSIONHUD_Quest Quest(const void* quest) {
        static const std::vector<Field> fields{FUSIONHUD_FIELD(FUSIONHUD_Quest, FUSIONHUD_QUEST_CATEGORY, category),
                                               FUSIONHUD_FIELD(FUSIONHUD_Quest, FUSIONHUD_QUEST_TIMER, timer)};
        return providers::Merge<FUSIONHUD_Quest>(providers::Snapshot(), fields, [&](const P& p, FUSIONHUD_Quest& out) {
            if (!p.quest) return false;
            p.quest(p.user, quest, &out);
            return true;
        });
    }

    FUSIONHUD_Objective Objective(const void* quest, std::uint32_t index) {
        // The strings stay the provider's until its next call; RefreshPresentation copies them at once.
        static const std::vector<Field> fields{
            FUSIONHUD_FIELD(FUSIONHUD_Objective, FUSIONHUD_OBJECTIVE_TIMER, timer), FUSIONHUD_FIELD(FUSIONHUD_Objective, FUSIONHUD_OBJECTIVE_PROGRESS, progress),
            FUSIONHUD_FIELD(FUSIONHUD_Objective, FUSIONHUD_OBJECTIVE_PROGRESS, twoWay), FUSIONHUD_FIELD(FUSIONHUD_Objective, FUSIONHUD_OBJECTIVE_PROGRESS, meterLeft),
            FUSIONHUD_FIELD(FUSIONHUD_Objective, FUSIONHUD_OBJECTIVE_PROGRESS, meterRight), FUSIONHUD_FIELD(FUSIONHUD_Objective, FUSIONHUD_OBJECTIVE_OPTIONAL, optional),
            FUSIONHUD_FIELD(FUSIONHUD_Objective, FUSIONHUD_OBJECTIVE_ALERT, alert)};
        return providers::Merge<FUSIONHUD_Objective>(providers::Snapshot(), fields, [&](const P& p, FUSIONHUD_Objective& out) {
            if (!p.objective) return false;
            p.objective(p.user, quest, index, &out);
            return true;
        });
    }

    Effect EffectOf(const void* effect) {
        // Strings are copied per provider, before that provider's next call can reuse them.
        Effect merged;
        for (const auto& entry : providers::Snapshot()) {
            FUSIONHUD_Effect one{};
            one.size = sizeof(one);
            if (!providers::Call<&P::effect>(entry, "effect", effect, &one)) continue;
            const auto fresh = one.set & ~merged.set;
            if (fresh & FUSIONHUD_EFFECT_ICON) merged.icon = Copy(one.icon);
            if (fresh & FUSIONHUD_EFFECT_NEGATIVE) merged.negative = one.negative != 0;
            if (fresh & FUSIONHUD_EFFECT_HIDE) merged.hide = one.hide != 0;
            if (fresh & FUSIONHUD_EFFECT_REPLACES) merged.replaces = Copy(one.replaces);
            merged.set |= fresh;
        }
        return merged;
    }

    std::vector<EffectCard> EffectCards() {
        std::vector<EffectCard> cards;
        FUSIONHUD_EffectSink sink{&cards, [](void* host, const FUSIONHUD_EffectCard* card) {
                                      if (codec::Readable(card))
                                          static_cast<std::vector<EffectCard>*>(host)->push_back(
                                              {Copy(card->icon), card->negative != 0, card->remaining, card->stacks});
                                  }};
        for (const auto& entry : providers::Snapshot())
            providers::Call<&P::effectCards>(entry, "effectCards", &sink);
        return cards;
    }

    Weapon EquippedWeapon() {
        Weapon merged;
        for (const auto& entry : providers::Snapshot()) {
            FUSIONHUD_Weapon one{};
            one.size = sizeof(one);
            if (!providers::Call<&P::weapon>(entry, "weapon", &one)) continue;
            const auto fresh = one.set & ~merged.set;
            if (fresh & FUSIONHUD_WEAPON_CONDITION) {
                merged.condition = one.condition;
                merged.conditionThreshold = one.conditionThreshold;
            }
            if (fresh & FUSIONHUD_WEAPON_ICON) merged.iconKey = Copy(one.iconKey);
            if (fresh & FUSIONHUD_WEAPON_LEFT_CONDITION) {
                merged.leftCondition = one.leftCondition;
                merged.leftConditionThreshold = one.leftConditionThreshold;
            }
            merged.set |= fresh;
        }
        return merged;
    }

    std::optional<Icon> IconFor(const std::string& key) {
        if (key.empty()) return std::nullopt;
        if (auto own = itemicons::Find(key); own.known) return Icon{fusionframework::icons::kListIconSize, std::move(own.runs), own.pending};
        for (const auto& entry : providers::Snapshot()) {
            FUSIONHUD_Icon one{};
            one.size = sizeof(one);
            if (!providers::Call<&P::icon>(entry, "icon", key.c_str(), &one)) continue;
            if (one.set & FUSIONHUD_ICON_RUNS) {
                Icon icon{static_cast<int>(one.grid), {}, false};
                for (std::uint32_t i = 0; one.runs && i < one.count; ++i)
                    icon.runs.push_back({one.runs[i].x, one.runs[i].y, one.runs[i].length, one.runs[i].alpha});
                return icon;
            }
            if ((one.set & FUSIONHUD_ICON_PENDING) && one.pending) return Icon{0, {}, true};
        }
        return std::nullopt;
    }

    ItemLabel LabelOf(const std::string& text) {
        ItemLabel merged{0, text};
        std::uint32_t claimed{};
        for (const auto& entry : providers::Snapshot()) {
            FUSIONHUD_ItemLabel one{};
            one.size = sizeof(one);
            if (!providers::Call<&P::itemLabel>(entry, "itemLabel", text.c_str(), &one)) continue;
            const auto fresh = one.set & ~claimed;
            if (fresh & FUSIONHUD_LABEL_STARS) merged.stars = one.stars;
            if (fresh & FUSIONHUD_LABEL_TEXT) merged.text = Copy(one.text);
            if (fresh & FUSIONHUD_LABEL_UNIQUE) merged.unique = one.unique != 0;
            claimed |= fresh;
        }
        return merged;
    }

    FUSIONHUD_MarkerArea MarkerArea(std::uint32_t handle, std::int32_t iconType) {
        static const std::vector<Field> fields{FUSIONHUD_FIELD(FUSIONHUD_MarkerArea, FUSIONHUD_AREA_FOUND, found),
                                               FUSIONHUD_FIELD(FUSIONHUD_MarkerArea, FUSIONHUD_AREA_FOUND, inside),
                                               FUSIONHUD_FIELD(FUSIONHUD_MarkerArea, FUSIONHUD_AREA_FOUND, x),
                                               FUSIONHUD_FIELD(FUSIONHUD_MarkerArea, FUSIONHUD_AREA_FOUND, y),
                                               FUSIONHUD_FIELD(FUSIONHUD_MarkerArea, FUSIONHUD_AREA_FOUND, z),
                                               FUSIONHUD_FIELD(FUSIONHUD_MarkerArea, FUSIONHUD_AREA_FOUND, radius)};
        return providers::Merge<FUSIONHUD_MarkerArea>(providers::Snapshot(), fields, [&](const P& p, FUSIONHUD_MarkerArea& out) {
            if (!p.markerArea) return false;
            p.markerArea(p.user, handle, iconType, &out);
            return true;
        });
    }

    Overlays Advance(const FUSIONHUD_Tick& tick) {
        itemicons::Tick();
        // Every provider advances (its queues age), but each slot takes the first claim, copied immediately.
        Overlays merged;
        std::uint32_t claimed{};
        for (const auto& entry : providers::Snapshot()) {
            FUSIONHUD_Overlays one{};
            one.size = sizeof(one);
            one.holdProgress = -1;
            if (!providers::Call<&P::advance>(entry, "advance", &tick, &one)) continue;
            const auto fresh = one.set & ~claimed;
            claimed |= fresh;
            if (fresh & FUSIONHUD_OVERLAY_REWARD) {
                merged.reward = codec::From(one.reward);
                merged.rewardNotice = one.rewardNotice != 0;
            }
            if (fresh & FUSIONHUD_OVERLAY_CURRENCY) merged.currency = codec::From(one.currency);
            if (fresh & FUSIONHUD_OVERLAY_CHALLENGE) merged.challenge = codec::From(one.challenge);
            if (fresh & FUSIONHUD_OVERLAY_CHALLENGE_DONE) merged.challengeDone = codec::From(one.challengeDone);
            if (fresh & FUSIONHUD_OVERLAY_REVIVE) merged.revive = codec::From(one.revive);
            if (fresh & FUSIONHUD_OVERLAY_REPUTATION) merged.reputation = codec::From(one.reputation);
            if (fresh & FUSIONHUD_OVERLAY_RADIO) merged.radio = codec::From(one.radio);
            if (fresh & FUSIONHUD_OVERLAY_CASINO) merged.casino = codec::From(one.casino);
            if (fresh & FUSIONHUD_OVERLAY_FANFARE) merged.fanfare = codec::From(one.fanfare);
            if (fresh & FUSIONHUD_OVERLAY_VATS) merged.vats = codec::From(one.vats);
            if ((fresh & FUSIONHUD_OVERLAY_XP) && codec::Readable(one.xp)) merged.xp = *one.xp;
            if (fresh & FUSIONHUD_OVERLAY_HOLD) merged.holdProgress = one.holdProgress;
            if (fresh & FUSIONHUD_OVERLAY_PROMPTS) merged.prompts = codec::From(one.prompts);
        }
        return merged;
    }

    std::vector<std::pair<hud::Quest, bool>> TrackerRows() {
        std::vector<std::pair<hud::Quest, bool>> rows;
        FUSIONHUD_TrackerSink sink{&rows, [](void* host, const FUSIONHUD_TrackerRow* row) {
                                       if (auto copy = codec::From(row))
                                           static_cast<std::vector<std::pair<hud::Quest, bool>>*>(host)->push_back(std::move(*copy));
                                   }};
        for (const auto& entry : providers::Snapshot())
            providers::Call<&P::tracker>(entry, "tracker", &sink);
        return rows;
    }

    void Drawing(bool frame, bool extras) {
        for (const auto& entry : providers::Snapshot())
            providers::Call<&P::drawing>(entry, "drawing", frame, extras);
    }

    void PreDisplay() {
        for (const auto& entry : providers::Snapshot())
            providers::Call<&P::preDisplay>(entry, "preDisplay");
    }

    std::optional<int> PipboyQuestCategory(const void* quest) {
        static const std::vector<Field> fields{FUSIONHUD_FIELD(FUSIONHUD_PipboyQuest, FUSIONHUD_PIPBOY_QUEST_CATEGORY, category)};
        const auto merged = providers::Merge<FUSIONHUD_PipboyQuest>(providers::Snapshot(), fields, [&](const P& p, FUSIONHUD_PipboyQuest& out) {
            if (!p.pipboyQuest) return false;
            p.pipboyQuest(p.user, quest, &out);
            return true;
        });
        return merged.set & FUSIONHUD_PIPBOY_QUEST_CATEGORY ? std::optional<int>(merged.category) : std::nullopt;
    }

    std::optional<std::uint32_t> SpellIcon(const void* spell) {
        static const std::vector<Field> fields{FUSIONHUD_FIELD(FUSIONHUD_SpellIcon, FUSIONHUD_SPELL_ICON, icon)};
        const auto merged = providers::Merge<FUSIONHUD_SpellIcon>(providers::Snapshot(), fields, [&](const P& p, FUSIONHUD_SpellIcon& out) {
            if (!p.spellIcon) return false;
            p.spellIcon(p.user, spell, &out);
            return true;
        });
        return merged.set & FUSIONHUD_SPELL_ICON ? std::optional<std::uint32_t>(merged.icon) : std::nullopt;
    }

    bool PipboyItemPowerArmor(const void* object) {
        static const std::vector<Field> fields{FUSIONHUD_FIELD(FUSIONHUD_PipboyItem, FUSIONHUD_PIPBOY_ITEM_POWER_ARMOR, powerArmor)};
        const auto merged = providers::Merge<FUSIONHUD_PipboyItem>(providers::Snapshot(), fields, [&](const P& p, FUSIONHUD_PipboyItem& out) {
            if (!p.pipboyItem) return false;
            p.pipboyItem(p.user, object, &out);
            return true;
        });
        return (merged.set & FUSIONHUD_PIPBOY_ITEM_POWER_ARMOR) && merged.powerArmor;
    }

    std::vector<EffectTimer> EffectTimers() {
        std::vector<EffectTimer> rows;
        FUSIONHUD_EffectTimerSink sink{&rows, [](void* host, const FUSIONHUD_EffectTimer* row) {
                                           if (codec::Readable(row))
                                               static_cast<std::vector<EffectTimer>*>(host)->push_back({Copy(row->name), Copy(row->remaining)});
                                       }};
        for (const auto& entry : providers::Snapshot())
            providers::Call<&P::effectTimers>(entry, "effectTimers", &sink);
        return rows;
    }

    std::vector<MapArea> MapAreas() {
        std::vector<MapArea> areas;
        FUSIONHUD_MapAreaSink sink{&areas, [](void* host, const FUSIONHUD_MapArea* area) {
                                       if (codec::Readable(area) && std::isfinite(area->x) && std::isfinite(area->y) && std::isfinite(area->radius) &&
                                           area->radius > 0)
                                           static_cast<std::vector<MapArea>*>(host)->push_back({area->world, area->cell, area->x, area->y, area->radius,
                                                                                                area->hostile != 0});
                                   }};
        for (const auto& entry : providers::Snapshot())
            providers::Call<&P::mapAreas>(entry, "mapAreas", &sink);
        return areas;
    }

    std::vector<CompassPoint> CompassPoints() {
        std::vector<CompassPoint> points;
        FUSIONHUD_CompassPointSink sink{&points, [](void* host, const FUSIONHUD_CompassPoint* point) {
                                            if (codec::Readable(point) && std::isfinite(point->x) && std::isfinite(point->y) && std::isfinite(point->z))
                                                static_cast<std::vector<CompassPoint>*>(host)->push_back(
                                                    {point->x, point->y, point->z, Copy(point->icon),
                                                     FUSIONHUD_HAS(FUSIONHUD_CompassPoint, point, label) ? Copy(point->label) : std::string{}});
                                        }};
        for (const auto& entry : providers::Snapshot())
            providers::Call<&P::compassMarkers>(entry, "compassMarkers", &sink);
        return points;
    }

    std::vector<Hotkey> PipboyHotkeys() {
        struct Host {
            std::vector<Hotkey> rows;
            const std::string* provider{};
        } host;
        FUSIONHUD_PipboyHotkeySink sink{&host, [](void* opaque, const FUSIONHUD_PipboyHotkey* row) {
                                            auto& self = *static_cast<Host*>(opaque);
                                            if (!codec::Readable(row) || !row->id || !*row->id) return;
                                            self.rows.push_back({*self.provider, row->id, Copy(row->key), Copy(row->label), row->enabled != 0,
                                                                 row->flags, row->keyboard, row->gamepad, row->gamepadHold});
                                        }};
        for (const auto& entry : providers::Snapshot()) {
            if (!entry.provider.pipboyHotkeys) continue;
            host.provider = &entry.name;
            providers::Call<&P::pipboyHotkeys>(entry, "pipboyHotkeys", &sink);
        }
        return host.rows;
    }

    void PressHotkey(const std::string& provider, const std::string& id) {
        for (const auto& entry : providers::Snapshot())
            if (entry.name == provider) providers::Call<&P::pipboyHotkey>(entry, "pipboyHotkey", id.c_str());
    }

    std::string QuickBoyScreen() {
        for (const auto& entry : providers::Snapshot())
            if (const char* path = providers::Call<&P::quickBoyScreen>(entry, "quickBoyScreen").value_or(nullptr); path && *path) return path;
        return {};
    }

    InspectItem InspectItemOf(const FUSIONHUD_InspectSubject& subject) {
        static const std::vector<Field> fields{
            FUSIONHUD_FIELD(FUSIONHUD_InspectItem, FUSIONHUD_INSPECT_STARS, stars),
            FUSIONHUD_FIELD(FUSIONHUD_InspectItem, FUSIONHUD_INSPECT_CONDITION, condition),
            FUSIONHUD_FIELD(FUSIONHUD_InspectItem, FUSIONHUD_INSPECT_CONDITION, conditionThreshold),
            FUSIONHUD_FIELD(FUSIONHUD_InspectItem, FUSIONHUD_INSPECT_SET, setItem),
            FUSIONHUD_FIELD(FUSIONHUD_InspectItem, FUSIONHUD_INSPECT_SET, setActive),
            FUSIONHUD_FIELD(FUSIONHUD_InspectItem, FUSIONHUD_INSPECT_CHARGE_SCALE, chargeScale),
            FUSIONHUD_FIELD(FUSIONHUD_InspectItem, FUSIONHUD_INSPECT_UNIQUE, unique)};
        InspectItem item;
        std::vector<InspectEffect> effects;
        FUSIONHUD_InspectEffectSink sink{&effects, [](void* host, const FUSIONHUD_InspectEffect* effect) {
                                             if (codec::Readable(effect))
                                                 static_cast<std::vector<InspectEffect>*>(host)->push_back(
                                                     {Copy(effect->name), Copy(effect->text), std::clamp(effect->stars, 0, 5)});
                                         }};
        const auto merged = providers::Merge<FUSIONHUD_InspectItem>(providers::Snapshot(), fields, [&](const P& p, FUSIONHUD_InspectItem& out) {
            if (!p.inspectItem) return false;
            CollectRequirements(subject, item.requirements, [&](const auto& card) {
                p.inspectItem(p.user, &card, &out, &sink);
            });
            return true;
        });
        item.effects = std::move(effects);
        if (merged.set & FUSIONHUD_INSPECT_STARS) item.stars = std::clamp(merged.stars, 0, 5);
        if ((merged.set & FUSIONHUD_INSPECT_CONDITION) && merged.condition >= 0.0F) item.condition = std::min(merged.condition, 2.0F);
        if (item.condition) item.conditionThreshold = merged.conditionThreshold;
        if (merged.set & FUSIONHUD_INSPECT_SET) {
            item.setItem = merged.setItem != 0;
            item.setActive = merged.setActive != 0;
        }
        if ((merged.set & FUSIONHUD_INSPECT_CHARGE_SCALE) && merged.chargeScale > 0.0F) item.chargeScale = merged.chargeScale;
        if (merged.set & FUSIONHUD_INSPECT_UNIQUE) item.unique = merged.unique != 0;
        // Stars and lines no provider sent: FusionFramework's legendary readers (B21_Legendary), else the game's own.
        if (!(merged.set & FUSIONHUD_INSPECT_STARS) || item.effects.empty()) {
            auto legendary = fusionframework::items::Legendary(static_cast<const RE::TESBoundObject*>(subject.object),
                                                               static_cast<const RE::ExtraDataList*>(subject.extra));
            if (!(merged.set & FUSIONHUD_INSPECT_STARS)) item.stars = std::clamp(legendary.stars, 0, 5);
            if (item.effects.empty())
                for (auto& line : legendary.effects)
                    item.effects.push_back({std::move(line.name), std::move(line.text), std::clamp(line.stars, 0, 5)});
        }
        return item;
    }

    ItemRow ItemRowOf(const FUSIONHUD_ItemSubject& subject) {
        ItemRow merged;
        std::uint32_t claimed{};
        for (const auto& entry : providers::Snapshot()) {
            FUSIONHUD_ItemRow one{};
            one.size = sizeof(one);
            if (!providers::Call<&P::itemRow>(entry, "itemRow", &subject, &one)) continue;
            const auto fresh = one.set & ~claimed;
            if (fresh & FUSIONHUD_ITEM_LEVEL_LOCKED) merged.levelLocked = one.levelLocked != 0;
            if ((fresh & FUSIONHUD_ITEM_FRESHNESS) && one.freshness >= 0) merged.freshness = std::min(one.freshness, 1.0F);
            if (fresh & FUSIONHUD_ITEM_ICON) merged.icon = Copy(one.icon);
            if (fresh & FUSIONHUD_ITEM_ART) merged.art = Copy(one.art);
            if ((fresh & FUSIONHUD_ITEM_WEIGHT) && one.weight >= 0) merged.weight = one.weight;
            if ((fresh & FUSIONHUD_ITEM_PREVIEW_SIZE) && one.previewSize > 0) merged.previewSize = std::min(one.previewSize, 1.0F);
            if ((fresh & FUSIONHUD_ITEM_CONDITION) && one.condition >= 0) {
                merged.condition = std::min(one.condition, 2.0F);
                merged.conditionThreshold = one.conditionThreshold;
                if (one.conditionBarWidth > 0) merged.conditionBarWidth = std::clamp(one.conditionBarWidth, 40.0F, 160.0F);
                if (one.conditionBarHeight > 0) merged.conditionBarHeight = std::clamp(one.conditionBarHeight, 14.0F, 30.0F);
            }
            if (fresh & FUSIONHUD_ITEM_STARS) merged.stars = std::clamp(one.stars, 0, 5);
            if (fresh & FUSIONHUD_ITEM_UNIQUE) merged.unique = one.unique != 0;
            claimed |= fresh;
        }
        const auto* object = static_cast<const RE::TESBoundObject*>(subject.object);
        const auto* extra = static_cast<const RE::ExtraDataList*>(subject.extra);
        const auto* health = extra ? extra->GetByType<RE::ExtraHealth>() : nullptr;
        const bool hudSurface = subject.list == FUSIONHUD_LIST_WORLD || subject.list == FUSIONHUD_LIST_QUICK_LOOT;
        const auto* armor = object ? object->As<RE::TESObjectARMO>() : nullptr;
        const auto* instance = extra ? extra->GetByType<RE::ExtraInstanceData>() : nullptr;
        const bool powerArmor = hudSurface && armor && !(claimed & FUSIONHUD_ITEM_CONDITION) &&
                                settings::Effective()->GetBool("ItemHover", "bPowerArmorCondition", true) &&
                                armor->HasKeyword(RE::PowerArmor::GetArmorKeyword());
        merged.condition = itemcondition::Of(
            (claimed & FUSIONHUD_ITEM_CONDITION) != 0, merged.condition,
            itemcondition::Native(health ? std::optional{health->health} : std::nullopt, powerArmor,
                                  powerArmor ? RE::TESHealthForm::GetFormHealth(armor, instance ? instance->data.get() : nullptr) : 0),
            object && object->Is(RE::ENUM_FORM_ID::kWEAP, RE::ENUM_FORM_ID::kARMO), hudSurface);
        if (!(claimed & FUSIONHUD_ITEM_STARS))
            merged.stars = std::clamp(fusionframework::items::ReadLegendary(static_cast<const RE::TESBoundObject*>(subject.object),
                                                                           static_cast<const RE::ExtraDataList*>(subject.extra)),
                                      0, 5);
        return merged;
    }

    void QuickLootUpdate(void* model, const void* target, int phase) {
        for (const auto& entry : providers::Snapshot())
            providers::Call<&P::quickLootUpdate>(entry, "quickLootUpdate", model, target, phase);
    }

    bool QuickLootTake(void* model, bool activate) {
        for (const auto& entry : providers::Snapshot())
            if (providers::Call<&P::quickLootTake>(entry, "quickLootTake", model, activate ? 1 : 0).value_or(0)) return true;
        return false;
    }

    void LootContainer(const void* container, const void* corpse, bool opened) {
        for (const auto& entry : providers::Snapshot())
            providers::Call<&P::lootContainer>(entry, "lootContainer", container, corpse, opened ? 1 : 0);
    }

    bool HealBlocked(int key) {
        for (const auto& entry : providers::Snapshot())
            if (providers::Call<&P::healBlocked>(entry, "healBlocked", key).value_or(0)) return true;
        return false;
    }

    std::string KeyText(std::string key) {
        if (!key.empty() && !key.ends_with(')')) key += ')';
        return key;
    }

    std::vector<fusionui::screens::hud::RolloverHint> RolloverHints(const void* reference) {
        std::vector<fusionui::screens::hud::RolloverHint> hints;
        FUSIONHUD_RolloverHintSink sink{&hints, [](void* host, const FUSIONHUD_RolloverHint* hint) {
                                            if (!codec::Readable(hint) || !hint->label || !*hint->label) return;
                                            static_cast<std::vector<fusionui::screens::hud::RolloverHint>*>(host)->push_back(
                                                {KeyText(Copy(hint->key)), hint->label, fusionui::screens::hud::kNoPad,
                                                 std::isfinite(hint->progress) ? std::min(hint->progress, 1.0F) : -1.0F});
                                        }};
        for (const auto& entry : providers::Snapshot())
            providers::Call<&P::rolloverHints>(entry, "rolloverHints", reference, &sink);
        return hints;
    }

    std::optional<death::ProviderFrame> DeathFrame() {
        for (const auto& entry : providers::Snapshot()) {
            FUSIONHUD_DeathFrame one{};
            one.size = sizeof(one);
            if (!providers::Call<&P::deathFrame>(entry, "deathFrame", &one)) continue;
            if (one.sequence) return death::ProviderFrame{entry.name, Copy(one.title), Copy(one.hint), one.sequence, one.seconds};
        }
        return std::nullopt;
    }

    void DeathAction(const std::string& provider, std::uint32_t sequence) {
        for (const auto& entry : providers::Snapshot())
            if (entry.name == provider) providers::Call<&P::deathAction>(entry, "deathAction", sequence);
    }

    namespace {
        struct HintHost {
            std::vector<InspectHint> rows;
            std::string provider;
            FUSIONHUD_InspectHintSink sink{this, [](void* opaque, const FUSIONHUD_InspectHint* hint) {
                                               auto& self = *static_cast<HintHost*>(opaque);
                                               if (!codec::Readable(hint) || !hint->id || !*hint->id) return;
                                               self.rows.push_back({self.provider, hint->id, Copy(hint->key), Copy(hint->gamepad),
                                                                    Copy(hint->label), hint->enabled != 0,
                                                                    FUSIONHUD_HAS(FUSIONHUD_InspectHint, hint, workbench) && hint->workbench != 0,
                                                                    FUSIONHUD_HAS(FUSIONHUD_InspectHint, hint, keyboard) ? hint->keyboard : 0});
                                           }};
        };
    }

    std::vector<InspectHint> BenchHintsOf(const RE::ExamineMenu& menu) {
        HintHost host;
        for (const auto& entry : providers::Snapshot()) {
            host.provider = entry.name;
            providers::Call<&P::benchHints>(entry, "benchHints", static_cast<const void*>(&menu), &host.sink);
        }
        return std::move(host.rows);
    }

    InspectFrame InspectFrameOf(const FUSIONHUD_InspectSubject& subject) {
        static const std::vector<Field> fields{FUSIONHUD_FIELD(FUSIONHUD_InspectFrame, FUSIONHUD_INSPECT_HIDE, hide)};
        HintHost host;
        BenchMode bench;
        const auto merged = providers::Merge<FUSIONHUD_InspectFrame>(providers::Snapshot(), fields, [&](const P& p, FUSIONHUD_InspectFrame& out) {
            if (!p.inspectFrame) return false;
            host.provider = Copy(p.name);
            p.inspectFrame(p.user, &subject, &out, &host.sink);
            if (subject.workbench && bench.provider.empty() && codec::Readable(out.bench)) {
                const auto& b = *out.bench;
                BenchMode mode{host.provider, Copy(b.corner), Copy(b.header), Copy(b.primary), Copy(b.secondary),
                               b.primaryEnabled != 0, b.secondaryEnabled != 0, {}};
                for (uint32_t i = 0; i < b.count && i < 128 && codec::Readable(b.costs); ++i) {
                    const auto& c = codec::At(b.costs, i);
                    if (!codec::Readable(&c)) continue;
                    mode.rows.push_back({Copy(c.name) + " " + std::to_string(c.have) + "/" + std::to_string(c.need),
                                         c.have < c.need, b.tagged && b.tagged[i] != 0});
                }
                bench = std::move(mode);
            }
            return true;
        });
        return {(merged.set & FUSIONHUD_INSPECT_HIDE) && merged.hide, std::move(host.rows), std::move(bench)};
    }

    void PressInspectHint(const std::string& provider, const std::string& id) {
        for (const auto& entry : providers::Snapshot())
            if (entry.name == provider) providers::Call<&P::inspectHint>(entry, "inspectHint", id.c_str());
    }

    // A voice-only row was 80 bytes with junk in its padding: a field there would read as set.
    static_assert(offsetof(FUSIONHUD_TeamRow, vehicle) >= 80);
    // A vehicle row was 88 bytes, the same way.
    static_assert(offsetof(FUSIONHUD_TeamRow, status) >= 88);
    // A status row was 96 bytes, the same way.
    static_assert(offsetof(FUSIONHUD_TeamRow, ap) >= 96);

    hud::TeamMember::Status RowStatus(const FUSIONHUD_TeamRow& row) {
        using Status = hud::TeamMember::Status;
        if (FUSIONHUD_HAS(FUSIONHUD_TeamRow, &row, status))
            return row.status >= 1 && row.status <= 7 ? static_cast<Status>(row.status) : Status::None;
        if (!FUSIONHUD_HAS(FUSIONHUD_TeamRow, &row, vehicle)) return Status::None;
        return row.vehicle == 2 ? Status::Driving : row.vehicle == 1 ? Status::WillDrive : Status::None;
    }
    std::optional<TeamLook> TeamRows(void (*row)(void* context, const TeamRow& row), void* context) {
        struct Host {
            void (*row)(void*, const TeamRow&);
            void* context;
            std::optional<TeamLook> look;
        } host{row, context, std::nullopt};
        FUSIONHUD_TeamSink sink{&host,
                                [](void* opaque, const FUSIONHUD_TeamRow* value) {
                                    auto& self = *static_cast<Host*>(opaque);
                                    // Rows from providers built before `voice` was added stop short of it.
                                    if (!value || value->size < offsetof(FUSIONHUD_TeamRow, voice)) return;
                                    const bool voiced = value->size >= offsetof(FUSIONHUD_TeamRow, voice) + sizeof(value->voice);
                                    const auto voice = voiced && value->voice > 0 && value->voice <= 4
                                                           ? static_cast<hud::TeamMember::Voice>(value->voice) : hud::TeamMember::Voice::None;
                                    TeamRow copy{value->id,
                                                 {.name = Copy(value->name), .subtitle = Copy(value->subtitle), .health = value->health,
                                                  .downed = value->downed != 0, .leader = value->leader != 0, .rads = value->rads,
                                                  .level = value->level, .levelUp = value->levelUp != 0, .voice = voice,
                                                  .status = RowStatus(*value),
                                                  .ap = FUSIONHUD_HAS(FUSIONHUD_TeamRow, value, ap) && std::isfinite(value->ap)
                                                            ? std::min(value->ap, 1.0F) : -1.0F,
                                                  .stimpaks = FUSIONHUD_HAS(FUSIONHUD_TeamRow, value, stimpaks) ? value->stimpaks : -1,
                                                  .grenades = FUSIONHUD_HAS(FUSIONHUD_TeamRow, value, grenades) ? value->grenades : -1},
                                                 value->rgba, value->side, value->revision};
                                    self.row(self.context, copy);
                                },
                                [](void* opaque, const FUSIONHUD_TeamLook* look) {
                                    auto& self = *static_cast<Host*>(opaque);
                                    if (!codec::Readable(look) || self.look) return;
                                    self.look = TeamLook{look->portrait, look->shape, look->background, look->border != 0, look->shadow != 0,
                                                         look->compact != 0,
                                                         FUSIONHUD_HAS(FUSIONHUD_TeamLook, look, weapon) && look->weapon != 0,
                                                         FUSIONHUD_HAS(FUSIONHUD_TeamLook, look, backgroundOpacity) && std::isfinite(look->backgroundOpacity)
                                                             ? std::clamp(look->backgroundOpacity, 0.0F, 1.0F) : 1.0F,
                                                         look->border == 2,
                                                         FUSIONHUD_HAS(FUSIONHUD_TeamLook, look, tint) && look->tint != 0};
                                }};
        for (const auto& entry : providers::Snapshot())
            providers::Call<&P::team>(entry, "team", &sink);
        return host.look;
    }

    LoadBackdrop LoadScreenBackdrop(const void* location) {
        constexpr std::uint32_t kMaxSide = 8192;
        for (const auto& entry : providers::Snapshot()) {
            if (!entry.provider.loadScreen) continue;
            FUSIONHUD_LoadScreen one{};
            one.size = sizeof(one);
            one.location = location;
            if (!providers::Guarded(entry, "loadScreen", [&] { entry.provider.loadScreen(entry.provider.user, &one); })) continue;
            if (!one.rgba || one.width == 0 || one.height == 0 || one.width > kMaxSide || one.height > kMaxSide) continue;
            LoadBackdrop backdrop{one.width, one.height, {}, one.hideModel != 0};
            backdrop.rgba.assign(one.rgba, one.rgba + std::size_t{one.width} * one.height * 4);
            if (one.text) backdrop.text = one.text;
            return backdrop;
        }
        LoadBackdrop converted;
        converted.path = menus::PickConversionLoading();
        converted.hideModel = !converted.path.empty();
        return converted;
    }

    MenuMedia MainMenuMedia() {
        MenuMedia merged;
        std::uint32_t claimed{};
        FUSIONHUD_MenuArtSink sink{&merged.art, [](void* host, const FUSIONHUD_MenuArt* art) {
                                       auto& rows = *static_cast<std::vector<MenuArt>*>(host);
                                       if (!codec::Readable(art) || !art->label || !*art->label || !art->path ||
                                           !menus::ValidDataPath(art->path, ".png") || !(art->width > 0) || !(art->height > 0) ||
                                           !std::isfinite(art->x) || !std::isfinite(art->y) || !std::isfinite(art->width) ||
                                           !std::isfinite(art->height) || art->frames < 1 || art->columns < 1 ||
                                           art->columns > art->frames || !(art->fps > 0) || !std::isfinite(art->fps) ||
                                           std::ranges::any_of(rows, [&](const MenuArt& row) { return row.label == art->label; }))
                                           return;
                                       rows.push_back({art->label, art->path, art->x, art->y, art->width, art->height, art->frames,
                                                       art->columns, art->fps, art->loop != 0});
                                   }};
        for (const auto& entry : providers::Snapshot()) {
            if (!entry.provider.menuMedia) continue;
            FUSIONHUD_MenuMedia one{};
            one.size = sizeof(one);
            if (!providers::Guarded(entry, "menuMedia", [&] { entry.provider.menuMedia(entry.provider.user, &one, &sink); })) continue;
            auto fresh = one.set & ~claimed;
            if ((fresh & FUSIONHUD_MENU_MUSIC) && one.music && menus::ValidDataPath(one.music, ".xwm") && std::isfinite(one.musicVolume)) {
                merged.music = one.music;
                merged.musicVolume = std::clamp(one.musicVolume, 0.0F, 1.0F);
                merged.musicFadeMs = std::min(one.musicFadeMs, 10000);
            } else fresh &= ~FUSIONHUD_MENU_MUSIC;
            if ((fresh & FUSIONHUD_MENU_VIDEO) && one.video && menus::ValidDataPath(one.video, ".bk2")) merged.video = one.video;
            else fresh &= ~FUSIONHUD_MENU_VIDEO;
            claimed |= fresh;
        }
        if (merged.music.empty() && merged.video.empty() && merged.art.empty()) {
            auto theme = menus::PickConversionTheme();
            merged.music = std::move(theme.music);
            if (settings::Effective()->GetBool("MainMenu", "bTitlePicture", true)) {
                merged.background = std::move(theme.background);
                merged.logo = std::move(theme.logo);
            }
            merged.shadeRows = theme.id == "fo3";
        }
        return merged;
    }

    FavoritesSlot FavoritesSlotOf(const FUSIONHUD_FavoritesSubject& subject) {
        FavoritesSlot merged;
        std::uint32_t claimed{};
        for (const auto& entry : providers::Snapshot()) {
            FUSIONHUD_FavoritesSlot one{};
            one.size = sizeof(one);
            if (!providers::Call<&P::favoritesSlot>(entry, "favoritesSlot", &subject, &one)) continue;
            const auto fresh = one.set & ~claimed;
            if ((fresh & FUSIONHUD_FAVORITES_CONDITION) && one.condition >= 0) {
                merged.condition = std::min(one.condition, 2.0F);
                merged.conditionThreshold = one.conditionThreshold;
            }
            if (fresh & FUSIONHUD_FAVORITES_ART) merged.art = Copy(one.art);
            if (fresh & FUSIONHUD_FAVORITES_LEFT_HAND) merged.toLeftHand = one.leftHand != 0;
            claimed |= fresh;
        }
        return merged;
    }

    void FavoritesAction(const FUSIONHUD_FavoritesSubject& subject, const char* action) {
        for (const auto& entry : providers::Snapshot())
            providers::Call<&P::favoritesAction>(entry, "favoritesAction", &subject, action);
    }

    bool FavoritesTent() {
        return std::ranges::any_of(providers::Snapshot(), [](const auto& entry) {
            return providers::Call<&P::favoritesTent>(entry, "favoritesTent", 0).value_or(0) != 0;
        });
    }

    void PlaceFavoritesTent() {
        for (const auto& entry : providers::Snapshot())
            if (providers::Call<&P::favoritesTent>(entry, "favoritesTent", 0).value_or(0)) {
                providers::Call<&P::favoritesTent>(entry, "favoritesTent", 1);
                return;
            }
    }
}
