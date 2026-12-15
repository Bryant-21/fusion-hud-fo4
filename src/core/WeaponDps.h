#pragma once

namespace fusionhud {
    // The card's Fire Rate is shots per second times the game setting fDispRoFMult, 10 unless a plugin changes it.
    inline constexpr double kFireRateMult = 10.0;
    inline double WeaponDps(double damage, double fireRate, double fireRateMult) { return damage * fireRate / fireRateMult; }
}
