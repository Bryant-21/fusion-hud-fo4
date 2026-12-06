#pragma once
#include "looks/core/Looks.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>
#include <vector>

namespace fusionhud::looks::layout {
    inline constexpr Tab kAllTabs[]{Tab::Presets, Tab::Face, Tab::Hair, Tab::Body, Tab::Extras};

    // The barber edits hair only; chargen, the mirror and the surgeon edit everything.
    inline std::vector<Tab> TabsFor(EditMode mode) {
        if (mode == EditMode::Haircut) return {Tab::Hair};
        return {std::begin(kAllTabs), std::end(kAllTabs)};
    }

    inline Tab ShownTab(EditMode mode, Tab tab) {
        const auto tabs = TabsFor(mode);
        return std::ranges::find(tabs, tab) != tabs.end() ? tab : tabs.front();
    }

    inline Tab CycleTab(EditMode mode, Tab tab, int step) {
        const auto tabs = TabsFor(mode);
        const auto at = std::ranges::find(tabs, ShownTab(mode, tab)) - tabs.begin();
        const auto count = static_cast<std::ptrdiff_t>(tabs.size());
        return tabs[static_cast<std::size_t>(((at + step) % count + count) % count)];
    }

    enum class SectionKind { CharacterPresets, SavedPresets, Randomize, Feature, Region, Weight, Extras };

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
        default: return nullptr;
        }
    }

    inline std::vector<Section> Sections(const View& view, Tab tab) {
        std::vector<Section> out;
        const auto feature = [&](Feature f, std::string_view key, std::string_view english) {
            if (!FeatureChoices(view, f)->entries.empty()) out.push_back({.kind = SectionKind::Feature, .feature = f, .key = key, .english = english});
        };
        switch (tab) {
        case Tab::Presets:
            if (!view.characterPresets.empty())
                out.push_back({.kind = SectionKind::CharacterPresets, .key = "$FusionHUD_LooksCharacters", .english = "Characters"});
            out.push_back({.kind = SectionKind::SavedPresets, .key = "$FusionHUD_LooksSaved", .english = "Saved looks"});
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
        case Tab::Body: out.push_back({.kind = SectionKind::Weight, .key = "$FusionHUD_LooksWeight", .english = "Weight"}); break;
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
        Part,             // a Randomize part toggle; index is the part bit's position
        RandomizeGo,
        RandomizeWild,
        ClearExtras,
    };

    struct Row {
        RowKind kind;
        int index = 0;
    };

    inline constexpr int kPartCount = 11;

    inline std::vector<Row> Rows(const View& view, const Section& section, std::string_view filter) {
        std::vector<Row> out;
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
                if (Matches(view.savedPresets[static_cast<std::size_t>(i)], filter)) out.push_back({RowKind::Saved, i});
            break;
        case SectionKind::Randomize:
            for (int i = 0; i < kPartCount; ++i) out.push_back({RowKind::Part, i});
            out.push_back({RowKind::RandomizeGo});
            out.push_back({RowKind::RandomizeWild});
            break;
        case SectionKind::Feature: entries(FeatureChoices(view, section.feature)->entries); break;
        case SectionKind::Region:
            // Only the selected region's data is in the View: the section waits for SelectRegion to land.
            if (const auto* region = FindRegion(view, section.region); region && view.selectedRegion == section.region) {
                for (int i = 0; i < static_cast<int>(region->axes.size()); ++i) out.push_back({RowKind::Axis, i});
                if (region->presetsSupportIntensity && region->presetIndex >= 0) out.push_back({RowKind::Intensity});
                entries(view.regionPresets.entries);
            }
            break;
        case SectionKind::Weight: break;
        case SectionKind::Extras: {
            const auto& group = view.extras[static_cast<std::size_t>(section.group)].entries;
            for (int i = 0; i < static_cast<int>(group.size()); ++i)
                if (Matches(group[static_cast<std::size_t>(i)].name, filter)) out.push_back({RowKind::Extra, i});
            out.push_back({RowKind::ClearExtras});
            break;
        }
        }
        return out;
    }

    inline bool Filterable(const Section& section) {
        return section.kind != SectionKind::Randomize && section.kind != SectionKind::Weight;
    }

    inline bool Adjustable(RowKind kind) { return kind == RowKind::Axis || kind == RowKind::Intensity || kind == RowKind::Extra; }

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
