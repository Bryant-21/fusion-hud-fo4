#pragma once

#include "workshop/core/LockRules.h"

// docs/re/workshop-lock.md, owner access H.
namespace fusionhud::workshop::modify::lock {
void Install();
std::string Refusal(RE::TESObjectREFR& ref);
int Level(RE::TESObjectREFR& ref);
std::string Label(std::size_t option);
std::string Describe(RE::TESObjectREFR& ref);
const RE::BGSConstructibleObject* Recipe(std::size_t option);
bool Affordable(std::size_t option);
bool Apply(std::uint32_t target, std::size_t option, std::string& failure);
}
