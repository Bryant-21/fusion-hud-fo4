#pragma once
#include <algorithm>
#include <cstdint>

namespace fusionui::core::hud {
    // [DamageNumbers] sAnimation "bounce": each number is thrown off the hit to one side, rises briefly and falls
    // away under gravity, fading over its last 0.3 s. The side and speeds come from `seed` (the hit's sequence
    // number), so successive hits spread apart. Offsets in stage units (1080p), y down.
    struct BouncePose {
        float dx = 0.0F, dy = 0.0F, alpha = 0.0F;
    };
    inline constexpr float kBounceLife = 1.1F;

    inline BouncePose DamageNumberBounce(float age, std::uint32_t seed) {
        if (!(age >= 0.0F) || age >= kBounceLife) return {};
        std::uint32_t h = seed * 0x9E3779B1U;
        h ^= h >> 15;
        h *= 0x85EBCA77U;
        h ^= h >> 13;
        const auto unit = [h](int shift) { return static_cast<float>((h >> shift) & 0xFFU) / 255.0F; };
        const float vx = ((h & 1U) ? 1.0F : -1.0F) * (220.0F + 130.0F * unit(1));
        const float vy = -(150.0F + 110.0F * unit(9));
        constexpr float kGravity = 760.0F, kFade = 0.3F;
        return {vx * age, vy * age + 0.5F * kGravity * age * age, std::min(1.0F, (kBounceLife - age) / kFade)};
    }
}
