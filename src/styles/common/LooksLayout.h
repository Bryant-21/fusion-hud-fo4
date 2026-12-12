#pragma once
#include "core/ColorPicker.h"
#include "looks/core/Looks.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <string>
#include <string_view>
#include <vector>

namespace fusionhud::looks::layout {
    inline constexpr Tab kAllTabs[]{Tab::Presets, Tab::Face, Tab::Hair, Tab::Body, Tab::Extras};

    inline std::vector<Tab> TabsFor(EditMode mode, bool fixedHead = false) {
        if (mode == EditMode::Haircut) return {Tab::Hair};
        if (fixedHead) return {Tab::Presets, Tab::Hair, Tab::Body};
        return {std::begin(kAllTabs), std::end(kAllTabs)};
    }

    inline Tab ShownTab(EditMode mode, Tab tab, bool fixedHead = false) {
        const auto tabs = TabsFor(mode, fixedHead);
        return std::ranges::find(tabs, tab) != tabs.end() ? tab : tabs.front();
    }

    inline Tab CycleTab(EditMode mode, Tab tab, int step, bool fixedHead = false) {
        const auto tabs = TabsFor(mode, fixedHead);
        const auto at = std::ranges::find(tabs, ShownTab(mode, tab, fixedHead)) - tabs.begin();
        const auto count = static_cast<std::ptrdiff_t>(tabs.size());
        return tabs[static_cast<std::size_t>(((at + step) % count + count) % count)];
    }

    enum class SectionKind { CharacterPresets, SavedPresets, LooksMenuPresets, Randomize, Feature, Region, Weight, Shape, Morphs, Overlays, Clothes, Extras };

    struct Section {
        SectionKind kind;
        Feature feature = Feature::Hair;
        std::uint32_t region = kNoRegion;
        int group = -1;
        std::string_view key, english;
        std::string text;
    };

    inline const Choices* FeatureChoices(const View& view, Feature feature) {
        switch (feature) {
        case Feature::Hair: return &view.hair;
        case Feature::HairColor: return &view.hairColor;
        case Feature::Beard: return &view.beard;
        case Feature::Eyes: return &view.eyes;
        case Feature::SkinTone: return &view.skinTone;
        case Feature::Skin: return &view.skin;
        case Feature::Origin: return &view.origin;
        default: return nullptr;
        }
    }

    // body::MorphGroup's.
    inline constexpr std::array<std::pair<std::string_view, std::string_view>, 7> kMorphGroups{{{"$FusionHUD_LooksMorphsBreasts", "Sliders: breasts"},
                                                                                                {"$FusionHUD_LooksMorphsWaist", "Sliders: waist and belly"},
                                                                                                {"$FusionHUD_LooksMorphsHips", "Sliders: hips and butt"},
                                                                                                {"$FusionHUD_LooksMorphsLegs", "Sliders: legs"},
                                                                                                {"$FusionHUD_LooksMorphsArms", "Sliders: arms"},
                                                                                                {"$FusionHUD_LooksMorphsTorso", "Sliders: torso"},
                                                                                                {"$FusionHUD_LooksMorphsOther", "Sliders: other"}}};

    inline std::vector<Section> Sections(const View& view, Tab tab) {
        std::vector<Section> out;
        const auto feature = [&](Feature f, std::string_view key, std::string_view english) {
            if (!FeatureChoices(view, f)->entries.empty()) out.push_back({.kind = SectionKind::Feature, .feature = f, .key = key, .english = english});
        };
        switch (tab) {
        case Tab::Presets:
            feature(Feature::Origin, "$FusionHUD_Race", "Race");
            if (!view.characterPresets.empty())
                out.push_back({.kind = SectionKind::CharacterPresets, .key = "$FusionHUD_LooksCharacters", .english = "Characters"});
            out.push_back({.kind = SectionKind::SavedPresets, .key = "$FusionHUD_LooksSaved", .english = "Saved looks"});
            if (!view.looksMenuPresets.empty())
                out.push_back({.kind = SectionKind::LooksMenuPresets, .key = "$FusionHUD_LooksMenuPresets", .english = "LooksMenu presets"});
            out.push_back({.kind = SectionKind::Randomize, .key = "$FusionHUD_LooksRandomize", .english = "Randomize"});
            break;
        case Tab::Face:
            feature(Feature::SkinTone, "$FusionHUD_LooksSkinTone", "Skin tone");
            feature(Feature::Eyes, "$FusionHUD_LooksEyeColor", "Eye color");
            for (const auto& region : view.regions) out.push_back({.kind = SectionKind::Region, .region = region.id, .text = region.name});
            break;
        case Tab::Hair:
            feature(Feature::Hair, "$FusionHUD_LooksHair", "Hair");
            feature(Feature::HairColor, "$FusionHUD_LooksHairColor", "Hair color");
            feature(Feature::Beard, "$FusionHUD_LooksBeard", "Beard");
            break;
        case Tab::Body:
            out.push_back({.kind = SectionKind::Weight, .key = "$FusionHUD_LooksWeight", .english = "Weight"});
            if (view.shape) out.push_back({.kind = SectionKind::Shape, .key = "$FusionHUD_LooksBodyShape", .english = "Body shape"});
            if (!view.morphs.empty()) {
                out.push_back({.kind = SectionKind::Morphs, .key = "$FusionHUD_LooksMorphs", .english = "All body sliders"});
                for (int i = 0; i < static_cast<int>(kMorphGroups.size()); ++i)
                    if (std::ranges::contains(view.morphs, i, &MorphRow::group))
                        out.push_back({.kind = SectionKind::Morphs, .group = i, .key = kMorphGroups[static_cast<std::size_t>(i)].first, .english = kMorphGroups[static_cast<std::size_t>(i)].second});
            }
            feature(Feature::Skin, "$FusionHUD_LooksSkin", "Skin");
            if (!view.overlays.empty()) out.push_back({.kind = SectionKind::Overlays, .key = "$FusionHUD_LooksOverlays", .english = "Overlays"});
            if (view.undressed) out.push_back({.kind = SectionKind::Clothes, .key = "$FusionHUD_LooksDress", .english = "Put clothes on"});
            else if (view.canUndress) out.push_back({.kind = SectionKind::Clothes, .key = "$FusionHUD_LooksUndress", .english = "Take clothes off"});
            break;
        case Tab::Extras:
            for (int i = 0; i < static_cast<int>(view.extras.size()); ++i)
                if (!view.extras[static_cast<std::size_t>(i)].entries.empty())
                    out.push_back({.kind = SectionKind::Extras, .group = i, .text = view.extras[static_cast<std::size_t>(i)].name});
            break;
        }
        return out;
    }

    inline int SectionOfRegion(const std::vector<Section>& sections, std::uint32_t region) {
        for (int i = 0; i < static_cast<int>(sections.size()); ++i)
            if (sections[static_cast<std::size_t>(i)].kind == SectionKind::Region && sections[static_cast<std::size_t>(i)].region == region) return i;
        return -1;
    }

    inline const Region* FindRegion(const View& view, std::uint32_t id) {
        const auto it = std::ranges::find(view.regions, id, &Region::id);
        return it == view.regions.end() ? nullptr : &*it;
    }

    inline bool Matches(std::string_view text, std::string_view filter) {
        if (filter.empty()) return true;
        const auto lower = [](unsigned char c) { return static_cast<char>(std::tolower(c)); };
        return std::ranges::search(text, filter, {}, lower, lower).begin() != text.end();
    }

    enum class RowKind {
        Entry,            // a Choices entry: the section's feature, or Morphs (the region's presets)
        Axis,
        Intensity,
        Extra,
        CharacterPreset,
        SaveNew,          // "Save current look ..."
        Saved,
        LooksMenuPreset,
        Part,             // a Randomize part toggle; index is the part bit's position
        RandomizeGo,
        RandomizeWild,
        ClearExtras,
        CustomColor,      // opens the color picker; index is the extra's or overlay's, or 0 for the skin tone
        Adjust,           // opens an overlay's rows: its color above and those below
        Opacity,
        MoveX,
        MoveY,
        Width,
        Height,
        Raise,
        Lower,
        ResetOverlay,
        BodySlider,
        ResetShape,
        Morph,
        ResetMorphs,
        Overlay,
    };

    struct Row {
        RowKind kind;
        int index = 0;
    };

    inline constexpr int kPartCount = 11;

    inline bool Tintable(const Extra& extra) { return extra.intensity > 0 && extra.colorCount > 1; }

    inline std::vector<Row> Rows(const View& view, const Section& section, std::string_view filter, int openOverlay = -1) {
        std::vector<Row> out;
        const auto color = [&](int index) {
            if (filter.empty()) out.push_back({RowKind::CustomColor, index});
        };
        const auto entries = [&](const std::vector<Entry>& list) {
            for (int i = 0; i < static_cast<int>(list.size()); ++i)
                if (Matches(list[static_cast<std::size_t>(i)].text, filter)) out.push_back({RowKind::Entry, i});
        };
        switch (section.kind) {
        case SectionKind::CharacterPresets:
            for (int i = 0; i < static_cast<int>(view.characterPresets.size()); ++i)
                if (Matches(view.characterPresets[static_cast<std::size_t>(i)], filter)) out.push_back({RowKind::CharacterPreset, i});
            break;
        case SectionKind::SavedPresets:
            out.push_back({RowKind::SaveNew});
            for (int i = 0; i < static_cast<int>(view.savedPresets.size()); ++i)
                if (Matches(view.savedPresets[static_cast<std::size_t>(i)].name, filter)) out.push_back({RowKind::Saved, i});
            break;
        case SectionKind::LooksMenuPresets:
            for (int i = 0; i < static_cast<int>(view.looksMenuPresets.size()); ++i)
                if (Matches(view.looksMenuPresets[static_cast<std::size_t>(i)].name, filter)) out.push_back({RowKind::LooksMenuPreset, i});
            break;
        case SectionKind::Randomize:
            for (int i = 0; i < kPartCount; ++i) out.push_back({RowKind::Part, i});
            out.push_back({RowKind::RandomizeGo});
            out.push_back({RowKind::RandomizeWild});
            break;
        case SectionKind::Feature:
            if (section.feature == Feature::SkinTone) color(0);
            entries(FeatureChoices(view, section.feature)->entries);
            break;
        case SectionKind::Region:
            // Only the selected region's data is in the View: the section waits for SelectRegion to land.
            if (const auto* region = FindRegion(view, section.region); region && view.selectedRegion == section.region) {
                for (int i = 0; i < static_cast<int>(region->axes.size()); ++i) out.push_back({RowKind::Axis, i});
                if (region->presetsSupportIntensity && region->presetIndex >= 0) out.push_back({RowKind::Intensity});
                entries(view.regionPresets.entries);
            }
            break;
        case SectionKind::Shape:
            if (!view.shape) break;
            for (int i = 0; i < static_cast<int>(body::kSliders); ++i) out.push_back({RowKind::BodySlider, i});
            out.push_back({RowKind::ResetShape});
            break;
        case SectionKind::Morphs:
            for (int i = 0; i < static_cast<int>(view.morphs.size()); ++i) {
                const auto& morph = view.morphs[static_cast<std::size_t>(i)];
                if ((section.group < 0 || morph.group == section.group) && Matches(morph.name, filter)) out.push_back({RowKind::Morph, i});
            }
            if (filter.empty()) out.push_back({RowKind::ResetMorphs});
            break;
        case SectionKind::Overlays: {
            const bool order = std::ranges::count(view.overlays, true, &OverlayEntry::applied) > 1;
            for (int i = 0; i < static_cast<int>(view.overlays.size()); ++i) {
                const auto& overlay = view.overlays[static_cast<std::size_t>(i)];
                if (Matches(overlay.text, filter)) out.push_back({RowKind::Overlay, i});
                if (!overlay.applied || !filter.empty() || !(overlay.tintable || overlay.transformable || order)) continue;
                out.push_back({RowKind::Adjust, i});
                if (i != openOverlay) continue;
                const auto add = [&](bool when, std::initializer_list<RowKind> kinds) {
                    for (const auto kind : kinds)
                        if (when) out.push_back({kind, i});
                };
                add(overlay.tintable, {RowKind::CustomColor, RowKind::Opacity});
                add(overlay.transformable, {RowKind::MoveX, RowKind::MoveY, RowKind::Width, RowKind::Height});
                add(order, {RowKind::Raise, RowKind::Lower});
                add(overlay.tintable || overlay.transformable, {RowKind::ResetOverlay});
            }
            break;
        }
        case SectionKind::Weight:
        case SectionKind::Clothes: break;
        case SectionKind::Extras: {
            const auto& group = view.extras[static_cast<std::size_t>(section.group)].entries;
            for (int i = 0; i < static_cast<int>(group.size()); ++i) {
                const auto& extra = group[static_cast<std::size_t>(i)];
                if (Matches(extra.name, filter)) out.push_back({RowKind::Extra, i});
                if (Tintable(extra)) color(i);
            }
            out.push_back({RowKind::ClearExtras});
            break;
        }
        }
        return out;
    }

    inline bool Filterable(const Section& section) {
        return section.kind != SectionKind::Randomize && section.kind != SectionKind::Weight && section.kind != SectionKind::Shape;
    }

    inline bool OverlaySlider(RowKind kind) { return kind >= RowKind::Opacity && kind <= RowKind::Height; }
    inline bool Adjustable(RowKind kind) { return OverlaySlider(kind) || kind == RowKind::Axis || kind == RowKind::Intensity || kind == RowKind::Extra || kind == RowKind::BodySlider || kind == RowKind::Morph; }

    struct ColorEdit {
        int index = -1;           // its CustomColor row's; -1: closed
        std::uint32_t seen = 0;   // the View's colour last frame: one that is neither ours nor old came from elsewhere
        fusionui::core::colorpicker::State picker;
    };

    inline ColorEdit OpenColor(int index, std::uint32_t color) { return {index, color & 0xFFFFFF, fusionui::core::colorpicker::State::Open(color)}; }

    struct Range {
        float low, high;
    };
    inline Range RangeOf(RowKind kind) {
        if (kind == RowKind::MoveX || kind == RowKind::MoveY) return {-1, 1};
        if (kind == RowKind::Width || kind == RowKind::Height) return {0.25F, 3};
        return {0, 1};
    }

    // White until it is tinted.
    inline std::uint32_t OverlayColor(const body::PlacedOverlay& placed) {
        if (placed.tint == std::array<float, 4>{}) return 0xFFFFFF;
        const auto channel = [&](std::size_t i) { return static_cast<std::uint32_t>(std::clamp(placed.tint[i], 0.0F, 1.0F) * 255 + 0.5F); };
        return channel(0) | channel(1) << 8 | channel(2) << 16;
    }

    // The stored values belong to the texture coordinates, so the picture moves and grows the other way.
    inline float OverlayValue(const body::PlacedOverlay& placed, RowKind kind) {
        const auto size = [](float scale) { return 1 / std::max(std::abs(scale), 0.01F); };
        switch (kind) {
        case RowKind::Opacity: return placed.tint == std::array<float, 4>{} ? 1 : placed.tint[3];
        case RowKind::MoveX: return -placed.offset[0];
        case RowKind::MoveY: return placed.offset[1];
        case RowKind::Width: return size(placed.scale[0]);
        case RowKind::Height: return size(placed.scale[1]);
        default: return 0;
        }
    }

    inline constexpr float kMinOpacity = 0.01F;  // clear black would mean no tint

    inline body::PlacedOverlay Colored(body::PlacedOverlay placed, std::uint32_t color) {
        const float opacity = std::max(OverlayValue(placed, RowKind::Opacity), kMinOpacity);
        for (std::size_t i = 0; i < 3; ++i) placed.tint[i] = static_cast<float>(color >> 8 * i & 0xFF) / 255;
        placed.tint[3] = opacity;
        return placed;
    }

    inline body::PlacedOverlay Adjusted(body::PlacedOverlay placed, RowKind kind, float value) {
        const auto range = RangeOf(kind);
        value = std::clamp(value, range.low, range.high);
        switch (kind) {
        case RowKind::Opacity:
            if (placed.tint == std::array<float, 4>{}) placed.tint = {1, 1, 1, 1};
            placed.tint[3] = std::max(value, kMinOpacity);
            break;
        case RowKind::MoveX: placed.offset[0] = -value; break;
        case RowKind::MoveY: placed.offset[1] = value; break;
        case RowKind::Width: placed.scale[0] = std::copysign(1 / value, placed.scale[0]); break;  // a preset may mirror it
        case RowKind::Height: placed.scale[1] = std::copysign(1 / value, placed.scale[1]); break;
        default: break;
        }
        return placed;
    }

    inline void Sync(ColorEdit& edit, std::uint32_t color) {
        color &= 0xFFFFFF;
        if (color != edit.seen && color != edit.picker.Color() && edit.picker.drag == fusionui::core::colorpicker::Drag::None) edit.picker.Set(color);
        edit.seen = color;
    }

    inline int Follow(int first, int cursor, int count, int visible) {
        visible = std::max(1, visible);
        if (cursor >= 0) first = std::clamp(first, cursor - visible + 1, cursor);
        return std::clamp(first, 0, std::max(0, count - visible));
    }

    // The engine's weight triangle (BGSChargenUtils::ConvertWeightToTriangleCoord): equilateral, side 1, x across and y down
    // from the apex (0.5, 0) to the base at kTriangleHeight. Thin is the bottom left, muscular the apex, large the bottom right.
    inline constexpr float kTriangleHeight = 0.8660254F;
    inline constexpr WeightPoint kThinCorner{0.0F, kTriangleHeight}, kMuscularCorner{0.5F, 0.0F}, kLargeCorner{1.0F, kTriangleHeight};
    inline WeightPoint ClampToTriangle(WeightPoint p) {
        p.y = std::clamp(p.y, 0.0F, kTriangleHeight);
        const float half = p.y / kTriangleHeight / 2;
        p.x = std::clamp(p.x, 0.5F - half, 0.5F + half);
        return p;
    }
}
