#pragma once
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <functional>
#include <format>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fusionhud::itemicons {
    inline std::string Lower(std::string_view text) {
        std::string result(text);
        for (auto& c : result) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return result;
    }

    inline std::int64_t Rank(std::string_view file, const std::function<std::optional<int>(std::string_view)>& loadIndex) {
        const auto name = Lower(file);
        if (name == "fo4.json") return 0;
        if (name == "fo76.json" || name == "fo76_power_armor.json") return 1;  // BACUP: disjoint forms
        if (name.size() > 5 && name.ends_with(".json"))
            if (const auto index = loadIndex(std::string_view(file).substr(0, file.size() - 5))) return 1'000'000 + *index;
        return 2;
    }

    struct Hit {
        std::size_t source, icon;
        bool fallback;
    };
    struct Named {
        std::string plugin;
        std::uint32_t objectID;
        std::size_t icon;
        bool fallback;
    };
    struct Source {
        std::string file;
        std::int64_t rank;
        std::vector<Named> forms;
    };

    inline std::map<std::pair<std::string, std::uint32_t>, Hit> Merge(const std::vector<Source>& sources) {
        std::vector<std::size_t> order(sources.size());
        for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
        std::ranges::stable_sort(order, [&](std::size_t a, std::size_t b) {
            return sources[a].rank != sources[b].rank ? sources[a].rank < sources[b].rank : Lower(sources[a].file) < Lower(sources[b].file);
        });
        std::map<std::pair<std::string, std::uint32_t>, Hit> merged;
        for (const auto index : order)
            for (const auto& form : sources[index].forms) merged[{Lower(form.plugin), form.objectID}] = {index, form.icon, form.fallback};
        return merged;
    }

    // Case- and slash-blind, "meshes\" optional.
    inline std::string ModelKey(std::string_view path) {
        auto key = Lower(path);
        std::ranges::replace(key, '/', '\\');
        if (key.starts_with("meshes\\")) key.erase(0, 7);
        return key;
    }

    template <class Runs>
    Runs ThrownIconRuns(Runs rendered, Runs catalog) {
        return rendered.empty() ? std::move(catalog) : std::move(rendered);
    }
}
