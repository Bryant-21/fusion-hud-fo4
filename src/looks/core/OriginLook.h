#pragma once
// A layer between the character's own face and a skin.
#include "looks/core/Looks.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fusionhud::looks::origins {
    inline constexpr std::size_t kMaxLookParts = 1024, kMaxOwnParts = 64, kMaxTones = 64;

    // Forms are form text ("Plugin.esp|00ABCD").
    using Replacement = std::pair<std::string, std::string>;  // what is worn, what takes its place; either can be nothing
    using Replacements = std::vector<Replacement>;

    struct Part {
        int type = -1;
        std::string form;
        bool operator==(const Part&) const = default;
    };
    using Parts = std::vector<Part>;

    struct Look {
        std::string face;
        std::vector<std::uint32_t> tones;  // 0x00BBGGRR, the usual one first; empty: FO4's
        std::vector<std::string> parts;
        Replacements replace;              // FO4's head parts refitted to the race
        std::string skin;                  // the armour worn as the naked skin; empty: FO4's
        struct Head {
            Parts parts;             // no types as parsed
            std::uint32_t tone = 0;
            bool operator==(const Head&) const = default;
        };
        std::vector<Head> heads;  // whole heads, which FO4's parts, sculpting and face paint do not fit: the only ones the race has
        bool fixed() const { return !heads.empty(); }
        // FO4's face textures would cover a whole head too.
        bool changesFace() const { return fixed() || !face.empty(); }
        bool has(std::string_view form) const { return std::ranges::find(parts, form) != parts.end(); }
        bool empty() const { return face.empty() && tones.empty() && parts.empty() && replace.empty() && skin.empty() && heads.empty(); }
        bool operator==(const Look&) const = default;
    };

    struct Tone {
        std::uint16_t id = 0;
        std::uint32_t color = 0;
        bool operator==(const Tone&) const = default;
    };

    struct Worn {
        std::string key;
        Parts own;
        std::string texture;
        std::optional<Tone> tone;
        bool operator==(const Worn&) const = default;
    };

    namespace detail {
        inline std::string FormOfKey(const nlohmann::json& value) {
            if (!value.is_string()) return {};
            const auto& key = value.get_ref<const std::string&>();
            const auto colon = key.find(':');
            if (colon == std::string::npos || colon == 0 || colon > 8) return {};
            std::uint32_t id = 0;
            const auto [end, error] = std::from_chars(key.data(), key.data() + colon, id, 16);
            const auto plugin = key.substr(colon + 1);
            if (error != std::errc{} || end != key.data() + colon || plugin.empty() || plugin.size() > 260 || plugin.find_first_of("/\\:|") != std::string::npos) return {};
            return std::format("{}|{:06X}", plugin, id & 0xFFFFFF);
        }

        inline std::optional<std::uint32_t> ToneOfText(const nlohmann::json& value) {
            if (!value.is_string()) return std::nullopt;
            const auto& text = value.get_ref<const std::string&>();
            std::uint32_t rgb = 0;
            if (text.size() != 7 || text[0] != '#') return std::nullopt;
            const auto [end, error] = std::from_chars(text.data() + 1, text.data() + 7, rgb, 16);
            if (error != std::errc{} || end != text.data() + 7) return std::nullopt;
            return (rgb & 0xFF) << 16 | (rgb & 0xFF00) | rgb >> 16;
        }

        inline const nlohmann::json& Member(const nlohmann::json& object, const char* key) {
            static const nlohmann::json none;
            const auto at = object.is_object() ? object.find(key) : object.end();
            return object.is_object() && at != object.end() ? *at : none;
        }
    }

    inline std::array<Look, 2> ParseLooks(const nlohmann::json& entry) {
        using namespace detail;
        std::array<Look, 2> looks;
        for (std::size_t female = 0; female < 2; ++female) {
            const char* sex = female ? "female" : "male";
            auto& look = looks[female];
            const auto& skin = Member(Member(entry, "skin"), sex);
            look.face = FormOfKey(Member(skin, "face"));
            look.skin = FormOfKey(Member(skin, "armor"));
            if (const auto& tones = Member(skin, "tones"); tones.is_array())
                for (const auto& value : tones)
                    if (const auto tone = ToneOfText(value); tone && look.tones.size() < kMaxTones) look.tones.push_back(*tone);
            if (const auto& parts = Member(Member(entry, "headParts"), sex); parts.is_array())
                for (const auto& value : parts)
                    if (auto form = FormOfKey(value); !form.empty() && look.parts.size() < kMaxLookParts) look.parts.push_back(std::move(form));
            if (const auto& replace = Member(Member(entry, "replaceParts"), sex); replace.is_object())
                for (const auto& [key, value] : replace.items()) {
                    auto from = FormOfKey(key), to = FormOfKey(value);
                    if (!from.empty() && !to.empty() && look.replace.size() < kMaxLookParts) look.replace.emplace_back(std::move(from), std::move(to));
                }
            if (const auto& heads = Member(Member(entry, "presets"), sex); heads.is_array())
                for (const auto& value : heads) {
                    const auto tone = ToneOfText(Member(value, "tone"));
                    const auto& parts = Member(value, "parts");
                    if (!tone || !parts.is_array() || look.heads.size() == kMaxTones) continue;
                    Look::Head head{.tone = *tone};
                    for (const auto& key : parts)
                        if (auto form = FormOfKey(key); !form.empty() && head.parts.size() < kMaxOwnParts) head.parts.push_back({-1, std::move(form)});
                    if (!head.parts.empty()) look.heads.push_back(std::move(head));
                }
        }
        return looks;
    }

    inline std::string Refitted(const Look& look, std::string_view form) {
        const auto at = std::ranges::find(look.replace, form, &Replacement::first);
        return at == look.replace.end() ? std::string{} : at->second;
    }

    inline std::string OwnOfType(const Parts& own, int type) {
        const auto at = std::ranges::find(own, type, &Part::type);
        return at == own.end() ? std::string{} : at->form;
    }

    // What the character would wear without the look; nullopt: what it wears is not the look's.
    inline std::optional<std::string> Unfitted(const Look& look, const Parts& own, const Part& worn) {
        std::optional<std::string> found;
        for (const auto& [from, to] : look.replace) {
            if (to != worn.form) continue;
            if (std::ranges::find(own, from, &Part::form) != own.end()) return from;  // several parts can share one replacement
            if (!found) found = from;
        }
        if (!found && look.has(worn.form)) found = OwnOfType(own, worn.type);
        return found;
    }

    inline constexpr int kFacePart = 1, kMeatcapPart = 7;

    inline int HeadOf(const Look& look, const Parts& worn) {
        const auto face = OwnOfType(worn, kFacePart);
        const auto at = std::ranges::find_if(look.heads, [&](const auto& head) { return OwnOfType(head.parts, kFacePart) == face; });
        return face.empty() || at == look.heads.end() ? -1 : static_cast<int>(at - look.heads.begin());
    }

    // `whole`: its own hair too, in place of what the race's character has picked.
    inline Replacements PutHeadOn(const Look& look, const Look::Head& head, const Parts& worn, bool whole) {
        Replacements out;
        for (const auto& part : worn) {
            if (part.type == kMeatcapPart || (!whole && look.has(part.form))) continue;
            if (auto form = OwnOfType(head.parts, part.type); form != part.form) out.emplace_back(part.form, std::move(form));
        }
        for (const auto& part : head.parts)
            if (std::ranges::find(worn, part.type, &Part::type) == worn.end() && whole) out.emplace_back("", part.form);
        return out;
    }

    inline Replacements PutOn(const Look& look, const Parts& worn) {
        if (look.fixed()) {
            const auto head = HeadOf(look, worn);
            return PutHeadOn(look, look.heads[static_cast<std::size_t>(std::max(head, 0))], worn, head < 0);
        }
        Replacements out;
        for (const auto& part : worn)
            if (auto to = Refitted(look, part.form); !to.empty()) out.emplace_back(part.form, std::move(to));
        return out;
    }

    inline bool Orphaned(const Worn& worn, std::string_view form) {
        const auto plugin = form.substr(0, std::min(form.find('|'), form.size())), origin = std::string_view(worn.key).substr(0, worn.key.find('/'));
        const bool same = !plugin.empty() && std::ranges::equal(plugin, origin, [](unsigned char a, unsigned char b) { return std::tolower(a) == std::tolower(b); });
        return same && form != worn.texture && std::ranges::find(worn.own, form, &Part::form) == worn.own.end();
    }

    // The character's own parts back without the look's help; `listed` has no parts of the character's FO4 race.
    inline Replacements Recover(const Worn& worn, const Parts& listed) {
        Replacements out;
        for (const auto& part : listed)
            if (Orphaned(worn, part.form)) out.emplace_back(part.form, OwnOfType(worn.own, part.type));
        for (const auto& own : worn.own)
            if (std::ranges::find(listed, own.type, &Part::type) == listed.end()) out.emplace_back("", own.form);
        return out;
    }

    inline Replacements Changes(const Parts& worn, const Parts& want) {
        Replacements out;
        for (const auto& part : worn)
            if (auto form = OwnOfType(want, part.type); form != part.form) out.emplace_back(part.form, std::move(form));
        for (const auto& part : want)
            if (std::ranges::find(worn, part.type, &Part::type) == worn.end()) out.emplace_back("", part.form);
        return out;
    }

    // The race's head is not on: the player's save is from before it could be, or something put the character's back.
    inline bool OwnFaceOn(const Parts& own, const Parts& worn) {
        const auto face = OwnOfType(worn, kFacePart);
        return !face.empty() && OwnOfType(own, kFacePart) == face;
    }

    inline Replacements TakeOff(const Look& look, const Parts& own, const Parts& worn) {
        if (look.fixed() && !OwnFaceOn(own, worn)) return Changes(worn, own);
        Replacements out;
        for (const auto& part : worn)
            if (auto to = Unfitted(look, own, part)) out.emplace_back(part.form, std::move(*to));
        return out;
    }

    inline std::string OwnTexture(const Look& look, const Worn& worn, const Parts& parts, const std::string& now) {
        return now == look.face || (look.fixed() && !worn.key.empty() && !OwnFaceOn(worn.own, parts)) ? worn.texture : now;
    }

    inline Parts OwnParts(const Look& look, const Parts& before, const Parts& worn) {
        if (look.fixed() && !before.empty() && !OwnFaceOn(before, worn)) return before;  // the parts a whole head leaves no room for are only there
        Parts out;
        for (const auto& part : worn) {
            const auto own = Unfitted(look, before, part).value_or(part.form);
            if (!own.empty()) out.push_back({part.type, own});
        }
        return out;
    }

    inline std::optional<std::uint32_t> ToneFor(const Look& look, std::uint32_t now) {
        if (look.tones.empty() || std::ranges::find(look.tones, now) != look.tones.end()) return std::nullopt;
        return look.tones.front();
    }

    // `find` gives null for a form that is no part of this list.
    template <class T, class Name, class Find>
    std::vector<T*> Offered(const Look& look, const std::vector<T*>& list, Name&& name, Find&& find) {
        std::vector<T*> out;
        const auto add = [&](T* part) {
            if (std::ranges::find(out, part) == out.end()) out.push_back(part);
        };
        for (auto* part : list) {
            auto* refitted = part ? find(Refitted(look, name(*part))) : nullptr;
            add(refitted ? refitted : part);
        }
        for (const auto& form : look.parts)
            if (auto* part = find(form)) add(part);
        return out;
    }

    inline nlohmann::json Encode(const Worn& worn) {
        nlohmann::json out{{"key", worn.key}, {"texture", worn.texture}, {"own", nlohmann::json::array()}};
        for (const auto& part : worn.own) out["own"].push_back({part.type, part.form});
        if (worn.tone) out["tone"] = {worn.tone->id, worn.tone->color};
        return out;
    }

    inline Worn Decode(const nlohmann::json& in) {
        using detail::Member;
        Worn worn;
        const auto string = [](const nlohmann::json& value) { return value.is_string() ? value.get<std::string>() : std::string{}; };
        worn.key = string(Member(in, "key"));
        if (worn.key.empty()) return worn;
        worn.texture = string(Member(in, "texture"));
        if (const auto& own = Member(in, "own"); own.is_array())
            for (const auto& part : own)
                if (worn.own.size() < kMaxOwnParts && part.is_array() && part.size() == 2 && part[0].is_number_integer() && part[1].is_string())
                    worn.own.push_back({part[0].get<int>(), part[1].get<std::string>()});
        if (const auto& tone = Member(in, "tone"); tone.is_array() && tone.size() == 2 && tone[0].is_number_unsigned() && tone[1].is_number_unsigned())
            worn.tone = {tone[0].get<std::uint16_t>(), tone[1].get<std::uint32_t>() & 0xFFFFFF};
        return worn;
    }
}
