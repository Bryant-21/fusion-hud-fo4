#pragma once
// The death tracker's counts per character, kept in a file of their own so loading an older save never takes a death back.
#include "core/JsonField.h"

#include <charconv>
#include <cstdint>
#include <format>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace fusionhud::deathtracker {
    struct Tally {
        std::uint32_t deaths{}, knockdowns{};
        bool operator==(const Tally&) const = default;
    };
    using Tallies = std::map<std::uint32_t, Tally>;

    // BGSSaveLoadManager::currentPlayerID, the character the save names carry. Its high half holds flags (mods loaded,
    // Survival) that change on the same character, so only the low half names it.
    inline std::uint32_t CharacterKey(std::uint64_t playerId) { return static_cast<std::uint32_t>(playerId); }

    // nullopt when the text is no counts file; entries it cannot read are dropped.
    inline std::optional<Tallies> Parse(std::string_view text) {
        const auto root = nlohmann::json::parse(text, nullptr, false);
        if (!root.is_object() || !root.contains("characters") || !root["characters"].is_object()) return std::nullopt;
        Tallies tallies;
        for (const auto& [name, entry] : root["characters"].items()) {
            std::uint32_t key{};
            const auto* end = name.data() + name.size();
            if (name.size() != 8 || std::from_chars(name.data(), end, key, 16).ptr != end || !entry.is_object()) continue;
            const auto deaths = jsonfield::Get<std::uint32_t>(entry, "deaths", 0), knockdowns = jsonfield::Get<std::uint32_t>(entry, "knockdowns", 0);
            if (deaths && knockdowns) tallies[key] = {*deaths, *knockdowns};
        }
        return tallies;
    }

    inline std::string Serialize(const Tallies& tallies) {
        nlohmann::json characters = nlohmann::json::object();
        for (const auto& [key, tally] : tallies)
            characters[std::format("{:08X}", key)] = {{"deaths", tally.deaths}, {"knockdowns", tally.knockdowns}};
        return nlohmann::json{{"version", 1}, {"characters", characters}}.dump(2);
    }
}
