#pragma once
#include "fusionhud/Hud.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fusionhud::fnvui::core {
    // The engine's barter price of an item once a converted mod's fBarterBuyBase / fBarterSellBase scale applies (the
    // player's own sales take the sell scale). A priced item never scales below 1: Nova Arizona's denarii prices are
    // a quarter of the caps ones and the engine rounds a fraction down to a free item.
    inline float ScaledBarterPrice(float price, bool playerSelling, float buyScale, float sellScale) {
        const float scale = playerSelling ? sellScale : buyScale;
        if (scale == 1.0F || price <= 0.0F) return price;
        return std::max(price * scale, 1.0F);
    }

    // A New Vegas texture path (relative to Data\Textures, as SetLoadScreenTexture / SetCustomMapMarkerIcon take it) as
    // BSTextureDB::Demand wants it: backslashes and a "textures\" prefix. Nothing for an unsafe or non-.dds path.
    inline std::optional<std::string> TexturesPath(std::string_view path) {
        std::string out;
        for (const char c : path) out += c == '/' ? '\\' : c;
        const auto lower = [&](std::string_view prefix) {
            if (out.size() < prefix.size()) return false;
            for (std::size_t i = 0; i < prefix.size(); ++i)
                if (std::tolower(static_cast<unsigned char>(out[i])) != prefix[i]) return false;
            return true;
        };
        while (!out.empty() && out.front() == '\\') out.erase(0, 1);
        if (lower("data\\")) out.erase(0, 5);
        if (!lower("textures\\")) out.insert(0, "textures\\");
        if (out.size() <= 13 || out.find(':') != std::string::npos || out.find("..") != std::string::npos) return std::nullopt;
        const auto ext = std::string_view(out).substr(out.size() - 4);
        if (ext[0] != '.' || (ext[1] | 0x20) != 'd' || (ext[2] | 0x20) != 'd' || (ext[3] | 0x20) != 's') return std::nullopt;
        return out;
    }

    // Where a script-named texture may be, in lookup order: the converter's namespace (Data\Textures\fnv\<path>, as
    // conversions never write vanilla FO4 paths), then the path as given. Empty for a path TexturesPath refuses.
    inline std::vector<std::string> TextureCandidates(std::string_view path) {
        auto given = TexturesPath(path);
        if (!given) return {};
        constexpr std::string_view kNamespace = "fnv\\";
        const auto relative = std::string_view(*given).substr(9);  // after "textures\"
        const bool namespaced = relative.size() > kNamespace.size() &&
                                std::equal(kNamespace.begin(), kNamespace.end(), relative.begin(),
                                           [](char a, char b) { return a == std::tolower(static_cast<unsigned char>(b)); });
        if (namespaced) return {*given};
        return {"textures\\fnv\\" + std::string(relative), *given};
    }

    // The first candidate `exists` finds (loose or in a loaded archive); nothing when none does, so a missing file is
    // never handed to BSTextureDB::Demand.
    template <class Exists>
    std::optional<std::string> ExistingTexture(std::string_view path, Exists&& exists) {
        for (auto& candidate : TextureCandidates(path))
            if (exists(candidate)) return std::move(candidate);
        return std::nullopt;
    }

    // The Pip-Boy world map entry nearest (x, y) in root-world units, within `tolerance`; -1 for none.
    struct MapPoint {
        double x{}, y{};
    };
    inline int NearestMarker(std::span<const MapPoint> markers, MapPoint at, double tolerance) {
        int best = -1;
        double bestSq = tolerance * tolerance;
        for (std::size_t i = 0; i < markers.size(); ++i) {
            const double dx = markers[i].x - at.x, dy = markers[i].y - at.y, sq = dx * dx + dy * dy;
            if (sq <= bestSq) {
                bestSq = sq;
                best = static_cast<int>(i);
            }
        }
        return best;
    }

    inline std::string WithReputation(std::string_view name, std::string_view faction, std::string_view title) {
        std::string out(name);
        if (faction.empty()) return out;
        out += '\n';
        out += faction;
        if (!title.empty()) {
            out += ": ";
            out += title;
        }
        return out;
    }

    // JohnnyGuitar's SetDisablePlayerControlsHUDVisibilityFlags bits (New Vegas HUDMainMenu visibility flags): the HUD
    // elements that stay up while the player's controls are disabled. -1 = never set: Fallout 4's own HUD behaviour.
    enum HudFlag : std::uint32_t {
        kActionPoints = 0x1,
        kHitPoints = 0x2,
        kRadiationMeter = 0x4,
        kEnemyHealth = 0x8,
        kQuestReminder = 0x10,
        kRegionLocation = 0x20,
        kReticle = 0x40,
        kSneakMeter = 0x80,
        kMessages = 0x100,
        kInfo = 0x200,
        kSubtitles = 0x400,
        kHotkeys = 0x800,
        kXpMeter = 0x1000,
        kHardcore = 0x10000,
    };

    constexpr bool Keeps(std::int32_t flags, HudFlag flag) { return flags < 0 || (static_cast<std::uint32_t>(flags) & flag) != 0; }

    // The HUD's fades with every element the flags do not keep at 0. New Vegas groups the compass and the active
    // effects with the hit points, and ammo, condition and explosives with the action points.
    inline fusionui::screens::hud::Fades DisabledControlsFades(fusionui::screens::hud::Fades fades, std::int32_t flags) {
        if (flags < 0) return fades;
        const auto keep = [&](float& fade, HudFlag flag) {
            if (!Keeps(flags, flag)) fade = 0;
        };
        for (auto* fade : {&fades.hp, &fades.compass, &fades.effects}) keep(*fade, kHitPoints);
        for (auto* fade : {&fades.ap, &fades.ammo, &fades.overheat, &fades.condition, &fades.explosives, &fades.magicka})
            keep(*fade, kActionPoints);
        keep(fades.rads, kRadiationMeter);
        keep(fades.enemy, kEnemyHealth);
        keep(fades.quests, kQuestReminder);
        keep(fades.crit, kReticle);
        keep(fades.stealth, kSneakMeter);
        keep(fades.rollover, kInfo);
        keep(fades.xp, kXpMeter);
        keep(fades.needs, kHardcore);
        return fades;
    }
}
