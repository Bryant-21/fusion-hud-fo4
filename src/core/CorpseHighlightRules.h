#pragma once
#include "fusionui/modern/Theme.h"

#include <algorithm>
#include <cstdint>
#include <string_view>
#include <unordered_set>

namespace fusionhud::corpses::highlight {
    // Fallout4.esm templates: DetectLifeFXS (vein-noise fill and rim, additive), DetectLifePATargetFXS
    // (Effects\ScanLines02_d.DDS scrolling at U 0.25 on projected UVs). Not DetectLifeHostileFXS: it blends with Subtract,
    // so a rim in the HUD colour darkens the corpse instead of lighting it and nothing shows.
    inline constexpr std::uint32_t kDetectLifeFXS = 0x22517C;
    inline constexpr std::uint32_t kDetectLifePATargetFXS = 0x247A3F;
    inline constexpr std::uint32_t kEncTypeLegendary = 0x1CF26C;

    enum class Look { kFallout4, kFallout76, kStarfield, kPipBoy3000, kSkyrim };

    inline Look LookFor(fusionui::modern::theme::Family family) {
        using Family = fusionui::modern::theme::Family;
        switch (family) {
        case Family::Fallout76: return Look::kFallout76;  // fo76 and fo76minimal
        case Family::Starfield: return Look::kStarfield;
        case Family::Fallout3:
        case Family::NewVegas: return Look::kPipBoy3000;
        case Family::Skyrim: return Look::kSkyrim;
        default: return Look::kFallout4;
        }
    }

    inline std::uint32_t TemplateFor(Look look) {
        switch (look) {
        case Look::kStarfield:
        case Look::kPipBoy3000: return kDetectLifePATargetFXS;
        default: return kDetectLifeFXS;
        }
    }

    // EffectShaderData colours: r | g << 8 | b << 16.
    constexpr std::uint32_t Rgb(std::uint32_t r, std::uint32_t g, std::uint32_t b) { return r | g << 8 | b << 16; }
    // An NiColor's 0..1 channels (HUDMenuUtils::GetGameplayHUDColor), rounded as the FusionUI host rounds the HUD's ink.
    constexpr std::uint32_t FromUnit(float r, float g, float b) {
        const auto byte = [](float value) { return static_cast<std::uint32_t>(std::clamp(value, 0.0F, 1.0F) * 255.0F + 0.5F); };
        return Rgb(byte(r), byte(g), byte(b));
    }
    inline constexpr std::uint32_t kGold = Rgb(255, 196, 64);
    inline constexpr std::uint32_t kGrayscaleToColor = 0x2;  // EFSH flag: fill colour from the palette, not the keys

    // The fill keys are read every frame; the rim colour only when an effect starts.
    template <class Data>
    void Tune(Data& d, Look look, bool legendary, std::uint32_t hudColor) {
        const auto fill = [&](std::uint32_t one, std::uint32_t two, std::uint32_t three) {
            d.fillColor1 = one;
            d.fillColor2 = two;
            d.fillColor3 = three;
        };
        switch (look) {
        case Look::kFallout4:
            d.fillAlphaPersistentPercent = d.fillAlphaFullPercent = d.fillAlphaPulseAmplitude = 0.0F;
            d.edgeColor = legendary ? kGold : hudColor;
            d.edgeAlphaPulseAmplitude = 0.0F;
            d.edgeAlphaPersistentPercent = 1.0F;
            d.edgeAlphaFullPercent = 1.0F;
            break;
        case Look::kFallout76:
            // The fill fades from black to warm orange over 7 s and pulses; it settles at fill 0.40, rim 0.70.
            fill(0, 0, legendary ? Rgb(238, 155, 64) : Rgb(215, 151, 81));
            d.fillColorScaleA[0] = d.fillColorScaleA[1] = d.fillColorScaleA[2] = 0.5F;
            d.fillColorTimeA[0] = 0.0F;
            d.fillColorTimeA[1] = 2.0F;
            d.fillColorTimeA[2] = 7.0F;
            d.fillAlphaFadeInTime = d.edgeAlphaFadeInTime = 3.0F;
            d.fillAlphaFullTime = d.edgeAlphaFullTime = 2.0F;
            d.fillAlphaFadeOutTime = d.edgeAlphaFadeOutTime = 0.1F;
            d.fillAlphaPersistentPercent = 0.4F;
            d.fillAlphaFullPercent = 0.6F;
            d.edgeAlphaPersistentPercent = 0.7F;
            d.edgeAlphaFullPercent = 0.9F;
            d.fillAlphaPulseAmplitude = d.edgeAlphaPulseAmplitude = 0.32F;
            d.fillAlphaPulseFrequency = d.edgeAlphaPulseFrequency = legendary ? 0.75F : 0.5F;
            d.fillTextureUAnimSpeed = 0.1F;
            d.fillTextureVAnimSpeed = 0.0F;
            d.edgeExponentValue = 0.3F;
            d.edgeColor = legendary ? Rgb(255, 185, 108) : Rgb(244, 227, 208);
            break;
        case Look::kStarfield:
        case Look::kPipBoy3000: {
            // The power-armour targeting scanlines, coloured by the keys instead of their palette, and kept at half
            // strength after the fade-in (the template settles at 1.8%, where the lines vanish).
            const auto tint = legendary ? (look == Look::kStarfield ? Rgb(255, 170, 40) : kGold)
                                        : (look == Look::kStarfield ? Rgb(255, 40, 32) : hudColor);
            d.flags &= ~kGrayscaleToColor;
            fill(tint, tint, tint);
            d.edgeColor = tint;
            d.fillAlphaPersistentPercent = 0.5F;
            d.fillAlphaFullPercent = 0.6F;
            break;
        }
        case Look::kSkyrim:
            fill(legendary ? Rgb(255, 215, 140) : Rgb(200, 220, 255), legendary ? Rgb(255, 215, 140) : Rgb(200, 220, 255),
                 legendary ? Rgb(255, 215, 140) : Rgb(200, 220, 255));
            d.edgeColor = legendary ? Rgb(255, 235, 180) : Rgb(255, 255, 255);
            d.fillAlphaPersistentPercent = 0.35F;
            d.edgeAlphaPersistentPercent = 0.6F;
            d.fillAlphaPulseAmplitude = 0.3F;
            d.edgeAlphaPulseAmplitude = 0.2F;
            d.fillAlphaPulseFrequency = d.edgeAlphaPulseFrequency = 0.25F;
            break;
        }
    }

    enum class Unhighlight { kInspect, kLoot, kEmpty };
    inline Unhighlight ParseUnhighlight(std::string_view value) {
        return value == "loot" ? Unhighlight::kLoot : value == "empty" ? Unhighlight::kEmpty : Unhighlight::kInspect;
    }

    // Kills come from the shared MarkerCache.
    class State {
    public:
        void RecordDeath(std::uint32_t actor) {
            inspected_.erase(actor);
            looted_.erase(actor);
        }
        void MarkInspected(std::uint32_t actor) { inspected_.insert(actor); }
        void MarkLooted(std::uint32_t actor) { looted_.insert(actor); }

        bool Retired(std::uint32_t actor, Unhighlight mode) const {
            return mode == Unhighlight::kInspect ? inspected_.contains(actor) : mode == Unhighlight::kLoot && looted_.contains(actor);
        }

        void Clear() {
            inspected_.clear();
            looted_.clear();
        }

    private:
        std::unordered_set<std::uint32_t> inspected_, looted_;
    };
}
