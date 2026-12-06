#pragma once
// challengeflyout.swf, RegularChallengeCompleteFlyout, 30 fps: rollOn from frame 2, the AnimComplete script on frame 102
// jumps to rollOff (127), frame 149 ends it. Tracks are the clip's keyframes, relative to each element's rest position.
#include <cstdint>
#include <span>

namespace fusionui::fo76::hud::challenge {
    struct Key {
        float frame, value;
    };

    inline constexpr float kFps = 30.0F;
    inline constexpr float kLife = (100.0F + 22.0F) / kFps;  // frames 2..101, then 127..148

    constexpr float Frame(float age) {
        const float frame = 2.0F + age * kFps;
        return frame < 102.0F ? frame : frame + 25.0F;
    }

    constexpr float At(std::span<const Key> keys, float frame) {
        if (frame <= keys.front().frame) return keys.front().value;
        for (std::size_t i = 1; i < keys.size(); ++i)
            if (frame < keys[i].frame) {
                const auto& a = keys[i - 1];
                const auto& b = keys[i];
                return a.value + (b.value - a.value) * (frame - a.frame) / (b.frame - a.frame);
            }
        return keys.back().value;
    }

    inline constexpr Key kBladeDx[] = {{2, -476.4F}, {9, -50.0F}, {12, -10.0F}, {17, 0}, {101, 0}, {127, 0.1F}, {128, 0.7F},
                                       {129, 2.4F},  {130, 5.7F}, {131, 11.0F}, {137, -652.5F}};
    inline constexpr Key kBladeAlpha[] = {{131, 0.8F}, {137, 0}};
    inline constexpr Key kHeaderDx[] = {{8, -50.0F}, {17, 0}};
    inline constexpr Key kHeaderAlpha[] = {{8, 0}, {17, 1}, {127, 1}, {131, 0}};
    inline constexpr Key kTextDy[] = {{18, 4.0F}, {27, 0}};
    inline constexpr Key kTextAlpha[] = {{18, 0}, {27, 1}, {127, 1}, {131, 0}};
    inline constexpr Key kIconScale[] = {{8, 1},       {9, 1.045F},  {10, 1.083F}, {11, 1.115F}, {12, 1.142F}, {13, 1.162F}, {14, 1.176F},
                                         {15, 1.185F}, {16, 1.188F}, {17, 1.176F}, {18, 1.142F}, {19, 1.083F}, {20, 1}};
    inline constexpr Key kIconAlpha[] = {{8, 0},      {9, 0.231F}, {10, 0.435F}, {11, 0.608F}, {12, 0.749F}, {13, 0.859F},
                                         {14, 0.937F}, {15, 0.984F}, {16, 1},      {134, 1},      {138, 0}};
    inline constexpr Key kCountScale[] = {{86, 1}, {90, 1.186F}, {94, 0.905F}, {97, 1}};
    inline constexpr Key kCountAlpha[] = {{85, 0}, {86, 1}, {126, 1}, {127, 0}};

    // AS3 PlayMenuSound frames (AtomB: Atom_mc frame 64, played from parent frame 23).
    struct Cue {
        float frame;
        const char* fo76;
        std::uint32_t fo76Id;  // SNDR in SeventySix.esm
        const char* fo4;
        bool needsCount;
    };
    inline constexpr Cue kCues[] = {{2, "UIMenuPromptChallengesBladeOpen", 0x4302AE, "UIQuestUpdate", false},
                                    {85, "UIMenuPromptChallengesAtomB", 0x4302B0, "UIExperienceUp", true},
                                    {127, "UIMenuPromptChallengesBladeClose", 0x4302AD, "UIMapRolloverFlyout", false}};

    // before < 0 is a flyout just started.
    template <class Play>
    void Cues(float before, float age, bool count, Play&& play) {
        const float from = before < 0 ? -1.0F : Frame(before), to = Frame(age);
        if (age > kLife) return;
        for (const auto& cue : kCues)
            if (from < cue.frame && cue.frame <= to && (count || !cue.needsCount)) play(cue);
    }
}
