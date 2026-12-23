#pragma once
#include "fusionframework/icons/Raster.h"
#include "fusionui/screens/IconRun.h"
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace RE { class TESBoundObject; class ExtraDataList; }

namespace fusionhud::itemicons {
    using Runs = std::vector<fusionui::screens::hud::IconRun>;

    // kGameDataReady.
    void Load();
    // `weapons` also answers from fallback_forms: base-form icons of weapons the runtime renderer would draw with their
    // attachments.
    const fusionframework::icons::Icon* ForForm(std::uint32_t formID, bool weapons = true);
    Runs ListRuns(std::uint32_t formID, bool weapons = true);
    // Any thread. Empty when the style's icon pack has no such art.
    std::string ListArtKey(std::string_view art);
    // `request` queues the render the key needs. Any thread.
    std::string Key(RE::TESBoundObject& item, const RE::ExtraDataList* extra, bool request = true);
    struct Lookup {
        bool known{};
        bool pending{};
        Runs runs;
    };
    std::string GlyphKey(std::string_view name);
    // Any thread.
    Lookup Find(std::string_view key, int grid = fusionframework::icons::kListIconSize);
    // Queued once per Key() render key. Not known: grenades, mines and anything that is no rendered weapon.
    Lookup Side(RE::TESBoundObject& item, const RE::ExtraDataList* extra);
    // Unlike Key() it renders forms the catalog knows too. Known and not pending with no runs: the render failed, so the
    // caller falls back.
    Lookup Thrown(RE::TESBoundObject& item);
    Runs StackRuns(RE::TESBoundObject& item, const RE::ExtraDataList* extra);
    // `found`, or a stand-in while its render is pending, when it drew nothing, or for a form that is never rendered (a
    // magazine): the catalog's art, else its category's.
    Runs OrStandIn(Runs found, std::uint32_t formID, int grid = fusionframework::icons::kListIconSize);
    std::uint64_t Revision();
    // Any thread. Drops every rendered icon, so each is drawn again when next shown.
    void Rebuild();
    // Main thread, each HUD or list frame.
    void Tick();
    // Any thread. While true the icon renderer drives the engine's inventory 3D: a 3D preview on screen meanwhile
    // flickered with each render and lost its model when the renderer closed, so previews wait for it.
    bool Rendering();
}
