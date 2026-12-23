#pragma once
// The stock LevelUpMenu stays the engine side; the Vault Boys and the plates under them are its movie's (Layer),
// drawn below this frame.
#include "perks/core/PerkChart.h"
#include "fusionui/Abi.h"

#include <imgui.h>

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace fusionhud::perks {
    struct Texts {
        std::string confirm = "Confirm selection?", lowRequirements = "Requirements not met.", prevRank = "PREV RANK",
                    nextRank = "NEXT RANK", accept = "ACCEPT", close = "CLOSE", choose = "Choose", level = "LEVEL",
                    requiresLevel = "Requires: Level", hold = "Hold";
    };

    struct ProviderHint {
        std::string provider, id, key, label;
        std::uint32_t pad = FUSIONUI_PAD_COUNT;  // FUSIONUI_PAD_*; COUNT: keyboard only
        std::uint32_t keyboard{};  // the provider's bound virtual key; 0: its keycap's letter
        float hold{};
        bool enabled{};
    };

    struct View {
        Chart chart;
        std::vector<ProviderHint> hints;
        int points{};
        int level{};
        float xp{};
        // GetPerkInfoByRank's answer for `infoId` at `infoRank` (0-based), when browsing ranks.
        std::uint32_t infoId{};
        int infoRank{-1};
        std::string info;
        Texts texts;
        bool preview{};  // desktop preview: no stock movie, so the plates and Vault Boys are drawn as stand-ins here
    };

    // What the frame asks of the stock menu's code object (LevelUpMenu BGSCodeObj).
    struct Request {
        enum class Kind { Select, Sound, PerkSound, StopPerkSound, RankInfo, Close, Hint } kind;
        std::uint32_t id{};
        int rank{};
        std::string sound;
        std::string provider, hint;
    };

    // Drawn by the stock movie under the frame, in screen pixels (x0 y0 x1 y1) of a screenW x screenH display:
    // filled plates, FO4's poster, shades on it, Vault Boys, then the poster's paper overlay.
    struct Plate {
        std::array<float, 4> box{};
        ImU32 color{};
        std::vector<std::array<float, 2>> points;
        bool operator==(const Plate&) const = default;
    };
    struct ArtBox {
        std::uint32_t id{};
        std::array<float, 4> box{};
        Art state{};
        ImU32 tint{};     // the multiply white line art takes (TintsArt)
        bool selected{};  // an owned selection replays its perk sound each time its loop ends
    };
    struct Layer {
        std::vector<Plate> plates;
        std::optional<std::array<float, 4>> poster;
        std::vector<Plate> shades;
        std::vector<ArtBox> art;
        float screenW{}, screenH{};
    };

    struct State {
        Cell cursor{};
        Cell shown{-1, -1};
        int shownRank{-1};
        RankView ranks;
        bool confirming{};
        double errorUntil{};
        float scroll{};
        bool pointerPicked{};  // the mouse, not a step or a tab, chose the cursor
        GridView grid;
        bool gridPlaced{};
        double zoomSoundAt{};
        std::optional<Cell> steppedFrom;  // this frame's keyboard / pad step, which the poster follows
        std::vector<std::array<float, 4>> covers;  // last frame's panels over the chart (x y w h): the mouse stops there
        std::vector<Slot> slots;
        std::vector<std::pair<int, std::array<float, 4>>> tabs;
    };

    void Menu(const View& view, State& state, std::vector<Request>& requests, Layer& layer);
}
