#pragma once
// UI thread.
#include "workshop/core/WorkshopRules.h"

#include <RE/W/Workshop.h>

namespace fusionhud::workshop::engine {
    using Node = RE::Workshop::WorkshopMenuNode;

    struct Folder {
        std::vector<std::uint32_t> path;
        std::uint32_t parent{UINT32_MAX};  // index of the parent folder; none for a root category
        std::string label;
        Node* node{};
    };
    struct Entry {
        std::vector<std::uint32_t> path;
        Node* node{};
        RE::BGSConstructibleObject* recipe{};
        RE::TESForm* object{};
        std::string label;
        bool placementSupported{true};
    };
    struct Tree {
        std::vector<Entry> recipes;
        std::vector<Folder> folders;
    };

    Tree ReadTree();
    // The engine builds its menu tree only in Workshop::StartWorkshop, so a tree read once holds until this moves
    // (every WorkshopModeEvent bumps it).
    std::uint64_t TreeGeneration();
    void WorkshopModeChanged();
    Node* Resolve(const Entry& entry);
    bool Within(const Entry& entry, const std::vector<std::uint32_t>& folder);

    RecipeFacts Facts(const Entry& entry, RE::TESObjectREFR* workshop, bool queryCosts);
    // The base a recipe names. A turret built from a leveled list wears a temporary base of its own (GetObjectReference),
    // as TESObjectREFR::GetOriginalObjectReference, which the engine's workshop matches recipes by.
    const RE::TESForm* RecipeBase(const RE::TESObjectREFR& ref);
    std::uint32_t StoredCount(const RE::TESForm* object);
    std::uint32_t AvailableCount(const Entry& entry);
    bool StageReplacement(const Entry& entry);

    bool SelectRecipe(const Entry& entry, bool waive);
    bool SelectedNodeMatches(const Entry& entry);
    bool SelectedRecipeMatches(const Entry& entry);
    bool CardMatchesSelection(const Entry& entry);
    Ratings RatingsOf(const Entry& entry);
    Ratings RatingsOf(const RE::TESObjectREFR& ref);

    bool ModifyMode();
    bool EditingObject();
    std::uint32_t AvailableSelected();
    // Build mode's selected recipe has perks the player lacks, and god mode builds it anyway.
    bool GodModeWaivesSelected();
    float Budget();
    std::optional<Settlement> ReadSettlement(RE::TESObjectREFR* workshop);
    void RefreshSelectedPlacement(bool supported, bool waive);

    struct EditTarget {
        std::uint32_t id{};
        RE::ObjectRefHandle ref;  // kept across reads: stores, scraps and Sim Settlements 2 plot rebuilds delete it
        bool holding{}, wire{}, canWire{}, canRepair{};
        std::string label;
        std::uint32_t built{}, stored{};
        std::optional<Assignment> settler;
        std::optional<std::string> worker;  // of an object a settler works: who has it, empty while nobody does
    };
    EditTarget ReadEditTarget(RE::TESObjectREFR* workshop);
    std::vector<std::pair<std::string, std::uint32_t>> ScrapRewards(const RE::TESObjectREFR& ref);
    bool SetModifyMode(bool modify, bool waive);
    bool PerformEdit(Act act, const EditTarget& expected, RE::TESObjectREFR* workshop);
    void ExitWorkshop();
    // True while PerformEdit hands the stock menu a button of its own: the host's input hook passes it through.
    bool SendingButton();
}
