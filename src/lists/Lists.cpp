#include "pch.h"
#include "lists/Lists.h"
#include "lists/AreaLoot.h"
#include "lists/Corpses.h"
#include "lists/CorpseHighlight.h"
#include "lists/Parts.h"
#include "lists/Typing.h"
#include "core/HoverCardRules.h"
#include "fusionframework/Translations.h"
#include "hud/Settings.h"
#include "fusionui/Colorblind.h"
#include "lists/ItemSorter.h"

#include <RE/B/BGSObjectInstance.h>
#include <RE/E/ExtraInstanceData.h>
#include <RE/P/PipboyDataManager.h>
#include <RE/T/TESValueForm.h>
#include <RE/T/TESWeightForm.h>

#include <array>
#include <chrono>
#include <map>
#include <mutex>
#include <unordered_map>

namespace fusionhud::lists {
    namespace {
        using Value = Scaleform::GFx::Value;
        using Clock = std::chrono::steady_clock;

        std::mutex g_orderMutex;
        std::array<std::optional<Order>, static_cast<std::size_t>(Scope::Count)> g_orders;

        // The key is a slot in the inventory array, which another item can take once the array compacts.
        struct CachedStats {
            std::uint32_t formID;
            const RE::ExtraDataList* extra;
            const RE::TBO_InstanceData* instance;
            std::uint32_t count;
            float weight;
            bool card;
            Stats stats;
        };
        std::mutex g_statsMutex;
        // By stack: it stays put while the inventory's items move, and rows read copies of the items (ItemCopy).
        std::map<const RE::BGSInventoryItem::Stack*, CachedStats> g_stats;

        double Number(const Value& object, const char* name, double fallback) {
            Value value;
            if (!object.IsObject() || !object.GetMember(name, &value)) return fallback;
            return value.IsNumber() ? value.GetNumber() : value.IsInt() ? value.GetInt() : value.IsUInt() ? value.GetUInt() : fallback;
        }
        bool Flag(const Value& object, const char* name) {
            Value value;
            return object.IsObject() && object.GetMember(name, &value) && value.IsBoolean() && value.GetBoolean();
        }
        std::string String(const Value& object, const char* name) {
            Value value;
            return object.IsObject() && object.GetMember(name, &value) && value.IsString() ? value.GetString() : "";
        }

        Stats EngineCardStats(const RE::BGSInventoryItem& item, std::uint32_t stackIndex, Scaleform::GFx::Movie& movie) {
            Value rows;
            movie.CreateArray(&rows);
            if (!rows.IsArray()) return {};
            using Comparisons = RE::BSScrapArray<RE::BSTTuple<const RE::BGSInventoryItem*, std::uint32_t>>;
            using Populate = void (*)(Value*, const RE::BGSInventoryItem*, std::uint32_t, Comparisons&, bool);
            static REL::Relocation<Populate> populate{RE::ID::InventoryUserUIUtils::PopulateItemCardInfo_Helper};
            Comparisons comparisons;
            populate(&rows, &item, stackIndex, comparisons, false);
            std::vector<std::string> texts, ids, words;
            texts.reserve(rows.GetArraySize());
            ids.reserve(rows.GetArraySize());
            words.reserve(rows.GetArraySize());
            std::vector<StatRow> source;
            for (std::uint32_t i = 0; i < rows.GetArraySize(); ++i) {
                Value row;
                if (!rows.GetElement(i, &row) || !row.IsObject()) continue;
                double number = Number(row, "value", -1);
                words.push_back(String(row, "value"));
                if (number < 0) number = StatNumber(words.back());
                if (Flag(row, "scaleWithDuration")) number *= Number(row, "duration", 1);
                texts.push_back(String(row, "text"));
                ids.push_back(String(row, "id"));
                source.push_back({texts.back(), ids.back(), number, static_cast<int>(Number(row, "damageType", -1)), words.back()});
            }
            return lists::CardStats(source, FireRateMult());
        }

        bool Melee(RE::WEAPON_TYPE type) { return type <= RE::WEAPON_TYPE::kTwoHandAxe; }
    }

    const RE::TBO_InstanceData* InstanceOf(const RE::TESBoundObject& object, RE::ExtraDataList* extra,
                                           RE::BSTSmartPointer<RE::TBO_InstanceData>& built) {
        if (const auto* data = extra ? extra->GetByType<RE::ExtraInstanceData>() : nullptr; data && data->data) return data->data.get();
        if (const auto* mods = extra ? extra->GetByType<RE::BGSObjectInstanceExtra>() : nullptr) {
            mods->CreateBaseInstanceData(object, built);
            if (built) return built.get();
        }
        return object.GetBaseInstanceData();
    }

    float DisplayDamage(RE::TESObjectWEAP& weapon, const RE::TBO_InstanceData* instance, RE::ExtraDataList* extra) {
        using Display = float (*)(const RE::BGSObjectInstanceT<RE::TESObjectWEAP>&, const RE::TESAmmo*, float);
        static REL::Relocation<Display> display{RE::ID::CombatFormulas::GetWeaponDisplayDamage};
        const auto* data = static_cast<const RE::TESObjectWEAP::InstanceData*>(instance);
        const auto* ammo = data && data->ammo ? data->ammo : weapon.weaponData.ammo;
        const RE::BGSObjectInstanceT<RE::TESObjectWEAP> object{&weapon, const_cast<RE::TBO_InstanceData*>(instance)};
        return display(object, ammo, extra ? extra->GetHealthPerc() : 1.0F);
    }

    double FireRateMult() {
        auto* collection = RE::GameSettingCollection::GetSingleton();
        static const RE::Setting* const setting = collection ? collection->GetSetting("fDispRoFMult") : nullptr;
        const double mult = setting ? setting->GetFloat() : kFireRateMult;
        return mult > 0 ? mult : kFireRateMult;
    }

    Options Settings() {
        static Options options;
        static Clock::time_point next{};
        static std::mutex mutex;
        std::lock_guard lock(mutex);
        if (const auto now = Clock::now(); now >= next) {
            options = Options::From(*settings::Effective());
            next = now + std::chrono::seconds(1);
        }
        return options;
    }

    Order StartOrder(Scope scope) {
        const auto options = Settings();
        std::lock_guard lock(g_orderMutex);
        const auto& remembered = g_orders[static_cast<std::size_t>(scope)];
        return options.remember && remembered ? *remembered : Order{options.sort, options.descending};
    }

    void RememberOrder(Scope scope, Order order) {
        std::lock_guard lock(g_orderMutex);
        g_orders[static_cast<std::size_t>(scope)] = order;
    }

    Stats StackStats(const RE::BGSInventoryItem& item, std::uint32_t stackIndex, std::optional<float> providerWeight,
                     Scaleform::GFx::Movie* movie) {
        const auto* stack = item.stackData.get();
        for (auto index = stackIndex; stack && index; --index) stack = stack->nextStack.get();
        if (!stack || !item.object) return {};
        const auto* instance = item.GetInstanceData(stackIndex);
        const float weight = providerWeight.value_or(RE::TESWeightForm::GetFormWeight(item.object, instance));
        const RE::BGSInventoryItem::Stack* key = stack;
        {
            std::lock_guard lock(g_statsMutex);
            if (const auto found = g_stats.find(key); found != g_stats.end() && found->second.formID == item.object->formID &&
                                                      found->second.extra == stack->extra.get() &&
                                                      found->second.instance == instance && found->second.count == stack->count &&
                                                      found->second.weight == weight && (found->second.card || !movie))
                return found->second.stats;
        }
        Stats stats = movie ? EngineCardStats(item, stackIndex, *movie) : Stats{};
        if (const auto* weapon = item.object->As<RE::TESObjectWEAP>()) {
            const auto& data = instance ? *static_cast<const RE::TESObjectWEAP::InstanceData*>(instance) : weapon->weaponData;
            if (Melee(data.type.get()) && ValidStat(data.speed)) stats.speed = data.speed;
        }
        stats.weight = std::isfinite(weight) && weight >= 0 ? weight : -1;
        stats.value = static_cast<double>(item.GetInventoryValue(stackIndex, false));
        SetCount(stats, stack->count);
        std::lock_guard lock(g_statsMutex);
        if (g_stats.size() > 4096) g_stats.clear();
        g_stats.insert_or_assign(key, CachedStats{item.object->formID, stack->extra.get(), instance, stack->count, weight, movie != nullptr, stats});
        return stats;
    }

    Stats FormStats(const RE::TESBoundObject& object, RE::ExtraDataList* extra) {
        RE::BSTSmartPointer<RE::TBO_InstanceData> built;
        const auto* instance = InstanceOf(object, extra, built);
        Stats stats;
        stats.weight = RE::TESWeightForm::GetFormWeight(&object, instance);
        // The engine answers -1 for a form without a value (a creature); the header hands it on unsigned.
        stats.value = static_cast<std::int32_t>(RE::TESValueForm::GetFormValue(&object, instance));
        if (auto* weapon = const_cast<RE::TESBoundObject&>(object).As<RE::TESObjectWEAP>()) {
            const auto* data = instance ? static_cast<const RE::TESObjectWEAP::InstanceData*>(instance) : &weapon->weaponData;
            if (const auto damage = DisplayDamage(*weapon, instance, extra); damage > 0) stats.damage = damage;
            if (Melee(data->type.get())) stats.speed = data->speed;
            else if (data->type.get() >= RE::WEAPON_TYPE::kBow) {
                stats.fireRate = RE::CombatFormulas::GetWeaponDisplayRateOfFire(*weapon, data);
                if (stats.damage > 0 && stats.fireRate > 0) stats.dps = WeaponDps(stats.damage, stats.fireRate, FireRateMult());
            }
        } else if (object.Is(RE::ENUM_FORM_ID::kARMO) && instance) {
            stats.armor = static_cast<const RE::TESObjectARMO::InstanceData*>(instance)->rating;
        }
        for (const auto member : kStatFields)
            if (!ValidStat(stats.*member)) stats.*member = -1;
        return stats;
    }

    Stats AidEffects(const RE::TESBoundObject* object) {
        Stats stats;
        const auto* aid = object ? object->As<RE::AlchemyItem>() : nullptr;
        const auto* values = RE::ActorValue::GetSingleton();
        if (!aid || !values) return stats;
        for (const auto* effect : aid->listOfEffects) {
            const auto* setting = effect ? effect->effectSetting : nullptr;
            if (!setting || setting->data.flags.any(RE::EffectSetting::EffectSettingData::Flag::kNoMagnitude) || effect->data.magnitude <= 0) continue;
            const bool harmful = setting->data.flags.any(RE::EffectSetting::EffectSettingData::Flag::kDetrimental);
            // As the card's scaleWithDuration rows: an effect over time counts its whole course.
            const double amount = effect->data.magnitude * std::max(effect->data.duration, 1);
            if (setting->data.primaryAV == values->rads && harmful) stats.rads = std::max(0.0, stats.rads) + amount;
            else if (setting->data.primaryAV == values->health && !harmful) stats.health = std::max(0.0, stats.health) + amount;
        }
        return stats;
    }

    std::uint32_t RadBadge(const RE::TESBoundObject* object) {
        const auto share = RadShare(AidEffects(object));
        if (share < 0) return 0;
        namespace colorblind = fusionui::colorblind;
        return RadColor(share, colorblind::Recolor(colorblind::Role::Friendly, IM_COL32(0x4C, 0xC8, 0x3C, 255)),
                        colorblind::Recolor(colorblind::Role::Quest, IM_COL32(0xF2, 0xD0, 0x2E, 255)),
                        colorblind::Recolor(colorblind::Role::Hostile, IM_COL32(0xF6, 0x31, 0x22, 255)));
    }

    std::string FavoriteKey(const RE::ExtraDataList* extra) {
        static constexpr std::array<std::string_view, 12> kEvents{"Quickkey1", "Quickkey2", "Quickkey3", "Quickkey4",  "Quickkey5",  "Quickkey6",
                                                                  "Quickkey7", "Quickkey8", "Quickkey9", "Quickkey10", "Quickkey11", "Quickkey12"};
        const auto* favorite = extra ? extra->GetByType<RE::ExtraFavorite>() : nullptr;
        const auto* controls = RE::ControlMap::GetSingleton();
        if (!favorite || !controls || favorite->quickkeyIndex < 0 || favorite->quickkeyIndex >= static_cast<std::int32_t>(kEvents.size())) return {};
        return QuickkeyLabel(controls->GetMappedKey(kEvents[static_cast<std::size_t>(favorite->quickkeyIndex)], RE::INPUT_DEVICE::kKeyboard));
    }

    std::vector<CardRow> CardExtras(const Options& options, const Stats& stats, const RE::TESBoundObject* object, bool cardHasDps) {
        if (!object) return {};
        const auto* file = object->GetFile(0);
        return CardRows(options, stats, object->Is(RE::ENUM_FORM_ID::kWEAP), cardHasDps, object->formID, file ? file->GetFilename() : std::string_view{});
    }

    std::optional<RE::BGSInventoryItem> ItemCopy(std::uint32_t handle) {
        const auto* inventory = RE::BGSInventoryInterface::GetSingleton();
        if (!inventory) return std::nullopt;
        RE::NiPointer<RE::TESObjectREFR> owner;
        for (const auto& agent : inventory->agentArray)
            if (agent.handleID == handle) {
                owner = agent.itemOwner.get();
                break;
            }
        const RE::BSAutoReadLock lock{owner && owner->inventoryList ? &owner->inventoryList->rwLock : nullptr};
        const auto* item = inventory->RequestInventoryItem(handle);
        return item ? std::optional{*item} : std::nullopt;
    }

    std::vector<PipboyRow> PipboyRowsOf(std::span<const std::uint32_t> nodeIDs) {
        struct Node {
            std::optional<std::uint32_t> form, handle, stack;
        };
        // Each key always holds one type; formID is the game's signed kind, with the same layout.
        const auto number = [](RE::PipboyValue* value) { return static_cast<RE::PipboyPrimitiveValue<std::uint32_t>*>(value)->m_value; };
        std::unordered_map<std::uint32_t, std::optional<Node>> nodes;
        for (const auto id : nodeIDs) nodes.try_emplace(id);
        if (auto* manager = RE::PipboyDataManager::GetSingleton()) {
            auto& data = manager->inventoryData;
            // Inventory changes rebuild the rows on other threads. Only the numbers are read here: the inventory's own
            // lock is never taken inside this one.
            data.LockDataGroup();
            for (auto* object : data.sortedItems) {
                const auto wanted = object ? nodes.find(object->m_id) : nodes.end();
                if (wanted == nodes.end() || wanted->second) continue;
                auto& node = wanted->second.emplace();
                // By text: GetMember's pointer compare can miss a member that is there (see FindFilterFlag).
                for (const auto& [key, value] : object->memberMap) {
                    const char* name = key.c_str();
                    if (!name || !value) continue;
                    if (!_stricmp(name, "formID")) node.form = number(value);
                    else if (!_stricmp(name, "HandleID")) node.handle = number(value);
                    else if (!_stricmp(name, "StackID"))
                        // Stacks the game merged into one row: it acts on the first.
                        if (const auto& stacks = static_cast<RE::PipboyArray*>(value)->elements; !stacks.empty() && stacks[0]) node.stack = number(stacks[0]);
                }
            }
            data.UnlockDataGroup();
        }
        std::vector<PipboyRow> rows(nodeIDs.size());
        for (std::size_t i = 0; i < rows.size(); ++i) {
            auto& row = rows[i];
            const auto& node = nodes[nodeIDs[i]];
            if (!node) continue;
            row.missing = "its row in the game's list has no form, handle or stack";
            if (!node->form || !node->handle || !node->stack) continue;
            row.missing = "its item handle is dead";
            row.item = ItemCopy(*node->handle);
            if (!row.item || !row.item->object) continue;
            row.missing = "its item handle names another item";
            if (row.item->object->formID != *node->form) continue;
            row.missing = "its stack is gone";
            row.stackIndex = *node->stack;
            row.stack = row.item->stackData.get();
            for (auto left = row.stackIndex; row.stack && left; --left) row.stack = row.stack->nextStack.get();
        }
        return rows;
    }

    PipboyRow PipboyRowOf(std::uint32_t nodeID) { return std::move(PipboyRowsOf({&nodeID, 1}).front()); }

    std::vector<fusionui::screens::hud::HoverComponent> ComponentParts(const RE::TESBoundObject* object) {
        auto* misc = object ? object->As<RE::TESObjectMISC>() : nullptr;
        if (!misc || !misc->componentData || misc->IsLooseMod()) return {};
        struct Yield {
            std::string_view name;
            std::int64_t count{};
            bool tagged{};
        };
        std::map<std::uint32_t, Yield> yield;
        auto* favorites = RE::FavoritesManager::GetSingleton();
        for (const auto& [form, value] : *misc->componentData) {
            auto* component = form ? form->As<RE::BGSComponent>() : nullptr;
            if (!component || !component->scrapItem || value.i <= 0) continue;
            auto& part = yield[component->scrapItem->formID];
            part.name = RE::TESFullName::GetFullName(*component->scrapItem);
            part.count += value.i;
            part.tagged = part.tagged || (favorites && favorites->IsComponentFavorite(component));
        }
        std::vector<fusionui::screens::hud::HoverComponent> parts;
        for (const auto& [id, part] : yield)
            if (!part.name.empty())
                parts.push_back({itemsorter::Stripped(part.name), static_cast<int>(std::min<std::int64_t>(part.count, INT32_MAX)), part.tagged});
        return parts;
    }

    std::string Text(const char* key, const char* english) { return fusionframework::translations::Text(key, english); }

    void Install() {
        typing::Install();
        itemlocks::Install();
        quickloot::Install();
        arealoot::Install();
        corpses::Install();
        corpses::highlight::Install();
        pipboylist::Install();
    }

    void BeforeLoad() {
        {
            std::lock_guard lock(g_orderMutex);
            g_orders = {};
        }
        {
            std::lock_guard lock(g_statsMutex);
            g_stats.clear();
        }
        quickloot::BeforeLoad();
        arealoot::BeforeLoad();
        corpses::BeforeLoad();
        corpses::highlight::BeforeLoad();
        pipboylist::BeforeLoad();
    }
}
