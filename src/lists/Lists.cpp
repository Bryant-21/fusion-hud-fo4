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

        struct CachedStats {
            const RE::ExtraDataList* extra;
            const RE::TBO_InstanceData* instance;
            std::uint32_t count;
            float weight;
            bool card;
            Stats stats;
        };
        std::mutex g_statsMutex;
        std::map<std::pair<const RE::BGSInventoryItem*, std::uint32_t>, CachedStats> g_stats;

        std::mutex g_nodeMutex;
        std::unordered_map<std::uint32_t, PipboyNode> g_nodes;
        std::uint32_t g_nodeSerial{};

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
            std::vector<std::string> texts, ids;
            texts.reserve(rows.GetArraySize());
            ids.reserve(rows.GetArraySize());
            std::vector<StatRow> source;
            for (std::uint32_t i = 0; i < rows.GetArraySize(); ++i) {
                Value row, value;
                if (!rows.GetElement(i, &row) || !row.IsObject()) continue;
                double number = Number(row, "value", -1);
                if (number < 0 && row.GetMember("value", &value) && value.IsString()) number = StatNumber(value.GetString());
                if (Flag(row, "scaleWithDuration")) number *= Number(row, "duration", 1);
                texts.push_back(String(row, "text"));
                ids.push_back(String(row, "id"));
                source.push_back({texts.back(), ids.back(), number, static_cast<int>(Number(row, "damageType", -1))});
            }
            return lists::CardStats(source);
        }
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
        const auto key = std::pair{&item, stackIndex};
        {
            std::lock_guard lock(g_statsMutex);
            if (const auto found = g_stats.find(key); found != g_stats.end() && found->second.extra == stack->extra.get() &&
                                                      found->second.instance == instance && found->second.count == stack->count &&
                                                      found->second.weight == weight && (found->second.card || !movie))
                return found->second.stats;
        }
        Stats stats = movie ? EngineCardStats(item, stackIndex, *movie) : Stats{};
        stats.weight = std::isfinite(weight) && weight >= 0 ? weight : -1;
        stats.value = static_cast<double>(item.GetInventoryValue(stackIndex, false));
        SetCount(stats, stack->count);
        std::lock_guard lock(g_statsMutex);
        if (g_stats.size() > 4096) g_stats.clear();
        g_stats.insert_or_assign(key, CachedStats{stack->extra.get(), instance, stack->count, weight, movie != nullptr, stats});
        return stats;
    }

    void ObservePipboyRow(const RE::BGSInventoryItem* item, const void* stack, RE::PipboyObject* node, const void* handle,
                          std::uint32_t stackIndex) {
        if (!item || !item->object || !node || !handle) return;
        std::lock_guard lock(g_nodeMutex);
        g_nodes.insert_or_assign(node->m_id, PipboyNode{item->object, stack,
                                                        static_cast<const RE::InventoryInterface::Handle*>(handle)->id, stackIndex,
                                                        ++g_nodeSerial});
    }

    std::optional<PipboyNode> PipboyNodeOf(std::uint32_t nodeID) {
        std::lock_guard lock(g_nodeMutex);
        const auto found = g_nodes.find(nodeID);
        return found == g_nodes.end() ? std::nullopt : std::optional{found->second};
    }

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
                parts.push_back({std::string(part.name), static_cast<int>(std::min<std::int64_t>(part.count, INT32_MAX)), part.tagged});
        return parts;
    }

    std::string Components(const RE::TESBoundObject* object) {
        std::string text;
        for (const auto& part : ComponentParts(object)) text += (text.empty() ? "" : ", ") + hovercard::Label(part);
        return text;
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
        {
            std::lock_guard lock(g_nodeMutex);
            g_nodes.clear();
        }
        quickloot::BeforeLoad();
        arealoot::BeforeLoad();
        corpses::BeforeLoad();
        corpses::highlight::BeforeLoad();
        pipboylist::BeforeLoad();
    }
}
