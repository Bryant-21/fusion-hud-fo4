#pragma once
#include "fusionframework/ModelPreview.h"
#include "fusionui/screens/Inventory.h"

// The model preview is FusionFramework's (fusionframework/ModelPreview.h), shared with other mods' menus.
namespace fusionhud::transfer {
    using Preview = fusionframework::ModelPreview;
    using fusionframework::KeepVatsTargets;
    // Where an item's model goes for the window's `slot`, by [Transfer] bLargePreview. Main thread.
    fusionui::screens::PreviewSlot PlacePreview(fusionui::screens::PreviewSlot slot, const RE::TESBoundObject& object);
}
