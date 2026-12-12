#pragma once
// nlohmann's value() throws when the key holds another type, and the files read here come from other mods and users.
#include <nlohmann/json.hpp>

#include <optional>

namespace fusionhud::jsonfield {
    // `fallback` when the key is absent, nullopt when it holds another type.
    template <class T>
    std::optional<T> Get(const nlohmann::json& object, const char* key, T fallback) {
        const auto found = object.find(key);
        if (found == object.end()) return fallback;
        try {
            return found->get<T>();
        } catch (const nlohmann::json::type_error&) {
            return std::nullopt;
        }
    }
}
