#include "hud/MwbCounts.h"
#include "fusionui/screens/DynamicWheel.h"
#include "inspect/core/Card.h"
#include <cassert>
#include <iostream>

int main() {
    namespace radial = fusionui::screens::radial;
    using namespace fusionhud::mwb;
    using namespace fusionui::screens::hud;
    for (int n = 2; n <= 64; ++n) {
        for (int slot = 0; slot < n; ++slot) {
            assert(radial::Step(slot, 1, n) == (slot + 1) % n);
            assert(radial::Step(slot, -1, n) == (slot + n - 1) % n);
            const auto angle = radial::Angle(slot, n);
            const float x = std::cos(angle), y = std::sin(angle);
            assert(radial::Sector(x * 199.5F, y * 199.5F, 147.F, n) == slot);
            assert(radial::Sector(x, y, .35F, n) == slot);
        }
        assert(radial::Sector(0, 0, .35F, n) == -1);
        assert(radial::Step(0, -1, n) == n - 1 && radial::Step(n-1, 1, n) == 0);
    }
    assert(radial::Sector(0, -1, .35F, 4) == 0);
    assert(radial::Sector(1, 0, .35F, 4) == 1);
    assert(radial::Sector(0, 1, .35F, 4) == 2);
    assert(radial::Sector(-1, 0, .35F, 4) == 3);
    using fusionhud::inspect::FireModeKey;
    assert(FireModeKey({}) == "Semi-Automatic");
    assert(FireModeKey({.automatic = true}) == "$Automatic");
    assert(FireModeKey({.automatic = true, .holdToCharge = true, .fullPowerSeconds = 1}) == "Charging");
    assert(FireModeKey({.holdToCharge = true, .fullPowerSeconds = 0}) == "Semi-Automatic");
    Right right{};
    ApplyCounts(right, 30, 31, 1000);
    assert(!right.ammo);
    right.ammo.emplace(30, 999);
    ApplyCounts(right, 30, 30, 1700);
    assert(AmmoLine(right, 3, " / ", " | ") == "030 / 1700");
    right.ammo.emplace(31, 286);
    ApplyCounts(right, 30, 31, 286);
    ApplyCounts(right, 30, 31, 286);
    assert(AmmoLine(right, 3, " / ", " | ") == "030+1 / 286");
    right.leftAmmo.emplace(8, 286);
    assert(AmmoLine(right, 3, " / ", " | ") == "008 | 030+1 / 286");
    right.leftAmmo.emplace(8, 80);
    assert(AmmoLine(right, 3, " / ", " | ") == "008 / 80 | 030+1 / 286");
    Right high{};
    high.ammo.emplace(999, 999);
    ApplyCounts(high, 1000, 1001, 1210);
    assert(AmmoLine(high, 1, "/", "|") == "1000+1/1210");
    std::cout << "PASS: radial geometry 2..64, input, single and dual weapon counters\n";
}
