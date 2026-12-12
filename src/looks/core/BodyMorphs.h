#pragma once
// BodySlide body morphs: its .tri files and slider definitions, both downloaded content, and the values characters have.
#include "looks/core/BodyPacks.h"
#include "looks/core/MeshMorph.h"

#include <map>
#include <memory>
#include <string>

namespace fusionhud::looks::body {
    inline constexpr std::size_t kMaxTriBytes = 64 << 20, kMaxMorphName = 255, kMaxMorphsEach = 2048;
    inline constexpr std::size_t kMaxMorphRecordBytes = 64 << 20;
    inline constexpr float kMaxMorphValue = 100.0F, kMaxOffset = 500.0F;

    struct NoCase {
        using is_transparent = void;
        bool operator()(std::string_view a, std::string_view b) const {
            const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; };
            return std::ranges::lexicographical_compare(a, b, {}, lower, lower);
        }
    };
    template <class T>
    using ByName = std::map<std::string, T, NoCase>;

    // Lower case under Data\Meshes; empty: no morph file.
    inline std::string TriPath(std::string_view text) {
        if (text.size() > 512) return {};
        auto path = Lower(text);
        std::ranges::replace(path, '/', '\\');
        if (path.starts_with("data\\")) path.erase(0, 5);
        if (path.starts_with("meshes\\")) path.erase(0, 7);
        return path.ends_with(".tri") && path[0] != '\\' && path.find(':') == std::string::npos && path.find("..") == std::string::npos ? path : std::string{};
    }

    class TriFile {
    public:
        struct Morph {
            float multiplier = 0;
            std::size_t first = 0, count = 0;  // the bytes of the first offset
        };
        struct Shape {
            ByName<Morph> morphs;
            std::size_t vertices = 0;  // the fewest a mesh it fits can have
        };

        // None: not a morph file, or one cut short.
        static std::shared_ptr<const TriFile> Parse(std::vector<std::byte> bytes) {
            auto file = std::make_shared<TriFile>();
            file->bytes_ = std::move(bytes);
            return file->Read() ? file : nullptr;
        }

        const Shape* Find(std::string_view name) const {
            const auto at = shapes_.find(name);
            return at == shapes_.end() ? nullptr : &at->second;
        }

        // Nothing: no value moves this shape, or it was made for a mesh of more vertices.
        std::vector<Vec3> Offsets(const Shape& shape, const ByName<float>& values, std::size_t vertices) const {
            std::vector<Vec3> out;
            if (shape.vertices > vertices) return out;
            for (const auto& [name, value] : values) {
                const auto at = shape.morphs.find(name);
                if (at == shape.morphs.end() || value == 0 || !at->second.count) continue;
                out.resize(vertices);
                const float scale = value * at->second.multiplier;
                for (std::size_t i = 0; i < at->second.count; ++i) {
                    const auto* offset = bytes_.data() + at->second.first + i * 8;
                    const auto axis = [&](std::size_t n) { return static_cast<float>(detail::Get<std::int16_t>(offset + 2 + n * 2)) * scale; };
                    auto& sum = out[detail::Get<std::uint16_t>(offset)];
                    sum = sum + Vec3{axis(0), axis(1), axis(2)};
                }
            }
            for (auto& offset : out)
                for (auto* axis : {&offset.x, &offset.y, &offset.z}) *axis = std::isfinite(*axis) ? std::clamp(*axis, -kMaxOffset, kMaxOffset) : 0.0F;
            return out;
        }

        std::size_t size() const { return bytes_.size(); }

    private:
        bool Read() {
            std::size_t at = 0;
            const auto has = [&](std::size_t count) { return bytes_.size() - at >= count; };
            const auto number = [&](auto& out) {
                if (!has(sizeof(out))) return false;
                out = detail::Get<std::remove_reference_t<decltype(out)>>(bytes_.data() + at);
                at += sizeof(out);
                return true;
            };
            const auto name = [&](std::string& out) {
                std::uint8_t length{};
                if (!number(length) || !has(length)) return false;
                out.assign(reinterpret_cast<const char*>(bytes_.data() + at), length);
                at += length;
                return true;
            };
            std::array<char, 4> magic{};
            std::uint16_t shapes{};
            if (!number(magic) || magic != std::array{'P', 'I', 'R', 'T'} || !number(shapes)) return false;
            for (; shapes; --shapes) {
                std::string text;
                std::uint16_t morphs{};
                if (!name(text) || !number(morphs)) return false;
                Shape unused;
                const auto [found, added] = shapes_.try_emplace(text);
                auto& shape = added ? found->second : unused;
                for (; morphs; --morphs) {
                    Morph morph;
                    std::uint16_t count{};
                    if (!name(text) || !number(morph.multiplier) || !number(count) || !has(count * 8ull)) return false;
                    morph.first = at, morph.count = std::isfinite(morph.multiplier) ? count : 0;
                    at += count * 8ull;
                    if (!shape.morphs.try_emplace(text, morph).second) continue;
                    for (std::size_t i = 0; i < count; ++i)
                        shape.vertices = std::max(shape.vertices, detail::Get<std::uint16_t>(bytes_.data() + morph.first + i * 8) + std::size_t{1});
                }
            }
            return true;
        }

        std::vector<std::byte> bytes_;
        ByName<Shape> shapes_;
    };

    enum class MorphGroup { Breasts, Waist, Hips, Legs, Arms, Torso, Other, Count };

    // Slider packs have no groups: by the words in the morph's name.
    inline MorphGroup GroupOf(std::string_view morph) {
        const auto name = Lower(morph);
        const auto any = [&](std::initializer_list<const char*> words) { return std::ranges::any_of(words, [&](const char* word) { return name.contains(word); }); };
        if (any({"breast", "boob", "nipple", "areola", "cleavage", "pushup", "pecs", "bust"})) return MorphGroup::Breasts;
        if (any({"butt", "ass", "hip", "crotch", "pelvi", "groin", "labia", "vagina", "genital", "dimple"})) return MorphGroup::Hips;
        if (any({"leg", "thigh", "calf", "calves", "knee", "ankle", "feet", "foot"})) return MorphGroup::Legs;
        if (any({"forearm", "arm", "wrist", "elbow", "hand", "bicep"})) return MorphGroup::Arms;
        if (any({"waist", "belly", "tummy", "stomach", "abs", "navel", "pregnan"})) return MorphGroup::Waist;
        if (any({"shoulder", "chest", "back", "torso", "rib", "neck", "collar", "clavicle", "sternum"})) return MorphGroup::Torso;
        return MorphGroup::Other;
    }

    struct MorphSlider {
        std::string morph, name;
        float low = 0, high = 1, step = 0.05F;
        std::int64_t sort = 0;
    };

    class MorphSliders {
    public:
        // A later entry for a morph and sex replaces the earlier. False: not a pack.
        bool Merge(std::string_view text) {
            const auto root = ParsePack(text);
            if (!root) return false;
            for (const auto& item : *root) {
                if (!item.is_object()) continue;
                const auto string = [&](const char* key) {
                    const auto at = item.find(key);
                    return at != item.end() && at->is_string() && at->get_ref<const std::string&>().size() <= kMaxMorphName ? at->get<std::string>() : std::string{};
                };
                const auto number = [&](const char* key) {
                    const auto at = item.find(key);
                    return at != item.end() && at->is_number() ? std::clamp(at->get<double>(), -double{kMaxMorphValue}, double{kMaxMorphValue}) : 0.0;
                };
                MorphSlider slider{.morph = string("morph"), .name = string("name")};
                const auto gender = number("gender");
                if (slider.morph.empty() || slider.name.empty() || (gender != 0 && gender != 1)) continue;
                if (number("maximum") > number("minimum")) slider.low = static_cast<float>(number("minimum")), slider.high = static_cast<float>(number("maximum"));
                const float range = slider.high - slider.low;
                slider.step = std::clamp(static_cast<float>(number("interval")), range / 20, range);
                if (const auto sort = item.find("sort"); sort != item.end() && sort->is_number_integer()) slider.sort = sort->get<std::int64_t>();
                auto& sliders = sliders_[gender == 1];
                if (sliders.size() < kMaxMorphsEach || sliders.contains(slider.morph)) sliders.insert_or_assign(slider.morph, slider);
            }
            return true;
        }

        std::vector<const MorphSlider*> For(bool female) const {
            std::vector<const MorphSlider*> out;
            for (const auto& [morph, slider] : sliders_[female]) out.push_back(&slider);
            std::ranges::stable_sort(out, [](const auto* a, const auto* b) { return a->sort != b->sort ? a->sort < b->sort : a->name < b->name; });
            return out;
        }

        std::size_t size() const { return sliders_[0].size() + sliders_[1].size(); }

    private:
        std::array<ByName<MorphSlider>, 2> sliders_;
    };

    // Morph to who set it to value: "" the player, a preset or BodyGen, else a keyword as form text a script set it under.
    // No value is 0.
    using MorphValues = ByName<std::map<std::string, float>>;

    inline float ValidMorph(float value) { return std::isfinite(value) ? std::clamp(value, -kMaxMorphValue, kMaxMorphValue) : 0.0F; }

    inline void SetMorph(MorphValues& values, const std::string& morph, const std::string& keyword, float value) {
        value = ValidMorph(value);
        auto at = values.find(morph);
        if (value == 0) {
            if (at == values.end()) return;
            at->second.erase(keyword);
            if (at->second.empty()) values.erase(at);
            return;
        }
        if (morph.empty() || morph.size() > kMaxMorphName) return;
        if (at == values.end()) {
            if (values.size() >= kMaxMorphsEach) return;
            at = values.try_emplace(morph).first;
        }
        if (at->second.size() < 64 || at->second.contains(keyword)) at->second[keyword] = value;
    }

    inline float MorphOf(const MorphValues& values, std::string_view morph, const std::string& keyword) {
        const auto at = values.find(morph);
        if (at == values.end()) return 0;
        const auto value = at->second.find(keyword);
        return value == at->second.end() ? 0.0F : value->second;
    }

    inline void RemoveKeyword(MorphValues& values, const std::string& keyword) {
        std::erase_if(values, [&](auto& morph) { return morph.second.erase(keyword), morph.second.empty(); });
    }

    // Of several, the largest shows: script mods count on it.
    inline ByName<float> Shown(const MorphValues& values) {
        ByName<float> out;
        for (const auto& [morph, set] : values)
            if (!set.empty()) out[morph] = std::ranges::max(set | std::views::values);
        return out;
    }

    inline ByName<float> OwnMorphs(const MorphValues& values) {
        ByName<float> out;
        for (const auto& [morph, set] : values)
            if (const auto own = set.find(""); own != set.end()) out[morph] = own->second;
        return out;
    }

    inline void SetOwnMorphs(MorphValues& values, const ByName<float>& own) {
        RemoveKeyword(values, "");
        for (const auto& [morph, value] : own) SetMorph(values, morph, "", value);
    }

    // One placed character's, by sex. `set`: these stand in for BodyGen's even when there are none.
    struct MorphRecord {
        std::array<MorphValues, 2> values;
        std::array<bool, 2> set{};
        std::string base;  // of one created in play, whose id another gets once it is gone: the NPC it was made from
        bool Empty() const { return values[0].empty() && values[1].empty() && !set[0] && !set[1]; }
        bool operator==(const MorphRecord&) const = default;
    };

    // By the placed character's form text.
    using MorphRecords = std::map<std::string, MorphRecord>;

    inline std::string EncodeMorphs(const MorphRecords& records) {
        auto out = nlohmann::json::object();
        for (const auto& [actor, record] : records) {
            if (record.Empty()) continue;
            auto& item = out[actor];
            if (!record.base.empty()) item["base"] = record.base;
            for (std::size_t sex = 0; sex < 2; ++sex) {
                if (!record.set[sex] && record.values[sex].empty()) continue;
                auto& values = item[sex ? "female" : "male"] = nlohmann::json::object();
                for (const auto& [morph, set] : record.values[sex]) values[morph] = set;
            }
        }
        return out.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    }

    inline std::optional<MorphRecords> DecodeMorphs(std::string_view text) {
        if (text.size() > kMaxMorphRecordBytes) return std::nullopt;
        const auto root = nlohmann::json::parse(text, nullptr, false);
        if (!root.is_object()) return std::nullopt;
        MorphRecords out;
        for (const auto& [actor, item] : root.items()) {
            if (!ParseForm(actor) || !item.is_object()) continue;
            MorphRecord record;
            if (const auto base = item.find("base"); base != item.end() && base->is_string()) record.base = base->get<std::string>();
            for (std::size_t sex = 0; sex < 2; ++sex) {
                const auto values = item.find(sex ? "female" : "male");
                if (values == item.end() || !values->is_object()) continue;
                record.set[sex] = true;
                for (const auto& [morph, set] : values->items())
                    if (set.is_object())
                        for (const auto& [keyword, value] : set.items())
                            if (value.is_number() && (keyword.empty() || ParseForm(keyword))) SetMorph(record.values[sex], morph, keyword, value.template get<float>());
            }
            out.emplace(actor, std::move(record));
        }
        return out;
    }
}
