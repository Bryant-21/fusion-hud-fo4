#pragma once
#include "fusionhud/Abi.h"
#include "fusionui/screens/Inventory.h"

#include <string>
#include <string_view>
#include <utility>

namespace fusionhud::inspect {
    void Install();
    bool Enabled();
    // The card of a stack outside Inspect (the transfer window). Main thread.
    fusionui::screens::Item StackCard(const Scaleform::GFx::Value& cardInfo, const FUSIONHUD_InspectSubject& subject,
                                      std::string_view title, int count, float& threshold);
    // The item an Inspect screen or workbench shows. Main thread.
    FUSIONHUD_InspectSubject Subject(RE::ExamineMenu& menu);
    void InstallWorkbenchList();
    void InstallWorkbenchScrap();
    // Any thread.
    bool AdvancedModDescriptions();
    void InstallWorkbenchHighlight();
    void InstallArmorPreview();
    // What a magazine, bobblehead or skill book grants, as FO4's perk notice tells it: {name, description}; an empty
    // description when it grants nothing. Game thread.
    std::pair<std::string, std::string> Grant(RE::TESBoundObject& object);
}
