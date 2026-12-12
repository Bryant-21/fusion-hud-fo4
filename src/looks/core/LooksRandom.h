#pragma once
// Index-based rather than a Preset because every apply call takes a list index; a Preset holds forms and would need
// the engine's lists to map back.
#include "looks/core/Looks.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <vector>

namespace fusionhud::looks {
    inline constexpr float kSculptSpread = 0.35F;  // keeps random sculpts plausible; the engine allows [-1, 1]
    inline constexpr float kWeightTriangleHeight = 0.8660254F;  // apex at y = 0, as LooksLayout's weight triangle

    struct Roll {
        std::optional<int> characterPreset, hair, beard, eyes, hairColor, skinTone;
        struct RegionPreset {
            std::uint32_t region = kNoRegion;
            int index = 0;
            std::optional<float> intensity;  // morph groups whose presets support intensity only
        };
        std::vector<RegionPreset> regionPresets;
        std::vector<action::SculptAxis> sculpt;
        struct ExtraPick {
            int group = 0, index = 0;
            float intensity = 1.0F;
            std::optional<std::uint32_t> color;
        };
        bool clearExtras = false;  // part::kExtras: a Roll only adds extras, so the old ones go first
        std::vector<ExtraPick> extras;
        std::optional<WeightPoint> weight;
    };

    namespace random_detail {
        // Not std::uniform_*_distribution: those differ between standard libraries, and a seed should roll the same face everywhere.
        inline float Unit(std::mt19937& rng) {
            return static_cast<float>(rng() - std::mt19937::min()) / (static_cast<float>(std::mt19937::max() - std::mt19937::min()) + 1.0F);
        }
        inline float Between(std::mt19937& rng, float lo, float hi) { return std::min(hi, lo + (hi - lo) * Unit(rng)); }
        inline int Below(std::mt19937& rng, int count) { return static_cast<int>(rng() % static_cast<std::uint32_t>(count)); }

        inline std::optional<int> Pick(std::mt19937& rng, const Choices& choices) {
            if (choices.entries.empty()) return std::nullopt;
            return Below(rng, static_cast<int>(choices.entries.size()));
        }

        inline bool NameHas(const std::string& name, std::string_view word) {
            return std::search(name.begin(), name.end(), word.begin(), word.end(),
                               [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == b; }) != name.end();
        }
    }

    // Rolls `parts` within the View's lists (the engine already filtered them to the current race, sex and playable options).
    // Haircut keeps hair, beard and hair colour; BodyMod drops the character preset and hair. The main thread applies a Roll
    // in order. `wild` drops the plausibility limits: full sculpt range on every region, any intensity, more extras
    // (face paint too) and anywhere on the weight triangle.
    inline Roll Randomize(Parts parts, const View& view, std::mt19937& rng, bool wild = false) {
        using namespace random_detail;
        if (view.editMode == EditMode::Haircut) parts &= part::kHair | part::kBeard | part::kHairColor;
        if (view.editMode == EditMode::BodyMod) parts &= ~(part::kCharacterPreset | part::kHair);

        Roll roll;
        if ((parts & part::kCharacterPreset) && !view.characterPresets.empty())
            roll.characterPreset = Below(rng, static_cast<int>(view.characterPresets.size()));
        if (parts & part::kHair) roll.hair = Pick(rng, view.hair);
        if ((parts & part::kBeard) && !view.female) roll.beard = Pick(rng, view.beard);
        if (parts & part::kEyes) roll.eyes = Pick(rng, view.eyes);
        if (parts & part::kHairColor) roll.hairColor = Pick(rng, view.hairColor);
        if (parts & part::kSkinTone) roll.skinTone = Pick(rng, view.skinTone);

        for (const auto& region : view.regions) {
            if (region.presetCount <= 0 || region.id == kNoRegion) continue;
            if (!(parts & (region.customization ? part::kCustomization : part::kMorphs))) continue;
            Roll::RegionPreset pick{region.id, Below(rng, region.presetCount), std::nullopt};
            if (!region.customization && region.presetsSupportIntensity) pick.intensity = Between(rng, wild ? 0.01F : 0.2F, 1.0F);
            roll.regionPresets.push_back(pick);
        }

        if (parts & part::kSculpt) {
            for (const auto& region : view.regions) {
                if (region.id == kNoRegion || (!wild && Unit(rng) >= 0.7F)) continue;
                for (const auto& axis : region.axes) {
                    // Two uniforms averaged: most values stay small, the full spread is rare.
                    const float value = wild ? Between(rng, -1.0F, 1.0F)
                                             : (Between(rng, -1.0F, 1.0F) + Between(rng, -1.0F, 1.0F)) * 0.5F * kSculptSpread;
                    roll.sculpt.push_back({region.id, axis.axis, axis.slider, value});
                }
            }
        }

        roll.clearExtras = (parts & part::kExtras) != 0 && !view.fixedHead;
        if (parts & part::kExtras) {
            for (int group = 0; group < static_cast<int>(view.extras.size()); ++group) {
                const auto& entries = view.extras[group].entries;
                if (entries.empty() || (!wild && NameHas(view.extras[group].name, "paint"))) continue;
                const float chance = Unit(rng);
                const int count = std::min(wild ? Below(rng, 4) : chance < 0.6F ? 0 : chance < 0.9F ? 1 : 2, static_cast<int>(entries.size()));
                std::vector<int> chosen;
                while (static_cast<int>(chosen.size()) < count) {
                    const int index = Below(rng, static_cast<int>(entries.size()));
                    if (std::ranges::find(chosen, index) != chosen.end()) continue;
                    chosen.push_back(index);
                    Roll::ExtraPick pick{group, index, Between(rng, 0.3F, 1.0F), std::nullopt};
                    if (entries[index].colorCount > 1) pick.color = static_cast<std::uint32_t>(Below(rng, entries[index].colorCount));
                    roll.extras.push_back(pick);
                }
            }
        }

        if ((parts & part::kWeight) && wild) {
            // Uniform over the triangle: sqrt spreads rows by their width.
            const float y = kWeightTriangleHeight * std::sqrt(Unit(rng));
            roll.weight = WeightPoint{0.5F + (Unit(rng) - 0.5F) * y / kWeightTriangleHeight, y};
        } else if (parts & part::kWeight) {
            roll.weight = WeightPoint{Between(rng, 0.25F, 0.75F), Between(rng, 0.25F, 0.75F)};
        }
        return roll;
    }
}
