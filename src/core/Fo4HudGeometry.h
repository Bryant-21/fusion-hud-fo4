#pragma once
// Fallout 4's HUDMenu.swf in the movie's 1280x720 stage units: positions from its display list, behaviour from its AS3
// (MeterBarWidget, StealthMeter, CritMeterStarHolder) and the engine's HUDCompassBase / HUDActiveEffectsDisplay.
#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <string_view>

namespace fusionui::core::hud::fo4 {
    struct Span {
        float x0, x1;
    };

    // Every MeterBar is a 200x6 fill whose MeterBarWidget.redrawUIComponent sets scaleX = Percent; a right-justified
    // bar keeps its right edge.
    inline constexpr float kMeterWidth = 200, kMeterHeight = 6;
    inline Span MeterFill(float x, float percent, bool rightJustified = false) {
        const float width = kMeterWidth * std::clamp(std::isfinite(percent) ? percent : 0.0F, 0.0F, 1.0F);
        return rightJustified ? Span{x + kMeterWidth - width, x + kMeterWidth} : Span{x, x + width};
    }

    // ActionPointMeter.AddSegments: a block is cost * 200 wide less a 2-unit SegmentBorder at both ends.
    inline float ApSegmentCost(double width) {
        return std::isfinite(width) && width >= 0 ? static_cast<float>((width + 4) / kMeterWidth) : 0.0F;
    }

    inline constexpr float kHpX = 96, kApX = 984, kBarY = 652;
    inline constexpr float kEnemyX = 540, kEnemyY = 62;
    // The crit block sits 12 over CritMeter_mc's 596 so a compass marker's distance text (606..621) clears it.
    inline constexpr float kCritX = 560, kCritY = 584;
    inline constexpr float kRadsIconX = 326, kRadsIconY = 638, kRadsIconSize = 44;

    // The compass: CompassBar_mc's 304-unit bracket on y 660; HUDCompassBase::fCompassRadius is (width - 2) / 2.
    // CompassBGHolder_mc (shape 582) has no fill of its own: vanilla shows only a faint dark shadow behind the rule, so
    // it is drawn black at about 0.15 alpha (the 0.34 green-tinted share read as a filled band against the ground).
    inline constexpr float kCompassShadeShare = 0.15F / 0.6F;
    inline constexpr float kCompassX = 640, kCompassY = 660, kCompassRadius = 151, kCompassViewAngle = 50;
    inline float CompassX(float position) { return kCompassX + std::clamp(position, -1.0F, 1.0F) * kCompassRadius; }
    // HUDCompassMarkerBase::UpdateCompassMarkerDisplay for the N/E/S/W markers: linear across the view angle, hidden
    // past it (direction markers never stick to the sides).
    inline std::optional<float> DirectionX(float heading, float bearing) {
        const float delta = std::fmod(bearing - heading + 540.0F, 360.0F) - 180.0F;
        if (!(std::abs(delta) < kCompassViewAngle)) return std::nullopt;
        return kCompassX + delta / kCompassViewAngle * kCompassRadius;
    }

    // CompassMarkerWidget's frames and where each draws its art, AbovePlayer / BelowPlayer chevron and distance text
    enum class Marker { Quest, QuestDoor, PlayerSet, Recon, EnemyTargeted, Enemy, Location };
    inline Marker MarkerOf(std::string_view frame) {
        if (frame == "QuestDoor" || frame == "Door" || frame == "MainQuestDoor") return Marker::QuestDoor;
        if (frame == "PlayerSet") return Marker::PlayerSet;
        if (frame == "Recon") return Marker::Recon;
        if (frame == "EnemyTargeted") return Marker::EnemyTargeted;
        if (frame == "Enemy") return Marker::Enemy;
        if (frame.starts_with("Quest") || frame.starts_with("MainQuest")) return Marker::Quest;
        return Marker::Location;
    }
    struct MarkerLook {
        float chevronAbove, chevronBelow;
        float textTop, textTopBelow;       // Distance_tf's top; NaN: no text
    };
    inline MarkerLook LookOf(Marker marker) {
        constexpr float none = std::numeric_limits<float>::quiet_NaN();
        switch (marker) {
            case Marker::Quest:
            case Marker::PlayerSet: return {-55, -38.9F, -54.1F, -60.9F};
            case Marker::QuestDoor: return {-55, -42, -57.1F, -62.9F};
            case Marker::Recon:
            case Marker::EnemyTargeted: return {-25, -5, none, none};
            case Marker::Enemy: return {-23, -7, none, none};
            case Marker::Location: break;
        }
        return {none, none, none, none};
    }

    // HUDActiveEffectsDisplay's constructor adds its eight clips leftward from the widget's origin (1186, 662): DisplayInfo
    // x = -(i + 1) * CLIP_HEIGHT - i * CLIP_SPACER, y 0, each scaled to CLIP_HEIGHT. So they make a row under the AP
    // bar, the first beside the AP label and the eighth ending on the bar's left end, clear of the ammo count above.
    // Tales' effects past eight wrap to a row below.
    inline constexpr float kEffectsX = 1186, kEffectsY = 662, kEffectSize = 23, kEffectSpacer = 2.66F;
    inline constexpr int kMaxEffects = 8;
    inline float EffectLeft(int index) {
        return kEffectsX - static_cast<float>(index + 1) * kEffectSize - static_cast<float>(index) * kEffectSpacer;
    }
    inline float EffectTop(int row) { return kEffectsY + static_cast<float>(row) * (kEffectSize + kEffectSpacer); }

    // Stock clips the Tales additions keep clear of: AmmoCount_mc's two counts, RadsMeter_mc's "+N" / "RADS" fields and
    // trefoil, LocationText_mc's RegionText and the HP bar with its bracket.
    struct Box {
        float x0, y0, x1, y1;
        bool Overlaps(const Box& other) const { return x0 < other.x1 && other.x0 < x1 && y0 < other.y1 && other.y0 < y1; }
    };
    inline constexpr Box kAmmoBox{1167, 560, 1219, 644.2F}, kRadsTextBox{69, 610, 301.8F, 656.1F}, kRadsIconBox{304, 616, 348, 660};
    inline constexpr Box kLocationBox{61, 578, 447, 608.4F}, kHpBarBox{94, 652, 298, 660};

    // Tales' hunger and thirst (a ghoul's feral meter in their place) sit under the HP bar, as the effects row sits under
    // the AP bar: each a 20-unit icon centred on (x, kNeedsY) and a 43 x 4 meter from x + 15.
    inline constexpr float kNeedsY = 672, kHungerX = 106, kThirstX = 189, kNeedIcon = 20, kNeedMeter = 43, kFeralMeter = 160;
    inline Box NeedBox(float x, float meter = kNeedMeter) {
        return {x - kNeedIcon / 2, kNeedsY - kNeedIcon / 2, x + 15 + meter, kNeedsY + kNeedIcon / 2};
    }

    // StealthMeter.SetStealthMeter: an auto-sized centred text field (2-unit gutters) with each 6.55-wide bracket
    // `gap` off it; the engine passes the detection percent * 0.7, so spread 1 is 70 units.
    inline constexpr float kStealthY = 128, kStealthBracketWidth = 6.55F, kStealthBracketHeight = 32, kStealthMaxGap = 70;
    inline Span StealthBrackets(float textWidth, float spread) {
        const float field = textWidth + 4, gap = std::clamp(spread, 0.0F, 1.0F) * kStealthMaxGap;
        return {kCompassX - field / 2 - gap - kStealthBracketWidth, kCompassX + field / 2 + gap};
    }

    // CritMeterStarHolder: 22 apart from (770, 592), each 15.7 x 14.8.
    inline constexpr float kCritStarX = 770, kCritStarY = 580, kCritStarSpacing = 22;
    inline float CritStarX(int index) { return kCritStarX + static_cast<float>(index) * kCritStarSpacing; }

    // EnemyHealthMeter_mc's centred name field; the legendary star (20 wide) follows its right edge and the skull
    // follows the star.
    inline float EnemyNameRight(float textWidth) { return kCompassX + (textWidth + 4) / 2; }
    inline constexpr float kEnemyStarWidth = 19.9F, kEnemySkullGap = 3.8F;

    // ISHUDGlass's DROPSHADOW pixel shader (shaders011.fxp, DXBC at 0xbe9d8c): five taps of the HUD target at
    // uv - (0.0005, 0.001) + k * (0.0001, 0.0001), k = -2..2, then rgb + 0.02 * sum(rgb), saturate(a + 2.5 * sum(a)).
    // Offsets are fractions of the screen, so the copy sits 0.0005 W right and 0.001 H down.
    inline constexpr float kShadowX = 0.0005F, kShadowY = 0.001F, kShadowStep = 0.0001F, kShadowGain = 2.5F, kShadowTint = 0.1F;
    inline constexpr int kShadowTaps = 5;
    // Five stacked copies (they overlap within a pixel) must reach the shader's saturate(2.5 * 5 * a).
    inline float ShadowTapAlpha(float ink, float opacity) {
        // Alpha 1/255 is the overlay's invisible slot recorder (the Vault Boy slot); shadowed, it showed as a faint box.
        if (ink < 2.0F / 255) return 0;
        const float total = std::clamp(kShadowGain * kShadowTaps * ink, 0.0F, 1.0F) * std::clamp(opacity, 0.0F, 1.0F);
        return 1 - std::pow(1 - total, 1.0F / kShadowTaps);
    }
}
