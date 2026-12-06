#pragma once

#include "workshop/core/BlueprintRules.h"

namespace F4SE { class SerializationInterface; }

// docs/re/workshop-blueprints.md.
namespace fusionhud::workshop::modify::blueprint {
std::string Refusal(RE::TESObjectREFR& ref, std::span<const CatalogEntry> catalog);
bool Selected(std::uint32_t ref);
std::size_t SelectionSize();
bool Toggle(std::uint32_t target, std::span<const CatalogEntry> catalog, std::string& failure);
bool SelectStructure(std::uint32_t target, std::span<const CatalogEntry> catalog, std::string& failure);
bool Grow(std::span<const CatalogEntry> catalog, std::string& failure);
void ClearSelection();
std::vector<std::pair<std::string, std::uint32_t>> SelectionCosts(std::span<const CatalogEntry> catalog);

BlueprintLibrary Library();
// Saves the selection as a new blueprint (slot 0) or over the blueprint in list slot `slot` (1-based).
bool Save(std::size_t slot, std::span<const CatalogEntry> catalog, std::string& failure);
bool Delete(std::uint64_t id);

// Build. The catalog entry of each piece, or null when its recipe is gone or can't be placed.
std::vector<const CatalogEntry*> Resolve(const Blueprint& blueprint, std::span<const CatalogEntry> catalog);
// Shows `id` around the stock ghost of its pivot until another call; 0 stops it.
void Preview(std::uint64_t id, std::span<const CatalogEntry> catalog);
std::string Blocker(std::span<const CatalogEntry> catalog);
bool Place(std::span<const CatalogEntry> catalog, std::string& failure);
bool Placing();

void Tick(float seconds, bool groupSelect, std::uint32_t cursor);
void Stop(std::string_view reason);
void BeforeSave();
bool PinnedEye(RE::NiPoint3& origin, RE::NiPoint3& direction);

void Save(const F4SE::SerializationInterface* serial);
bool LoadRecord(const F4SE::SerializationInterface* serial, unsigned type, unsigned version, unsigned length);
void Revert();
}
