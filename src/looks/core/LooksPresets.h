#pragma once
// Appearance presets: one JSON file per preset. Read only: the LooksMenu mod's JSON presets, and the TOML of looks saved by
// older versions.
#include "looks/core/BodyRecords.h"
#include "fusionframework/Config.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <format>
#include <map>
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
    inline constexpr std::string_view kLooksMenuFolder = "Data/F4SE/Plugins/F4EE/Presets";
    inline constexpr int kVersion = 1;

    // The parsers are a trust boundary: files are hand-edited and shared, so every count and value is bounded.
    inline constexpr std::size_t kMaxTextBytes = 1 << 20;
    inline constexpr std::size_t kMaxHeadParts = 16, kMaxMorphs = 4096, kMaxRegions = 256, kMaxTints = 1024, kMaxKeys = 64, kMaxId = 512;
    inline constexpr float kMaxMorphMagnitude = 4.0F, kMaxTransformMagnitude = 1000.0F, kMaxIntensity = 10.0F, kMaxBodyMorphMagnitude = 2.0F, kMaxMorphValue = 100.0F;
    inline constexpr const char* kFormat = "FusionHUD look";  // the "Format" key: LooksMenu's files have none

    namespace detail {
        using fusionframework::config::Document;

        // By BGSHeadPart::HeadPartType.
        inline const char* const kSlotKeys[10] = {"Misc", "Face", "Eyes", "Hair", "FacialHair", "Scar", "Eyebrows", "Meatcaps", "Teeth", "HeadRear"};
        inline const char* const kBodyKeys[5] = {"Head", "UpperTorso", "Arms", "LowerTorso", "Legs"};
        inline const char* const kShapeKeys[looks::body::kShapes] = {"Breasts", "Waist", "Belly", "Hips", "Butt", "Thighs", "Calves", "UpperArms", "Forearms", "Neck"};
        inline const char* const kWeightKeys[3] = {"Thin", "Muscular", "Fat"};
        inline const char* const kRegionKeys[9] = {"PosX", "PosY", "PosZ", "RotX", "RotY", "RotZ", "ScaleX", "ScaleY", "ScaleZ"};

        inline std::string Path(std::string_view table, std::uint64_t id) { return std::string(table) + "." + std::to_string(id); }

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

        // A file may nest as deep as its size allows, and copying or dumping a Json recurses: values are only looked at or moved.
        using Json = nlohmann::json;

        struct Refused {};  // thrown inside Parse only
        inline void Require(bool ok) {
            if (!ok) throw Refused{};
        }

        // Null when absent.
        inline const Json& Field(const Json& from, const char* key) {
            static const Json none;
            const auto at = from.find(key);
            return at == from.end() ? none : *at;
        }

        inline const Json& Section(const Json& from, const char* key, Json::value_t type, std::size_t most) {
            const auto& section = Field(from, key);
            Require(section.is_null() || (section.type() == type && section.size() <= most));
            return section;
        }
        inline const Json& Object(const Json& from, const char* key, std::size_t most) { return Section(from, key, Json::value_t::object, most); }
        inline const Json& Array(const Json& from, const char* key, std::size_t most) { return Section(from, key, Json::value_t::array, most); }

        inline float Number(const Json& value, float low, float high) {
            Require(value.is_number());
            const auto number = value.get<double>();
            Require(std::isfinite(number));
            return static_cast<float>(std::clamp<double>(number, low, high));
        }

        inline std::int64_t Whole(const Json& value, std::int64_t low, std::int64_t high) {
            Require(value.is_number());
            const auto number = value.get<double>();
            Require(number >= static_cast<double>(low) && number <= static_cast<double>(high) && number == std::trunc(number));
            return static_cast<std::int64_t>(number);
        }

        inline std::string Text(const Json& value) {
            Require(value.is_string() && value.get_ref<const std::string&>().size() <= kMaxId);
            return value.get<std::string>();
        }

        inline std::uint32_t HexId(const std::string& key, std::uint32_t most = 0xFFFFFFFF) {
            std::uint32_t id = 0;
            const auto [end, error] = std::from_chars(key.data(), key.data() + key.size(), id, 16);
            Require(error == std::errc{} && end == key.data() + key.size() && id <= most);
            return id;
        }

        template <std::size_t N>
        std::array<float, N> Numbers(const Json& list, float low, float high) {
            std::array<float, N> out{};
            Require(list.is_null() || (list.is_array() && list.size() <= N));
            for (std::size_t i = 0; i < list.size(); ++i) out[i] = Number(list[i], low, high);
            return out;
        }

        template <std::size_t N>
        std::array<float, N> Named(const Json& object, const char* const (&keys)[N], float low, float high) {
            std::array<float, N> out{};
            for (std::size_t i = 0; i < N; ++i)
                if (const auto& value = Field(object, keys[i]); !value.is_null()) out[i] = Number(value, low, high);
            return out;
        }

        inline std::optional<FormRef> FormIn(const std::string& text) {
            auto ref = looks::body::ParseForm(text);
            return ref && ValidPluginName(ref->plugin) ? ref : std::nullopt;
        }

        inline FormRef ReadRef(const Json& value) {
            FormRef ref;
            if (value.is_null()) return ref;
            Require(value.is_object());
            if (const auto& form = Field(value, "Form"); !form.is_null()) {
                const auto named = FormIn(Text(form));
                Require(named.has_value());
                ref = *named;
            }
            if (const auto& index = Field(value, "Index"); !index.is_null()) ref.index = static_cast<int>(Whole(index, 0, 0xFFFF));
            Require(!ref.empty());
            return ref;
        }

        inline std::vector<Preset::Morph> ReadMorphs(const Json& section) {
            std::vector<Preset::Morph> out;
            for (const auto& [key, value] : section.items()) out.push_back({HexId(key), Number(value, -kMaxMorphMagnitude, kMaxMorphMagnitude)});
            return out;
        }

        inline std::optional<std::map<std::string, float>> ReadBodyMorphs(const Json& root) {
            const auto at = root.find("BodyMorphs");
            if (at == root.end() || !(at->is_object() || at->is_null())) return std::nullopt;
            Require(at->size() <= kMaxMorphs);
            std::map<std::string, float> out;
            for (const auto& [name, value] : at->items())
                if (value.is_number()) out[name] = Number(value, -kMaxMorphValue, kMaxMorphValue);
            return out;
        }

        // The tolerance keeps the game's own weights, rounded, as they are.
        inline std::array<float, 3> FitWeight(std::array<float, 3> weight) {
            if (const auto sum = weight[0] + weight[1] + weight[2]; sum > 1.001F)
                for (auto& value : weight) value /= sum;
            return weight;
        }

        inline Preset ParseOurs(const Json& root) {
            Preset preset;
            const auto sex = Text(Field(root, "Sex"));
            Require(sex == "Male" || sex == "Female");
            preset.female = sex == "Female";
            preset.race = ReadRef(Field(root, "Race"));
            preset.hairColor = ReadRef(Field(root, "HairColor"));
            preset.complexion = ReadRef(Field(root, "Complexion"));
            const auto& parts = Object(root, "HeadParts", kMaxHeadParts);
            for (int type = 0; type < static_cast<int>(std::size(kSlotKeys)); ++type)
                if (const auto ref = ReadRef(Field(parts, kSlotKeys[type])); !ref.empty()) preset.headParts.push_back({type, ref});

            preset.morphs = ReadMorphs(Object(root, "Morphs", kMaxMorphs));
            for (const auto& [key, value] : Object(root, "Regions", kMaxRegions).items()) {
                Require(value.is_object());
                const auto numbers = [&object = value](const char* name) { return Numbers<3>(Field(object, name), -kMaxTransformMagnitude, kMaxTransformMagnitude); };
                preset.regions.push_back({HexId(key), numbers("Position"), numbers("Rotation"), numbers("Scale")});
            }
            preset.bodyMorphs = Named(Object(root, "Body", kMaxKeys), kBodyKeys, -kMaxBodyMorphMagnitude, kMaxBodyMorphMagnitude);
            preset.weight = FitWeight(Named(Object(root, "Weight", kMaxKeys), kWeightKeys, 0, 1));
            for (const auto& [key, value] : Object(root, "Tints", kMaxTints).items()) {
                Require(value.is_object());
                Preset::Tint tint{.id = HexId(key, 0xFFFF)};
                if (const auto& strength = Field(value, "Value"); !strength.is_null()) tint.value = static_cast<int>(std::lround(Number(strength, 0, 100)));
                if (const auto& color = Field(value, "Color"); !color.is_null()) tint.color = static_cast<std::uint32_t>(Whole(color, 0, 0xFFFFFFFF));
                if (const auto& swatch = Field(value, "Swatch"); !swatch.is_null()) tint.swatch = static_cast<int>(Whole(swatch, -1, 0xFFFF));
                preset.tints.push_back(tint);
            }

            if (const auto& skin = Field(root, "Skin"); !skin.is_null()) preset.skin = Text(skin);
            if (const auto& origin = Field(root, "Origin"); !origin.is_null()) preset.origin = Text(origin);
            if (const auto& shape = Object(root, "Shape", kMaxKeys); !shape.is_null()) preset.shape = Named(shape, kShapeKeys, -1, 1);
            preset.morphValues = ReadBodyMorphs(root);
            if (const auto& overlays = Field(root, "Overlays"); overlays.is_array()) preset.overlays = looks::body::DecodeOverlays(overlays);
            return preset;
        }

        inline std::vector<looks::body::PlacedOverlay> TakeLooksMenuOverlays(Json& root) {
            auto list = Json::array();
            if (const auto at = root.find("Overlays"); at != root.end() && at->is_array())
                for (auto& item : *at) {
                    if (!item.is_object()) continue;
                    auto entry = Json::object();
                    entry["id"] = std::move(item["template"]);
                    entry["priority"] = std::move(item["priority"]);
                    entry["tint"] = std::move(item["tint"]);
                    entry["offset"] = std::move(item["offsetUV"]);
                    entry["scale"] = std::move(item["scaleUV"]);
                    list.push_back(std::move(entry));
                }
            auto overlays = looks::body::DecodeOverlays(list);
            for (auto& overlay : overlays)
                if (overlay.scale == std::array{0.0F, 0.0F} || overlay.scale == overlay.offset) overlay.scale = {1, 1};
            return overlays;
        }

        inline Preset ParseLooksMenu(Json& root) {
            Preset preset;
            preset.female = Whole(Field(root, "Gender"), 0, 1) == 1;
            for (const auto& value : Array(root, "HeadParts", kMaxHeadParts))
                if (const auto form = FormIn(Text(value))) preset.headParts.push_back({-1, *form});
            if (const auto& color = Field(root, "HairColor"); !color.is_null()) preset.hairColor = FormIn(Text(color)).value_or(FormRef{});
            const auto& skin = Field(root, "Skin");
            preset.skin = skin.is_null() ? std::string{} : Text(skin);

            const auto& morphs = Object(root, "Morphs", kMaxKeys);
            const auto& values = Array(morphs, "Values", kMaxTextBytes);
            for (std::size_t i = 0; i < std::min(values.size(), preset.bodyMorphs.size()); ++i)
                preset.bodyMorphs[i] = Number(values[i], -kMaxBodyMorphMagnitude, kMaxBodyMorphMagnitude);
            preset.morphs = ReadMorphs(Object(morphs, "Presets", kMaxMorphs));
            for (const auto& [key, value] : Object(morphs, "Regions", kMaxRegions).items()) {
                const auto v = Numbers<9>(value, -kMaxTransformMagnitude, kMaxTransformMagnitude);
                preset.regions.push_back({HexId(key), {v[0], v[1], v[2]}, {v[3], v[4], v[5]}, {v[6], v[7], v[8]}});
            }
            const auto& intensity = Field(morphs, "Intensity");
            preset.intensity = intensity.is_null() ? 1.0F : Number(intensity, 0, kMaxIntensity);

            preset.weight = FitWeight(Numbers<3>(Field(root, "Weight"), 0, 1));
            for (const auto& [key, value] : Object(root, "Tints", kMaxTints).items()) {
                Require(value.is_object());
                Preset::Tint tint{.id = HexId(key, 0xFFFF)};
                if (const auto& percent = Field(value, "Percent"); !percent.is_null()) tint.value = static_cast<int>(std::lround(Number(percent, 0, 100)));
                if (const auto& color = Field(value, "Color"); !color.is_null()) {
                    constexpr std::int64_t kLow = -0x80000000LL, kHigh = 0xFFFFFFFFLL;
                    tint.color = static_cast<std::uint32_t>(Whole(color, kLow, kHigh));
                    if (const auto& swatch = Field(value, "ColorID"); !swatch.is_null()) tint.swatch = static_cast<std::uint16_t>(Whole(swatch, kLow, kHigh));
                }
                preset.tints.push_back(tint);
            }

            // An empty set leaves the body alone; only null clears it.
            preset.morphValues = ReadBodyMorphs(root);
            if (preset.morphValues && preset.morphValues->empty() && !Field(root, "BodyMorphs").is_null()) preset.morphValues.reset();
            preset.overlays = TakeLooksMenuOverlays(root);
            return preset;
        }

        inline Json WriteRef(const FormRef& ref) {
            auto out = Json::object();
            if (!ref.plugin.empty()) out["Form"] = looks::body::FormText(ref);
            if (ref.index >= 0) out["Index"] = ref.index;
            return out;
        }

        template <std::size_t N>
        Json WriteNamed(const std::array<float, N>& values, const char* const (&keys)[N]) {
            auto out = Json::object();
            for (std::size_t i = 0; i < N; ++i) out[keys[i]] = values[i];
            return out;
        }
    }

    inline std::string Serialize(const Preset& preset) {
        using namespace detail;
        Json root{{"Format", kFormat}, {"Sex", preset.female ? "Female" : "Male"}};
        if (!preset.race.empty()) root["Race"] = WriteRef(preset.race);
        for (const auto& part : preset.headParts)
            if (part.type >= 0 && part.type < static_cast<int>(std::size(kSlotKeys)) && !part.form.empty()) root["HeadParts"][kSlotKeys[part.type]] = WriteRef(part.form);
        if (!preset.hairColor.empty()) root["HairColor"] = WriteRef(preset.hairColor);
        if (!preset.complexion.empty()) root["Complexion"] = WriteRef(preset.complexion);
        for (const auto& morph : preset.morphs) root["Morphs"][std::format("{:X}", morph.key)] = morph.value;
        for (const auto& region : preset.regions)
            root["Regions"][std::format("{:X}", region.region)] = {{"Position", region.position}, {"Rotation", region.rotation}, {"Scale", region.scale}};
        root["Body"] = WriteNamed(preset.bodyMorphs, kBodyKeys);
        root["Weight"] = WriteNamed(preset.weight, kWeightKeys);
        for (const auto& tint : preset.tints) root["Tints"][std::format("{:X}", tint.id)] = {{"Value", tint.value}, {"Color", tint.color}, {"Swatch", tint.swatch}};
        if (preset.skin) root["Skin"] = *preset.skin;
        if (preset.origin) root["Origin"] = *preset.origin;
        if (preset.shape) root["Shape"] = WriteNamed(*preset.shape, kShapeKeys);
        if (preset.morphValues) root["BodyMorphs"] = *preset.morphValues;
        if (preset.overlays) root["Overlays"] = looks::body::EncodeOverlays(*preset.overlays);
        return root.dump(2, ' ', false, Json::error_handler_t::replace);
    }

    inline std::optional<Preset> Parse(std::string_view text) {
        using namespace detail;
        if (text.size() > kMaxTextBytes) return std::nullopt;
        auto root = Json::parse(text, nullptr, false);
        if (!root.is_object()) return std::nullopt;
        try {
            const auto& format = Field(root, "Format");
            return format.is_string() && format.get_ref<const std::string&>() == kFormat ? ParseOurs(root) : ParseLooksMenu(root);
        } catch (const Refused&) {
            return std::nullopt;
        }
    }

    inline std::optional<Preset> ParseToml(std::string_view text) {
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

    // A file stem for UTF-8 `name`: path separators and any other ASCII outside letters, digits, space and "_-.()" become
    // '_', and other characters stay, so names in other scripts keep apart; nullopt when nothing usable is left (empty,
    // only dots, a Windows device name, over 64 characters).
    inline std::optional<std::string> SanitizeName(std::string_view name) {
        std::string clean;
        for (const unsigned char c : name)
            clean += c >= 0x80 || std::isalnum(c) || c == ' ' || c == '_' || c == '-' || c == '.' || c == '(' || c == ')' ? static_cast<char>(c) : '_';
        const auto first = clean.find_first_not_of(" .");
        if (first == std::string::npos || std::ranges::count_if(clean, [](unsigned char c) { return (c & 0xC0) != 0x80; }) > 64) return std::nullopt;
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
    bool Fits(const RE::TESNPC& npc, const Preset& preset);
    // Main thread, while menuObj.loading is false: writes `preset` onto the edited NPC of the open LooksMenu and has the
    // engine regenerate the face. The skin and the body sliders are the caller's. Refuses (false) a preset that does not
    // fit: switching sex is the page's ChangeSex action followed by this call. Without `face`, the sculpt and tints stay.
    bool Apply(RE::IMenu& looksMenu, const Preset& preset, bool face = true);
    std::vector<SavedPreset> List(std::string_view folder);
    // Replaces a TOML look of that name.
    bool Save(std::string_view name, const Preset& preset);
    // Only in kFolder.
    bool Delete(const SavedPreset& saved);
    std::optional<Preset> Load(const SavedPreset& saved);
}
