#pragma once
#include "fusionui/fo4/Style.h"

#include <span>
#include <string>
#include <vector>

namespace fusionhud::repair { struct Frame; struct ServiceList; }
namespace fusionhud::lists { struct Options; }
namespace fusionhud::legends::view {
struct Row {
    std::string label, value;
    bool dim{}, box{}, checked{};
    float bar = -1;  // 0..1: a meter between the label and the value (DrawChoice); < 0 none
    float conditionThreshold = -1;  // negative for non-equipment bars
};
struct Screen {
    std::string title, status, description;
    std::vector<Row> rows;
    ImTextureID icon{};  // DrawChoice: the selected row's Vault Boy art (LUM_SelectionIcon), tinted the HUD colour; null none
};
struct Input {
    int hint = -1;
    bool accept{}, cancel{}, next{};
    int dx{};
    float modelX{}, modelY{}, modelSize{};
};

Input Draw(const Screen& screen, int& selected, std::span<const fusionui::fo4::Hint> hints, bool armed);
// FNV's levelup_menu.xml / trait_menu.xml layout; `status` is the point counter under the description.
Input DrawChoice(const Screen& screen, int& selected, std::span<const fusionui::fo4::Hint> hints, bool armed);
Input DrawService(const fusionhud::repair::Frame& frame, fusionhud::repair::ServiceList& state, int& selected, std::span<const fusionui::fo4::Hint> hints,
                  const fusionhud::lists::Options& options, bool armed);
struct AllocateRow {
    std::string label;
    int value{};
    bool tagged{}, canAdd{}, canRemove{};
};
struct AllocateScreen {
    std::string title, description, status;
    std::string continueLabel = "Continue";  // "Done" on the last page
    bool canContinue{}, canReset{};
    std::vector<AllocateRow> rows;
};
struct AllocateInput {
    int row = -1, delta{};  // an arrow clicked (or a key pressed) on `row`: +1 add, -1 remove
    bool next{}, reset{}, cancel{};
};
AllocateInput DrawAllocate(const AllocateScreen& screen, int& selected, bool armed);
}
