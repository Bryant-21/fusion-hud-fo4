#include "pch.h"
#include "workshop/Pieces.h"
#include "workshop/WorkshopPull.h"
#include "lists/ItemSorter.h"

#include <unordered_map>

namespace fusionhud::workshop::modify {
    namespace {
        namespace provided = pull::workshop;

        std::unordered_map<RE::TESFormID, bool> g_known;

        CatalogEntry EntryOf(const engine::Entry& entry) {
            CatalogEntry keyed;
            keyed.path = entry.path;
            keyed.recipe = Identity(entry.recipe);
            keyed.object = Identity(entry.object);
            keyed.label = entry.label;
            keyed.learned = true;
            keyed.placementSupported = entry.placementSupported;
            if (const auto* bound = entry.object ? entry.object->As<RE::TESBoundObject>() : nullptr) {
                keyed.formType = static_cast<std::uint8_t>(std::to_underlying(entry.object->GetFormType()));
                const auto& [min, max] = bound->boundData;
                keyed.bounds = {min.x, min.y, min.z, max.x, max.y, max.z};
            }
            if (entry.node) {
                keyed.keyword = Identity(entry.node->filterKeyword);
                if (entry.node->sourceFormListRecipe) keyed.variantGroup = Identity(entry.node->sourceFormListRecipe);
                keyed.group = reinterpret_cast<std::uintptr_t>(entry.node->sourceFormListRecipe);
            }
            return keyed;
        }

        bool SameFolder(const CatalogEntry& a, const CatalogEntry& b) {
            return a.path.size() == b.path.size() && !a.path.empty() && std::equal(a.path.begin(), a.path.end() - 1, b.path.begin());
        }
    }

    FormKey Identity(const RE::TESForm* form) {
        if (!form || form->GetFormID() >> 24 == 0xFF) return {};
        const auto* file = form->GetFile(0);
        if (!file) return {};
        std::string plugin(file->filename);
        std::ranges::transform(plugin, plugin.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return {std::move(plugin), form->GetFormID() & (file->IsLight() ? 0xFFF : 0xFFFFFF)};
    }

    Catalog ReadCatalog() {
        Catalog catalog{engine::ReadTree(), {}};
        catalog.entries.reserve(catalog.tree.recipes.size());
        for (const auto& entry : catalog.tree.recipes) catalog.entries.push_back(EntryOf(entry));
        catalog.byObject = IndexByObject(catalog.entries);
        return catalog;
    }

    bool Known(const CatalogEntry& entry) {
        auto* recipe = FormOf<RE::BGSConstructibleObject>(entry.recipe);
        if (!recipe) return false;
        if (const auto found = g_known.find(recipe->GetFormID()); found != g_known.end()) return found->second;
        const auto* object = FormOf(entry.object);
        const bool known = provided::RecipeOf(nullptr, recipe, object ? object : recipe->GetCreatedItem()).learned.value_or(true);
        return g_known[recipe->GetFormID()] = known;
    }

    void Forget() { g_known.clear(); }

    std::vector<std::uint32_t> Replacements(Catalog& catalog, const FormKey& object) {
        auto& entries = catalog.entries;
        for (const auto at : Positions(catalog.byObject, object)) {
            const auto& old = entries[at];
            if (old.path.empty()) continue;
            const auto [first, last] = PrefixSpan(entries, std::span(old.path).first(old.path.size() - 1), &CatalogEntry::path);
            for (auto i = static_cast<std::uint32_t>(first); i < last; ++i) {
                auto& candidate = entries[i];
                if (!SameFolder(old, candidate)) continue;
                const auto& source = catalog.tree.recipes[i];
                const auto extra = provided::RecipeOf(source.node, source.recipe, source.object);
                if (extra.variantGroup) candidate.group = reinterpret_cast<std::uintptr_t>(extra.variantGroup);
                candidate.learned = extra.learned.value_or(true);
            }
        }
        return ReplaceCandidates(entries, catalog.byObject, object);
    }

    std::vector<std::pair<std::string, std::uint32_t>> RecipeCosts(const RE::BGSConstructibleObject* recipe) {
        std::vector<std::pair<std::string, std::uint32_t>> costs;
        if (!recipe || !recipe->requiredItems) return costs;
        for (const auto& item : *recipe->requiredItems)
            if (item.first) costs.emplace_back(itemsorter::Stripped(RE::TESFullName::GetFullName(*item.first)), item.second.i);
        return costs;
    }
}
