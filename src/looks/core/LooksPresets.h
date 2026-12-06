#pragma once
// Appearance presets: one TOML file per preset under Data/F4SE/Plugins/FusionHUD/LooksPresets/<name>.toml.
#include "looks/core/Looks.h"
#include "fusionframework/Config.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace RE {
    class IMenu;
    class TESNPC;
}

namespace fusionhud::looks::presets {
    inline constexpr std::string_view kFolder = "Data/F4SE/Plugins/FusionHUD/LooksPresets";
    inline constexpr int kVersion = 1;

    // Parse is a trust boundary: files are hand-edited and shared, so every count and value is bounded.
    inline constexpr std::size_t kMaxTextBytes = 1 << 20;
    inline constexpr std::size_t kMaxHeadParts = 16, kMaxMorphs = 4096, kMaxRegions = 256, kMaxTints = 1024;
    inline constexpr float kMaxMorphMagnitude = 4.0F, kMaxTransformMagnitude = 1000.0F, kMaxBodyMorphMagnitude = 2.0F;

    namespace detail {
        using fusionframework::config::Document;

        inline const char* const kBodyKeys[5] = {"Head", "UpperTorso", "Arms", "LowerTorso", "Legs"};
        inline const char* const kWeightKeys[3] = {"Thin", "Muscular", "Fat"};
        inline const char* const kRegionKeys[9] = {"PosX", "PosY", "PosZ", "RotX", "RotY", "RotZ", "ScaleX", "ScaleY", "ScaleZ"};

        inline std::string Path(std::string_view table, std::uint64_t id) { return std::string(table) + "." + std::to_string(id); }

        inline void SetRef(Document& doc, const std::string& table, const FormRef& ref) {
            if (ref.empty()) return;
            if (!ref.plugin.empty()) {
                doc.Set(table, "Plugin", ref.plugin);
                doc.Set(table, "Id", static_cast<std::int64_t>(ref.id));
            }
            doc.Set(table, "Index", ref.index);
        }

        inline bool ValidPluginName(const std::string& name) {
            return !name.empty() && name.size() <= 260 &&
                   std::ranges::none_of(name, [](unsigned char c) { return c < 0x20 || c == '/' || c == '\\' || c == ':'; });
        }

        // An absent table is an empty ref; a present one must name a plugin and id, or an index.
        inline bool GetRef(const Document& doc, const std::string& table, FormRef& out) {
            out = {};
            if (!doc.Table(table)) return true;
            const auto plugin = doc.TryGetString(table, "Plugin");
            const auto id = doc.TryGetInt(table, "Id");
            const auto index = doc.TryGetInt(table, "Index").value_or(-1);
            if (index < -1 || index > 0xFFFF) return false;
            if (plugin) {
                if (!ValidPluginName(*plugin) || !id || *id < 0 || *id > 0xFFFFFF) return false;
                out.plugin = *plugin;
                out.id = static_cast<std::uint32_t>(*id);
            }
            out.index = static_cast<int>(index);
            return !out.empty();
        }

        inline std::optional<std::uint32_t> ParseKey(const std::string& key) {
            std::uint32_t value = 0;
            const auto [end, error] = std::from_chars(key.data(), key.data() + key.size(), value);
            if (error != std::errc{} || end != key.data() + key.size()) return std::nullopt;
            return value;
        }

        inline std::optional<float> Bounded(const Document& doc, const std::string& table, std::string_view key, float limit) {
            const auto value = doc.TryGetFloat(table, key);
            if (!value || !std::isfinite(*value) || std::abs(*value) > limit) return std::nullopt;
            return static_cast<float>(*value);
        }

        inline std::vector<std::string> Keys(const Document& doc, std::string_view table) {
            std::vector<std::string> keys;
            if (const auto* node = doc.Table(table))
                for (const auto& entry : node->as_table()) keys.push_back(entry.first);
            return keys;
        }
    }

    inline std::string Serialize(const Preset& preset) {
        using namespace detail;
        Document doc;
        doc.Set("", "Version", kVersion);
        doc.Set("", "Female", preset.female);
        SetRef(doc, "Race", preset.race);
        SetRef(doc, "HairColor", preset.hairColor);
        SetRef(doc, "Complexion", preset.complexion);
        for (const auto& part : preset.headParts) SetRef(doc, Path("HeadParts", static_cast<std::uint32_t>(part.type)), part.form);
        for (const auto& morph : preset.morphs) doc.Set("Morphs", std::to_string(morph.key), morph.value);
        for (const auto& region : preset.regions) {
            const auto table = Path("Regions", region.region);
            const float values[9] = {region.position[0], region.position[1], region.position[2], region.rotation[0], region.rotation[1],
                                     region.rotation[2], region.scale[0],    region.scale[1],    region.scale[2]};
            for (int i = 0; i < 9; ++i) doc.Set(table, kRegionKeys[i], values[i]);
        }
        for (int i = 0; i < 5; ++i) doc.Set("Body", kBodyKeys[i], preset.bodyMorphs[i]);
        for (int i = 0; i < 3; ++i) doc.Set("Weight", kWeightKeys[i], preset.weight[i]);
        for (const auto& tint : preset.tints) {
            const auto table = Path("Tints", tint.id);
            doc.Set(table, "Value", tint.value);
            doc.Set(table, "Color", static_cast<std::int64_t>(tint.color));
            doc.Set(table, "Swatch", tint.swatch);
        }
        return doc.Serialize();
    }

    inline std::optional<Preset> Parse(std::string_view text) {
        using namespace detail;
        if (text.size() > kMaxTextBytes) return std::nullopt;
        std::string error;
        const auto doc = Document::TryParse(text, &error, "looks preset");
        if (!error.empty() || doc.GetInt("", "Version", 0) != kVersion) return std::nullopt;

        Preset preset;
        const auto female = doc.TryGetBool("", "Female");
        if (!female) return std::nullopt;
        preset.female = *female;
        if (!GetRef(doc, "Race", preset.race) || preset.race.empty()) return std::nullopt;
        if (!GetRef(doc, "HairColor", preset.hairColor) || !GetRef(doc, "Complexion", preset.complexion)) return std::nullopt;

        const auto parts = Keys(doc, "HeadParts");
        if (parts.size() > kMaxHeadParts) return std::nullopt;
        for (const auto& key : parts) {
            const auto type = ParseKey(key);
            if (!type || *type > 9) return std::nullopt;
            Preset::HeadPartRef part{static_cast<int>(*type), {}};
            if (!GetRef(doc, Path("HeadParts", *type), part.form)) return std::nullopt;
            preset.headParts.push_back(part);
        }

        const auto morphs = Keys(doc, "Morphs");
        if (morphs.size() > kMaxMorphs) return std::nullopt;
        for (const auto& key : morphs) {
            const auto id = ParseKey(key);
            const auto value = Bounded(doc, "Morphs", key, kMaxMorphMagnitude);
            if (!id || !value) return std::nullopt;
            preset.morphs.push_back({*id, *value});
        }

        const auto regions = Keys(doc, "Regions");
        if (regions.size() > kMaxRegions) return std::nullopt;
        for (const auto& key : regions) {
            const auto id = ParseKey(key);
            if (!id) return std::nullopt;
            const auto table = Path("Regions", *id);
            Preset::RegionTransform region;
            region.region = *id;
            float values[9];
            for (int i = 0; i < 9; ++i) {
                const auto value = Bounded(doc, table, kRegionKeys[i], kMaxTransformMagnitude);
                if (!value) return std::nullopt;
                values[i] = *value;
            }
            region.position = {values[0], values[1], values[2]};
            region.rotation = {values[3], values[4], values[5]};
            region.scale = {values[6], values[7], values[8]};
            preset.regions.push_back(region);
        }

        if (doc.Table("Body"))
            for (int i = 0; i < 5; ++i) {
                const auto value = Bounded(doc, "Body", kBodyKeys[i], kMaxBodyMorphMagnitude);
                if (!value) return std::nullopt;
                preset.bodyMorphs[i] = *value;
            }
        if (doc.Table("Weight")) {
            float sum = 0.0F;
            for (int i = 0; i < 3; ++i) {
                const auto value = Bounded(doc, "Weight", kWeightKeys[i], 1.0F);
                if (!value || *value < 0.0F) return std::nullopt;
                preset.weight[i] = *value;
                sum += *value;
            }
            if (sum > 1.001F) return std::nullopt;
        }

        const auto tints = Keys(doc, "Tints");
        if (tints.size() > kMaxTints) return std::nullopt;
        for (const auto& key : tints) {
            const auto id = ParseKey(key);
            if (!id || *id > 0xFFFF) return std::nullopt;
            const auto table = Path("Tints", *id);
            const auto value = doc.TryGetInt(table, "Value");
            const auto color = doc.TryGetInt(table, "Color");
            const auto swatch = doc.TryGetInt(table, "Swatch");
            if (!value || *value < 0 || *value > 100 || !color || *color < 0 || *color > 0xFFFFFFFFLL || !swatch || *swatch < -1 || *swatch > 0xFFFF)
                return std::nullopt;
            preset.tints.push_back({*id, static_cast<int>(*value), static_cast<std::uint32_t>(*color), static_cast<int>(*swatch)});
        }
        return preset;
    }

    // A file stem for `name`: path separators and anything else outside letters, digits, space and "_-.()" become '_';
    // nullopt when nothing usable is left (empty, only dots, a Windows device name, over 64 characters).
    inline std::optional<std::string> SanitizeName(std::string_view name) {
        std::string clean;
        for (const unsigned char c : name) clean += (std::isalnum(c) && c < 0x80) || c == ' ' || c == '_' || c == '-' || c == '.' || c == '(' || c == ')' ? static_cast<char>(c) : '_';
        const auto first = clean.find_first_not_of(" .");
        if (first == std::string::npos || clean.size() > 64) return std::nullopt;
        clean = clean.substr(first, clean.find_last_not_of(" .") - first + 1);
        std::string stem = clean.substr(0, clean.find('.'));
        std::ranges::transform(stem, stem.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        stem.erase(stem.find_last_not_of(' ') + 1);
        for (const std::string_view reserved : {"CON", "PRN", "AUX", "NUL"})
            if (stem == reserved) return std::nullopt;
        if (stem.size() == 4 && (stem.starts_with("COM") || stem.starts_with("LPT")) && stem[3] >= '0' && stem[3] <= '9') return std::nullopt;
        return clean;
    }

    // Main thread. The face of `npc` (pChargenUtils[cur]->targetNPC).
    Preset Capture(const RE::TESNPC& npc);
    // Main thread, while menuObj.loading is false: writes `preset` onto the edited NPC of the open LooksMenu and has the
    // engine regenerate the face. Refuses (false) a preset whose race or sex differs from the edited actor's: switching
    // sex is the page's ChangeSex action followed by this call.
    bool Apply(RE::IMenu& looksMenu, const Preset& preset);
    // Preset names (file stems) in kFolder, sorted.
    std::vector<std::string> List();
    bool Save(std::string_view name, const Preset& preset);
    bool Delete(std::string_view name);
    std::optional<Preset> Load(std::string_view name);
}
