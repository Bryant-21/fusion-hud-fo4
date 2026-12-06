#pragma once
#include "fusionhud/Abi.h"
#include "fusionui/screens/Inventory.h"

#include <string_view>

namespace fusionhud::inspect {
    void Install();
    bool Enabled();
    // The card of a stack outside Inspect (the transfer window). Main thread.
    fusionui::screens::Item StackCard(const Scaleform::GFx::Value& cardInfo, const FUSIONHUD_InspectSubject& subject,
                                      std::string_view title, int count);
    void InstallWorkbenchList();
    // Any thread.
    bool AdvancedModDescriptions();
    void InstallWorkbenchHighlight();
    void InstallArmorPreview();
}
