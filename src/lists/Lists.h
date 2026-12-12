#pragma once
#include "core/ListRules.h"
#include "fusionhud/HudExtras.h"

#include <cstdint>
#include <optional>
#include <string>

namespace RE {
    class BGSInventoryItem;
    class ExtraDataList;
    class TESBoundObject;
    class PipboyObject;
}
namespace Scaleform::GFx { class Movie; }

namespace fusionhud::lists {
    Options Settings();

    enum class Scope : std::size_t { Pipboy, QuickLoot, Trade, Count };
    Order StartOrder(Scope scope);
    void RememberOrder(Scope scope, Order order);

    // PopulateItemCardInfo needs a movie to build its rows in. Cached per stack until the stack, its instance or count
    // changes.
    Stats StackStats(const RE::BGSInventoryItem& item, std::uint32_t stackIndex, std::optional<float> weight, Scaleform::GFx::Movie* movie);
    Stats FormStats(const RE::TESBoundObject& object, RE::ExtraDataList* extra);
    // Its ExtraInstanceData, else built from its attached mods (ExamineMenu's way), else the base form's. `built` keeps
    // a built one alive.
    const RE::TBO_InstanceData* InstanceOf(const RE::TESBoundObject& object, RE::ExtraDataList* extra,
                                           RE::BSTSmartPointer<RE::TBO_InstanceData>& built);
    // nsInventoryUserUIInterface::GetInventoryDisplayDamageHelper: the item card's damage for the instance.
    float DisplayDamage(RE::TESObjectWEAP& weapon, const RE::TBO_InstanceData* instance, RE::ExtraDataList* extra);

    // Rads count only from harmful effects: RadAway restores them.
    Stats AidEffects(const RE::TESBoundObject* object);
    std::uint32_t RadBadge(const RE::TESBoundObject* object);
    std::string FavoriteKey(const RE::ExtraDataList* extra);
    std::vector<CardRow> CardExtras(const Options& options, const Stats& stats, const RE::TESBoundObject* object, bool cardHasDps);

    // `serial` moves when the row is rebuilt.
    struct PipboyNode {
        RE::TESBoundObject* object{};
        const void* stack{};
        std::uint32_t handle{}, stackIndex{}, serial{};
    };
    void ObservePipboyRow(const RE::BGSInventoryItem* item, const void* stack, RE::PipboyObject* node, const void* handle,
                          std::uint32_t stackIndex);
    std::optional<PipboyNode> PipboyNodeOf(std::uint32_t nodeID);
    // The item behind an inventory interface handle, copied under its owner's inventory lock: a script's AddItem or
    // RemoveItem moves the items, and the copy keeps its stacks alive after the lock. Providers are asked after it.
    std::optional<RE::BGSInventoryItem> ItemCopy(std::uint32_t handle);

    std::vector<fusionui::screens::hud::HoverComponent> ComponentParts(const RE::TESBoundObject* object);

    std::string Text(const char* key, const char* english);

    void Install();
    void BeforeLoad();
}
