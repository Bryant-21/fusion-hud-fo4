#pragma once
#include <cstdint>
#include <string_view>

namespace fusionhud::workshop::placement {
    constexpr std::uint8_t kValidPlacement = 1;

    // While placing or holding an object: Snap keeps FO4's rules and snapping; Collide skips snapping and waives must-snap;
    // Free skips snapping and waives where the object stands. Saved as [Workshop] sPlacementMode, so it holds between workshops.
    enum class Mode : std::uint8_t { Snap, Collide, Free };
    constexpr Mode Next(Mode mode) { return mode == Mode::Snap ? Mode::Collide : mode == Mode::Collide ? Mode::Free : Mode::Snap; }
    constexpr std::string_view ModeKey(Mode mode) { return mode == Mode::Collide ? "collide" : mode == Mode::Free ? "free" : "snap"; }
    constexpr Mode ModeFromKey(std::string_view key) { return key == "collide" ? Mode::Collide : key == "free" ? Mode::Free : Mode::Snap; }

    // Workshop::PlacementStatusValue: geometry only. The build area (7), wires (6, 8, 9) and the build timer (13) stay.
    constexpr bool Waivable(Mode mode, std::uint8_t status) {
        if (mode == Mode::Collide) return status == 11;
        if (mode != Mode::Free) return false;
        switch (status) {
            case 2: case 3: case 4: case 5: case 10: case 11: case 12: return true;
            default: return false;
        }
    }

    // Why FO4 refuses the spot now. A waived spot already reads valid, and IsLocationValid refuses a floating or
    // intersecting object without saying why, so the reason is the one the last pass waived.
    constexpr std::uint8_t RefusalStatus(std::uint8_t current, std::uint8_t waived) { return current == kValidPlacement ? waived : current; }
}
