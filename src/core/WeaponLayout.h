#pragma once
#include "core/HudLayout.h"
#include "fusionframework/Config.h"
#include <cmath>

namespace fusionhud::weaponlayout {
    namespace hl = fusionui::core::hudlayout;
    enum class Slot { Condition, Picture };
    struct Entry {
        Slot slot;
        const char* key;
        const char* legacy;
        const char* label;
    };
    inline constexpr std::array entries{
        Entry{Slot::Condition, "FusionHUD.weapon_condition", "weapon_condition", "Weapon condition"},
        Entry{Slot::Picture, "FusionHUD.equipped_weapon", "equipped_weapon", "Equipped weapon"}};

    inline void Inherit(hl::ExtLayout& elements, const hl::cfg::Document& doc, hl::Family family,
                        std::string_view preset, hl::Transform weapon) {
        std::string root = preset.empty() ? "" : "presets." + std::string(preset) + ".";
        root += hl::FamilyKey(family);
        for (const auto& entry : entries) {
            if (elements.contains(entry.key)) continue;
            const auto table = root + "." + entry.legacy;
            auto t = weapon;
            if (doc.Table(table)) {
                const auto number = [&](const char* key, float fallback) {
                    const auto value = static_cast<float>(doc.GetFloat(table, key, fallback));
                    return std::isfinite(value) ? value : fallback;
                };
                t = {number("x", 0), number("y", 0), std::clamp(number("scale", 1), hl::kMinScale, hl::kMaxScale),
                     doc.GetBool(table, "visible", true)};
            }
            elements.emplace(entry.key, t);
        }
    }

    inline hl::ExtLayout Preset(const hl::cfg::Document& doc, hl::Family family, std::string_view name, const hl::Layout& own) {
        auto elements = hl::ReadExt(doc, family, name);
        Inherit(elements, doc, family, name, own[hl::Id::Weapon]);
        return elements;
    }
}
