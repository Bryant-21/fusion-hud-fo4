#pragma once
// The game's five regions, which it saves itself, then our shapes, which scale skin bones across their length on top of
// the weight triangle. All run -1 to 1, 0 being the character's own body.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <span>

namespace fusionhud::looks::body {
    inline constexpr std::size_t kRegions = 5, kShapes = 10, kSliders = kRegions + kShapes;
    inline constexpr std::size_t kLowerTorso = 3;
    using Shape = std::array<float, kShapes>;
    using Sliders = std::array<float, kSliders>;

    struct ShapeBones {
        float less, more;  // the scale's change at -1 and at 1
        std::span<const char* const> bones;
    };

    namespace detail {
        inline constexpr const char* kBreasts[]{"LBreast_skin", "RBreast_skin"};
        inline constexpr const char* kWaist[]{"Spine1_skin", "Spine1_Rear_skin", "UpperBelly_skin"};
        inline constexpr const char* kBelly[]{"Belly_skin"};
        inline constexpr const char* kHips[]{"Pelvis_skin"};
        inline constexpr const char* kButt[]{"LButtFat_skin", "RButtFat_skin", "Pelvis_Rear_skin"};
        inline constexpr const char* kThighs[]{"LLeg_Thigh_skin", "RLeg_Thigh_skin", "LLeg_Thigh_Low_skin", "RLeg_Thigh_Low_skin", "LLeg_Thigh_Fat_skin", "RLeg_Thigh_Fat_skin"};
        inline constexpr const char* kCalves[]{"LLeg_Calf_skin", "RLeg_Calf_skin", "LLeg_Calf_Low_skin", "RLeg_Calf_Low_skin"};
        inline constexpr const char* kUpperArms[]{"LArm_UpperArm_skin", "RArm_UpperArm_skin", "LArm_UpperFat_skin", "RArm_UpperFat_skin",
                                                  "LArm_UpperTwist1_skin", "RArm_UpperTwist1_skin", "LArm_UpperTwist2_skin", "RArm_UpperTwist2_skin"};
        // Not ForeArm3: the wrist meets the hands, which do not scale.
        inline constexpr const char* kForearms[]{"LArm_ForeArm1_skin", "RArm_ForeArm1_skin", "LArm_ForeArm2_skin", "RArm_ForeArm2_skin"};
        inline constexpr const char* kNeck[]{"Neck_skin", "Neck_Low_skin"};
    }

    inline constexpr std::array<ShapeBones, kShapes> kShapeBones{{{0.2F, 0.35F, detail::kBreasts},
                                                                  {0.15F, 0.2F, detail::kWaist},
                                                                  {0.15F, 0.3F, detail::kBelly},
                                                                  {0.1F, 0.2F, detail::kHips},
                                                                  {0.15F, 0.3F, detail::kButt},
                                                                  {0.15F, 0.2F, detail::kThighs},
                                                                  {0.15F, 0.2F, detail::kCalves},
                                                                  {0.15F, 0.2F, detail::kUpperArms},
                                                                  {0.15F, 0.2F, detail::kForearms},
                                                                  {0.1F, 0.15F, detail::kNeck}}};

    inline float Girth(std::size_t shape, float value) {
        const auto& bones = kShapeBones[shape];
        return 1.0F + value * (value < 0 ? bones.less : bones.more);
    }

    inline float ClampSlider(std::size_t slider, float value) {
        if (!std::isfinite(value)) return 0.0F;
        // The human race shrinks the right buttock ten times as much as the left.
        return std::clamp(value, slider == kLowerTorso ? -0.2F : -1.0F, 1.0F);
    }
}
