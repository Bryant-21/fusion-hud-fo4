#pragma once
#include "core/HudAnim.h"
#include "fusionframework/Config.h"

#include <array>
#include <string>
#include <utility>

namespace fusionhud::settings {
    // 1.2.0 picked a crosshair per state; [Crosshair] sStyle took the place of those keys. Their game becomes sStyle
    // (unless the file already sets it) and the keys go. False when the file had none of them.
    inline bool MigrateCrosshairStates(fusionframework::config::Document& doc) {
        constexpr std::array keys{"sGun", "sDot", "sActivate", "sCommand"};
        std::array<std::string, keys.size()> values;
        bool found = false;
        for (std::size_t i = 0; i < keys.size(); ++i) {
            values[i] = doc.GetString("Crosshair", keys[i], "");
            found = doc.Remove("Crosshair", keys[i]) || found;
        }
        if (found && !doc.Has("Crosshair", "sStyle"))
            doc.Set("Crosshair", "sStyle", std::string(fusionui::core::hud::CrosshairSetFromStateKeys(values)));
        return found;
    }

    // 1.5.0 shipped [PipboyList] bEnabled = true, so true there is no player's choice and false is the default now.
    // False when the file had no such key.
    inline bool MigratePipboyList(fusionframework::config::Document& doc) {
        return doc.Remove("PipboyList", "bEnabled");
    }

    // Shipped as bLocationIcons = false, so false there is no player's choice and true is the default now. False when the file
    // had no such key.
    inline bool MigrateLocationIcons(fusionframework::config::Document& doc) {
        return doc.Remove("Status", "bLocationIcons");
    }

    // 3.0.0 turned [Favorites] bPause into sTime; bPause = false kept the world running. False when the file had no bPause.
    inline bool MigrateFavoritesPause(fusionframework::config::Document& doc) {
        constexpr auto kPause = "bPause";
        const bool paused = doc.GetBool("Favorites", kPause, true);
        if (!doc.Remove("Favorites", kPause)) return false;
        if (!paused && !doc.Has("Favorites", "sTime")) doc.Set("Favorites", "sTime", "run");
        return true;
    }

    // 3.0.0 moved the death tracker here from B21_Respawn ([Respawn] bTrackDeaths / bTrackKnockdowns): a file without
    // [DeathTracker] takes Respawn's choices once, `respawn()` giving its file. False when the file had the table.
    template <class LoadRespawn>
    bool MigrateRespawnDeathTracker(fusionframework::config::Document& doc, LoadRespawn&& respawn) {
        constexpr auto kRespawn = "Respawn";
        if (doc.Has("DeathTracker", "bDeaths") || doc.Has("DeathTracker", "bKnockdowns")) return false;
        const fusionframework::config::Document old = respawn();
        doc.Set("DeathTracker", "bDeaths", old.GetBool(kRespawn, "bTrackDeaths", false));
        doc.Set("DeathTracker", "bKnockdowns", old.GetBool(kRespawn, "bTrackKnockdowns", false));
        return true;
    }

    // Covers 1.4.0's icon switches and test builds' keys. False when the file had none of them.
    inline bool MigrateItemIcons(fusionframework::config::Document& doc) {
        using Key = std::pair<const char*, const char*>;
        constexpr Key kIcons{"ItemLists", "bIcons"}, kColors{"ItemLists", "bIconColors"}, kTagIcons{"IconLibrary", "bEnabled"},
            kSource{"IconLibrary", "sIconSource"}, kStyle{"ItemLists", "sIcons"}, kLibrary{"ItemLists", "sIconLibrary"};
        const bool icons = doc.GetBool(kIcons.first, kIcons.second, true), tagIcons = doc.GetBool(kTagIcons.first, kTagIcons.second, false);
        const bool colors = doc.GetBool(kColors.first, kColors.second, true);
        const auto source = doc.GetString(kSource.first, kSource.second, "auto");
        const auto style = doc.GetString(kStyle.first, kStyle.second, !icons ? "none" : !tagIcons ? "dynamic" : source == "fusion" ? "fusion" : "fallui");
        const auto library = doc.GetString(kLibrary.first, kLibrary.second, source == "fusion" ? "auto" : source);
        bool found = false;
        for (const auto& [table, key] : {kIcons, kColors, kTagIcons, kSource, kStyle, kLibrary}) found = doc.Remove(table, key) || found;
        if (found && !doc.Has("Icons", "sStyle")) doc.Set("Icons", "sStyle", style);
        if (found && !doc.Has("Icons", "sFallUILibrary") && library != "auto") doc.Set("Icons", "sFallUILibrary", library);
        if (found && !colors) doc.Set("General", "sIconColors", "monochrome");
        if (doc.GetString("Icons", "sStyle", "") == "static") {
            doc.Set("Icons", "sStyle", "fusion");
            found = true;
        }
        return found;
    }
}
