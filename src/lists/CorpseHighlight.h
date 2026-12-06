#pragma once
#include "core/AreaLootRules.h"
#include "core/CorpseHighlightRules.h"

#include <cstdint>

namespace fusionhud::corpses::highlight {
    // Any thread. Off does no work.
    void Configure(bool enabled, Unhighlight mode, Filter filter);
    void OnDeath(std::uint32_t actor);
    void Inspected(RE::Actor& actor);

    void Install();
    void BeforeLoad();
    void AfterLoad();
    // kPreSaveGame / kPostSaveGame: keeps runtime shaders out of the save.
    void BeforeSave();
    void AfterSave();
}
