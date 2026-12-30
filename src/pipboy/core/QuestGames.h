#pragma once
#include "fusionframework/PluginCatalogRules.h"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// The game a quest comes from, by the plugin that owns its record. Groups come from the QuestGames catalogs
// (docs/status/quest-games.md); a plugin no group fits is Other().
namespace fusionhud::pipboy::core {
    class QuestGames {
    public:
        // A later document may add plugins to an earlier one's group by its id, rename it, or bring a group of its own.
        void Add(const nlohmann::json& document) {
            const auto groups = document.find("groups");
            if (groups == document.end() || !groups->is_array()) return;
            const auto text = [](const nlohmann::json& entry, const char* key) {
                const auto found = entry.find(key);
                return found != entry.end() && found->is_string() ? found->get<std::string>() : std::string{};
            };
            for (const auto& entry : *groups) {
                if (!entry.is_object()) continue;
                const auto id = text(entry, "id");
                if (id.empty()) continue;
                const auto [known, added] = ids_.emplace(id, names_.size());
                if (added) names_.push_back(id);
                if (auto name = text(entry, "name"); !name.empty()) names_[known->second] = std::move(name);
                if (const auto plugins = entry.find("plugins"); plugins != entry.end() && plugins->is_array())
                    for (const auto& plugin : *plugins)
                        if (plugin.is_string()) plugins_[fusionframework::catalog::LowerAscii(plugin.get<std::string>())] = known->second;
            }
        }

        std::size_t Other() const { return names_.size(); }
        // Empty for Other().
        std::string_view NameOf(std::size_t group) const { return group < names_.size() ? std::string_view(names_[group]) : std::string_view{}; }

        // An unlisted mod belongs to the last of its masters that is another game's: FO3.esm itself builds on FNV.esm, so a
        // Fallout 3 mod names both. Fallout 4 is a master of every mod and says nothing.
        std::size_t GroupOf(std::string_view plugin, const std::vector<std::string_view>& masters) const {
            if (const auto listed = Listed(plugin); listed != Other()) return listed;
            const auto fallout4 = Listed("Fallout4.esm");
            if (IsCreation(plugin)) return fallout4;
            for (auto master = masters.rbegin(); master != masters.rend(); ++master)
                if (const auto listed = Listed(*master); listed != Other() && listed != fallout4) return listed;
            return Other();
        }

        // Whether the plugins' groups name more than one game; other mods are not a game.
        bool Several(const std::set<std::size_t>& groups) const { return groups.size() - groups.count(Other()) > 1; }

    private:
        // The Creations that come with the game: cc, the studio's three letters, FO4 and a number ("ccZSEF04001-BHouse.esm"
        // spells it with a zero).
        static bool IsCreation(std::string_view plugin) {
            const auto name = fusionframework::catalog::LowerAscii(plugin);
            return name.starts_with("cc") && name.size() > 8 && (name.compare(5, 3, "fo4") == 0 || name.compare(5, 3, "f04") == 0);
        }

        std::size_t Listed(std::string_view plugin) const {
            const auto found = plugins_.find(fusionframework::catalog::LowerAscii(plugin));
            return found == plugins_.end() ? Other() : found->second;
        }

        std::vector<std::string> names_;
        std::unordered_map<std::string, std::size_t> ids_, plugins_;
    };
}
