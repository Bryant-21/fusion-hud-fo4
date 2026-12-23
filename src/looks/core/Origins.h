#pragma once
#include "looks/core/Looks.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace fusionhud::looks::origins {
    struct Origin {
        std::string key;
        std::string name;
        std::string plugin;
    };

    inline std::string NameOf(const std::vector<Origin>& origins, std::string_view key, std::string_view human) {
        const auto at = std::ranges::find(origins, key, &Origin::key);
        return key.empty() || at == origins.end() ? std::string(human) : at->name;
    }

    inline Choices List(const std::vector<Origin>& origins, std::string_view current) {
        const auto first = std::ranges::find_if(origins, [](const Origin& origin) { return !origin.plugin.empty(); });
        const bool several = std::any_of(first, origins.end(), [&](const Origin& origin) { return origin.plugin != first->plugin; });
        Choices out;
        for (const auto& origin : origins) {
            auto text = origin.name;
            if (several && !origin.plugin.empty()) text += " (" + origin.plugin.substr(0, origin.plugin.rfind('.')) + ")";
            if (origin.key == current) out.selected = static_cast<int>(out.entries.size());
            out.entries.push_back({std::move(text), origin.key == current});
        }
        return out;
    }
}
