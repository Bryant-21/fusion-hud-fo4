#pragma once
#include "core/ListRules.h"
#include "fusionhud/HudExtras.h"

#include <cstdint>
#include <optional>
#include <string>

namespace RE {
    class BGSInventoryItem;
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

    // `serial` moves when the row is rebuilt.
    struct PipboyNode {
        RE::TESBoundObject* object{};
        const void* stack{};
        std::uint32_t handle{}, stackIndex{}, serial{};
    };
    void ObservePipboyRow(const RE::BGSInventoryItem* item, const void* stack, RE::PipboyObject* node, const void* handle,
                          std::uint32_t stackIndex);
    std::optional<PipboyNode> PipboyNodeOf(std::uint32_t nodeID);

    std::vector<fusionui::screens::hud::HoverComponent> ComponentParts(const RE::TESBoundObject* object);
    std::string Components(const RE::TESBoundObject* object);

    std::string Text(const char* key, const char* english);

    void Install();
    void BeforeLoad();
}
