#pragma once
// UI thread.
#include "workshop/Catalog.h"
#include "workshop/core/PieceRules.h"
#include "fusionframework/FormLookup.h"

namespace fusionhud::workshop::modify {
    // A form's plugin (lowercased) and local id; empty for runtime-created forms.
    FormKey Identity(const RE::TESForm* form);

    template <class T = RE::TESForm>
    T* FormOf(const FormKey& key) {
        return key.plugin.empty() ? nullptr : fusionframework::forms::LookupForm<T>(key.object, key.plugin);
    }

    // Read once per workshop session (engine::TreeGeneration); entries parallel tree.recipes, in depth-first order.
    struct Catalog {
        engine::Tree tree;
        std::vector<CatalogEntry> entries;
        ObjectIndex byObject;
    };
    Catalog ReadCatalog();

    // Whether the player knows the recipe: the providers' answer (Tales' plans), true without one. Cached until Forget.
    bool Known(const CatalogEntry& entry);
    void Forget();

    std::vector<std::uint32_t> Replacements(Catalog& catalog, const FormKey& object);

    std::vector<std::pair<std::string, std::uint32_t>> RecipeCosts(const RE::BGSConstructibleObject* recipe);

    RE::TESObjectREFR* Workbench();

    inline engine::Entry EngineEntry(const CatalogEntry& entry) {
        auto* recipe = FormOf<RE::BGSConstructibleObject>(entry.recipe);
        return {.path = entry.path, .recipe = recipe, .object = FormOf(entry.object), .label = entry.label,
                .placementSupported = entry.placementSupported};
    }
    inline std::uint32_t AvailableCount(const CatalogEntry& entry) { return engine::AvailableCount(EngineEntry(entry), Workbench()); }
    inline bool SelectRecipe(const CatalogEntry& entry) { return engine::SelectRecipe(EngineEntry(entry), false); }
    inline bool StageReplacement(const CatalogEntry& entry) { return engine::StageReplacement(EngineEntry(entry)); }
    inline std::vector<std::pair<std::string, std::uint32_t>> RecipeCosts(const CatalogEntry& entry) {
        return RecipeCosts(FormOf<RE::BGSConstructibleObject>(entry.recipe));
    }
}
