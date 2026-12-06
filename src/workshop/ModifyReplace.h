#pragma once

#include "workshop/core/PieceRules.h"

// docs/re/workshop-replace.md, ordering A.
namespace fusionhud::workshop::modify::replace {
std::string Refusal(RE::TESObjectREFR& ref);
bool Begin(std::uint32_t target, const CatalogEntry& candidate, std::string& failure);
void Tick(float seconds);
void Abort(std::string_view reason);
bool Active();
// The new reference once a swap has finished, then 0.
std::uint32_t TakeReplaced();
bool PinnedEye(RE::NiPoint3& origin, RE::NiPoint3& direction);
}
