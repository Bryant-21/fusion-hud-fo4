#pragma once
// LooksMenu's face packs, downloaded content: hair colours with a lookup texture of their own, and makeup.
#include "looks/core/BodyPacks.h"

#include <cstring>
#include <span>

namespace fusionhud::looks::face {
    // Lower case, with backslashes, from below Data\Textures; empty: cannot be used.
    inline std::string TexturePath(std::string_view text) {
        std::string out;
        for (const char c : text) {
            const char lower = c == '/' ? '\\' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (static_cast<unsigned char>(lower) < ' ') return {};
            if (lower != '\\' || (!out.empty() && out.back() != '\\')) out += lower;
        }
        for (const std::string_view root : {"data\\", "textures\\"})
            if (out.starts_with(root)) out.erase(0, root.size());
        return out.size() < 240 && out.ends_with(".dds") && out.find("..") == std::string::npos && out.find(':') == std::string::npos ? out : std::string{};
    }

    inline std::optional<nlohmann::json> Parse(std::string_view text) {
        if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
        if (text.size() > body::kMaxPackBytes) return std::nullopt;
        auto root = nlohmann::json::parse(text, nullptr, false, true);
        return root.is_discarded() ? std::nullopt : std::optional(std::move(root));
    }

    struct HairColor {
        std::uint32_t form{};  // of the pack's plugin
        std::string lut;
        std::array<bool, 2> sexes{};       // [female]
        std::vector<std::string> races;  // editor ids, lower case
    };

    // None: not a pack.
    inline std::optional<std::vector<HairColor>> ParseHairColors(std::string_view text) {
        const auto root = Parse(text);
        if (!root || !root->is_object() || !root->contains("Colors") || !(*root)["Colors"].is_array()) return std::nullopt;
        std::vector<HairColor> out;
        for (const auto& item : (*root)["Colors"]) {
            if (!item.is_object()) continue;
            const auto get = [&](const char* key) { return item.value(key, nlohmann::json{}); };
            HairColor color;
            const auto lut = get("LUT"), gender = get("Gender"), races = get("Races"), forms = get("Form");
            if (lut.is_string()) color.lut = TexturePath(lut.get_ref<const std::string&>());
            if (gender.is_number_integer()) color.sexes = {(gender.get<int>() & 1) != 0, (gender.get<int>() & 2) != 0};
            if (races.is_array())
                for (const auto& race : races)
                    if (race.is_string()) color.races.push_back(body::Lower(race.get_ref<const std::string&>()));
            if (color.lut.empty() || color.races.empty() || color.sexes == decltype(color.sexes){}) continue;
            const auto add = [&](const nlohmann::json& form) {
                if (!form.is_string() || out.size() == body::kMaxPackEntries) return;
                std::string_view hex = form.get_ref<const std::string&>();
                if (hex.starts_with("0x") || hex.starts_with("0X")) hex.remove_prefix(2);
                const auto [end, error] = std::from_chars(hex.data(), hex.data() + hex.size(), color.form, 16);
                if (error == std::errc{} && end == hex.data() + hex.size()) out.push_back(color);
            };
            if (forms.is_array()) std::ranges::for_each(forms, add);
            else add(forms);
        }
        return out;
    }

    enum class TintType { kMask, kPalette, kTextureSet };

    inline constexpr std::array<std::string_view, 24> kSlots{
        "ForeheadMask", "EyesMask", "NoseMask", "EarsMask", "CheeksMask", "MouthMask", "NeckMask", "LipColor", "CheekColor", "Eyeliner", "EyeSocketUpper", "EyeSocketLower",
        "SkinTone", "Paint", "LaughLines", "CheekColorLower", "Nose", "Chin", "Neck", "Forehead", "Dirt", "Scar", "FaceDetail", "Brows"};
    inline constexpr int kSkinToneSlot = 12, kFaceDetailSlot = 22;

    // The game takes an entry for what its slot says, whatever it is.
    inline TintType TypeOf(int slot) { return slot < 7 ? TintType::kMask : slot < 21 ? TintType::kPalette : TintType::kTextureSet; }

    struct TintGroup {
        std::uint32_t id{};
        std::array<bool, 2> sexes{};  // [female]
        std::string name;
    };
    struct TintColor {
        std::uint16_t id{};
        FormRef form;
        float alpha = 0;
        std::uint32_t blend{};
    };
    // What the file leaves out stays as it was on a tint the race has already.
    struct Tint {
        TintType type{};
        std::uint16_t id{};
        std::array<bool, 2> sexes{};
        std::uint32_t group{};  // 0: groupName's
        std::string groupName;  // lower case
        std::optional<std::string> name;
        std::optional<int> slot;
        std::optional<std::int8_t> flags;
        std::optional<std::uint32_t> blend;
        std::optional<float> value;
        std::array<std::optional<std::string>, 3> textures;  // the mask, or diffuse, normal and specular; empty text: cannot be used
        std::vector<TintColor> colors;
    };
    struct RaceTints {
        std::string race;  // editor id, lower case
        std::vector<TintGroup> groups;
        std::vector<Tint> tints;
    };

    namespace detail {
        inline std::optional<std::string> String(const nlohmann::json& from, const char* key) {
            const auto at = from.find(key);
            return at != from.end() && at->is_string() ? std::optional(at->get_ref<const std::string&>().substr(0, body::kMaxPackText)) : std::nullopt;
        }

        // -1: not one.
        inline std::int64_t Integer(const nlohmann::json& from, const char* key) {
            const auto at = from.find(key);
            if (at == from.end()) return 0;
            return at->is_number_integer() ? at->get<std::int64_t>() : -1;
        }

        inline std::optional<float> Fraction(const nlohmann::json& from, const char* key) {
            const auto at = from.find(key);
            return at != from.end() && at->is_number() ? std::optional(std::clamp(at->get<float>(), 0.0F, 1.0F)) : std::nullopt;
        }

        inline std::optional<std::uint32_t> Blend(const nlohmann::json& from) {
            constexpr std::array<std::string_view, 5> kBlends{"Default", "Multiply", "Overlay", "SoftLight", "HardLight"};
            const auto name = String(from, "BlendOp");
            if (!name) return std::nullopt;
            const auto at = std::ranges::find(kBlends, *name);
            return at == kBlends.end() ? 0 : static_cast<std::uint32_t>(at - kBlends.begin());
        }

        inline std::optional<std::string> Texture(const nlohmann::json& from, const char* key) {
            const auto path = String(from, key);
            return path && !path->empty() ? std::optional(TexturePath(*path)) : std::nullopt;
        }

        inline void ReadTint(const nlohmann::json& item, RaceTints& out) {
            const auto gender = Integer(item, "Gender"), id = Integer(item, "Id"), group = Integer(item, "Category");
            const auto type = body::Lower(String(item, "Type").value_or(""));
            if (gender < 0 || gender > 2) return;
            const std::array sexes{gender != 1, gender != 0};
            if (type == "category") {
                if (auto name = String(item, "Name"); name && !name->empty() && id > 0 && id <= 0x7FFFFFFF) out.groups.push_back({static_cast<std::uint32_t>(id), sexes, std::move(*name)});
                return;
            }
            if (id <= 0 || id > 0xFFFF || group < 0 || group > 0x7FFFFFFF) return;
            Tint tint{.id = static_cast<std::uint16_t>(id), .sexes = sexes, .group = static_cast<std::uint32_t>(group)};
            if (type == "mask") tint.type = TintType::kMask;
            else if (type == "palette") tint.type = TintType::kPalette;
            else if (type == "textureset") tint.type = TintType::kTextureSet;
            else return;
            tint.groupName = body::Lower(String(item, "FixedCategory").value_or(""));
            tint.name = String(item, "Name");
            if (const auto slot = String(item, "Slot")) {
                const auto at = std::ranges::find(kSlots, *slot);
                tint.slot = at == kSlots.end() ? kFaceDetailSlot : static_cast<int>(at - kSlots.begin());
            }
            if (const auto flags = item.find("Flags"); flags != item.end() && flags->is_array()) {
                int bits{};
                for (const auto& flag : *flags) bits |= flag == "OnOff" ? 1 : flag == "ChargenDetail" ? 2 : flag == "TakesSkinTone" ? 4 : 0;
                tint.flags = static_cast<std::int8_t>(bits);
            }
            tint.blend = Blend(item);
            tint.value = Fraction(item, "Default");
            if (tint.type == TintType::kTextureSet) tint.textures = {Texture(item, "Diffuse"), Texture(item, "Normal"), Texture(item, "Specular")};
            else tint.textures[0] = Texture(item, "Texture");
            if (const auto colors = item.find("Colors"); colors != item.end() && colors->is_array())
                for (const auto& entry : *colors) {
                    if (!entry.is_object() || tint.colors.size() == body::kMaxPackEntries) continue;
                    const auto color = Integer(entry, "Id");
                    auto form = body::ParseForm(String(entry, "Form").value_or(""));
                    if (color < 0 || color > 0xFFFF || !form || form->plugin.empty()) continue;
                    tint.colors.push_back({static_cast<std::uint16_t>(color), std::move(*form), Fraction(entry, "Alpha").value_or(0.0F), Blend(entry).value_or(0)});
                }
            out.tints.push_back(std::move(tint));
        }
    }

    // categories.json and templates.json. None: not a pack.
    inline std::optional<std::vector<RaceTints>> ParseTints(std::string_view text) {
        const auto root = Parse(text);
        if (!root || !root->is_array()) return std::nullopt;
        std::vector<RaceTints> out;
        std::size_t left = body::kMaxPackEntries;
        for (const auto& block : *root) {
            if (!block.is_object()) continue;
            const auto race = block.find("Race"), entries = block.find("Entries");
            if (race == block.end() || !race->is_string() || entries == block.end() || !entries->is_array()) continue;
            auto& tints = out.emplace_back(RaceTints{.race = body::Lower(race->get_ref<const std::string&>())});
            for (const auto& item : *entries)
                if (item.is_object() && left) --left, detail::ReadTint(item, tints);
        }
        return out;
    }

    // The face is painted from arrays of textures: one that differs from the rest loses the whole face.
    struct TextureShape {
        std::uint32_t width{}, height{}, format{};  // DXGI_FORMAT
        bool operator==(const TextureShape&) const = default;
    };

    inline constexpr std::size_t kDdsBytes = 148;

    // None: not a flat texture of a block-compressed format.
    inline std::optional<TextureShape> ReadDds(std::span<const std::uint8_t> data) {
        const auto at = [&](std::size_t offset) {
            std::uint32_t value{};
            if (offset + 4 <= data.size()) std::memcpy(&value, data.data() + offset, 4);
            return value;
        };
        const auto code = [](const char (&text)[5]) {
            std::uint32_t value;
            std::memcpy(&value, text, 4);
            return value;
        };
        constexpr std::uint32_t kCubeOrVolume = 0x200200, kFourCC = 0x4;
        if (data.size() < 128 || at(0) != code("DDS ") || at(112) & kCubeOrVolume || !(at(80) & kFourCC)) return std::nullopt;
        TextureShape shape{.width = at(16), .height = at(12)};
        const auto format = at(84);
        if (format == code("DXT1")) shape.format = 71;
        else if (format == code("DXT3")) shape.format = 74;
        else if (format == code("DXT5")) shape.format = 77;
        else if (format == code("ATI1") || format == code("BC4U")) shape.format = 80;
        else if (format == code("ATI2") || format == code("BC5U")) shape.format = 83;
        else if (format == code("DX10") && data.size() >= kDdsBytes && !(at(136) & 4) && at(140) == 1) shape.format = at(128);
        else return std::nullopt;
        return shape;
    }
}
