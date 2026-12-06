#pragma once
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace fusionui::core::hud {
    // DamageNumber_536 / DamageNumberCrit_534: it never moves (the engine moves the anchor).
    struct NumberPose {
        float scale = 1.0F;
        float alpha = 0.0F;
    };
    NumberPose DamageNumberPose(float age, bool crit);
    float DamageNumberLife(bool crit);

    // HitIndicator_260, keyed per frame from the movie. "Start" (frames 2-13): four diagonal dashes fly out
    // from the reticle (centre 24 -> 62 units by frame 6), then slide on to 76 while they thin and fade; each
    // carries a GlowFilter cooling from #ff5f3d blur 32 strength 2 to #ff0000 blur 1. The dash centres stay
    // on the diagonals: the 25 -> 45 degree drift of the clip's registration points is the dash bitmap's
    // offset, not a turn. (The shielded and reflected labels are not drawn: FO4 never reports such hits.)
    struct HitPose {
        float radius = 0.0F, length = 0.0F, thickness = 0.0F, alpha = 0.0F;
        float glowBlur = 0.0F, glowStrength = 0.0F;
        unsigned glowColor = 0;
    };
    HitPose HitMarkerPose(float age);

    enum class HitMarkerStyle { Default, Fallout76, Fallout4, PipBoy, Skyrim, Starfield };
    HitMarkerStyle ParseHitMarkerStyle(std::string_view key);

    // [Crosshair] sStyle: whose crosshairs draw; Default follows the HUD style.
    enum class CrosshairSet { Default, Fallout76, Fallout4, PipBoy, Skyrim, Starfield };
    CrosshairSet ParseCrosshairSet(std::string_view key);
    // The art pack the crosshair draws from: the set's, else `stylePack`, the HUD style's ("" for Modern).
    std::string_view CrosshairPack(CrosshairSet set, std::string_view stylePack);
    // 1.2.0's per-state crosshair keys ([Crosshair] sGun, sDot, sActivate, sCommand) as an sStyle value: the game every
    // named built-in crosshair comes from, else "auto" (none named, custom art or games mixed).
    std::string_view CrosshairSetFromStateKeys(std::span<const std::string> keys);

    struct HitAges {
        float hit = -1.0F, kill = -1.0F, crit = -1.0F;  // seconds; < 0 none
        bool heavy = false, critical = false;           // the hit struck a weak spot (Starfield's Hit_HighDmg) / was a critical
    };
    class HitClock {
    public:
        static constexpr double kKillWindow = 0.3;
        void Hit(double at, bool critical, bool weakSpot);
        // Every player hit on `victim` (a ref's form id), dead or alive, and every death. Either may arrive first: a
        // death counts as a kill only when the player is its killer and a player hit on that victim lies within kKillWindow.
        void Struck(double at, std::uint32_t victim);
        void Death(double at, std::uint32_t victim, bool playerKiller);
        // A hit stamped no later than a kill is the killing blow: the kill marker replaces it. Without `kills` (bKillMarker off)
        // there is no kill marker and the killing blow shows as a hit.
        HitAges At(double now, bool kills = true) const;

    private:
        struct Mark {
            std::uint32_t victim = 0;
            double at = -1.0;
        };
        static bool Near(const Mark (&marks)[8], std::uint32_t victim, double at);
        double hit_ = -1.0, kill_ = -1.0, crit_ = -1.0;
        bool heavy_ = false;
        Mark strikes_[8]{}, deaths_[8]{};
        unsigned nextStrike_ = 0, nextDeath_ = 0;
    };

    // Starfield's HitIndicator_mc ("Hit_Standard", or "Hit_HighDmg" without the outer dashes).
    struct StarfieldHitPose {
        float dashRadius = 0, dashScale = 0, dashAlpha = 0;  // T dashes: base distance, length scale (1 = 12-unit stem), alpha
        float echoRadius = 0, echoAlpha = 0;                 // outer dashes at a quarter length
        float crossScale = 0, crossAlpha = 0;
    };
    StarfieldHitPose StarfieldHit(float age, bool highDamage);
    float StarfieldKillAlpha(float age);  // KillIndicator_mc's X
    struct StarfieldCritPose {
        float barAlpha = 0, barWidth = 0, textAlpha = 0, textX = 0;  // stage units; the bar starts at x 44.8
    };
    StarfieldCritPose StarfieldCrit(float age);

    struct MarkPose {
        float travel = 0, alpha = 0;
    };
    MarkPose HitMark(float age);   // 0.3 s: eases out while it fades
    MarkPose CritMark(float age);  // 0.45 s: snaps in 0.08 s, holds, fades
    MarkPose KillMark(float age);  // 0.6 s: snaps in 0.08 s, holds 0.3 s, fades

    // A Flash announce clip driven the way HUDAnnounceEventWidget drives it: play the roll-on label to the
    // frame that stops it, hold until the show timer (at least `show` seconds, never shorter than the roll-on)
    // runs out, then play the roll-off label to `end`. Frames at 30 fps.
    struct ClipSegments {
        float in, stop, off, end;  // roll-on label, its stop frame, roll-off label, last frame
    };
    float ClipFrame(const ClipSegments& clip, float age, float show);
    float ClipLife(const ClipSegments& clip, float show);

    // AreaQuest_CompassWithinRect(PA): "rollOn" (frames 2-49) widens the glow out from the centre over frames 2-10
    // while the text fades in, then a gold flash rises (10-34) and fades (34-49); "loop" (50-140) holds;
    // "rollOut" (141-147) fades the text over 141-146 and pulls the glow back in. `age` is seconds since
    // `inside` last changed; < 0 means it changed long ago (fully on or off).
    struct AreaPose {
        float sweep = 0.0F, text = 0.0F, flash = 0.0F;
    };
    AreaPose AreaRollPose(bool inside, float age);

    // ExplosiveIndicator: the warning pulses every 28 frames, peaking at scale 1.461 on frame 14.
    float ExplosivePulse(float age);

    // Active quest marker pulse (60 frames, looping): an additive square grows 0.444 -> 1.108 and fades 1 -> 0.
    struct PulsePose {
        float scale = 0.0F, alpha = 0.0F;
    };
    PulsePose MarkerPulse(float age);

    // HUDCurrencyUpdatesWidget (frames 2..69).
    struct CurrencyPose {
        float iconScale = 1.0F, iconAlpha = 0.0F;
        float totalAlpha = 0.0F, totalDx = 0.0F;
        float changeAlpha = 0.0F, changeDy = 0.0F;
        float roll = 0.0F;  // 0 = old total, 1 = new total
    };
    CurrencyPose CurrencyFlyoutPose(float age);
    float CurrencyLife();

    float Envelope(float age, float in, float hold, float out);

    float EaseOut(float t);

    // The crosshair, played frame for frame from the baked CrosshairClips_mc "<From>_<To>" clips
    // (core/ReticleClips.inc, tools/gen_reticle_clips.py). A state change plays its transition clip to the end
    // (requests made meanwhile wait), then that state's loop. In Standard the four ticks follow the spread over 0.15 s
    // (Quadratic.easeIn); leaving Standard they first close back to the 19-unit default radius. States are
    // screens::Reticle's order: None, Dot, Standard, Activate, Command.
    struct ReticlePart {
        enum Kind : unsigned char { Dot, TickLeft, TickUp, TickRight, TickDown, Arrow, BarH, BarV, Brackets } kind;
        float a, b, c, d, tx, ty;  // Flash matrix (1080p stage units about the reticle centre): x' = a x + c y + tx
        float alpha;
    };
    struct ReticlePoint {
        float x = 0.0F, y = 0.0F;
    };
    struct ReticlePoly {
        ReticlePoint p[4];
        int n = 4;
    };
    int ReticlePolys(const ReticlePart& part, ReticlePoly (&out)[8]);

    struct ReticleLayer {
        int state = -1;
        float grow = 1.0F, alpha = 0.0F;
    };
    inline constexpr float kReticleRestRadius = 19.0F;  // CrosshairBase's resting tick radius, stage units
    struct ReticleFrame {
        std::span<const ReticlePart> parts;
        float radius = 19.0F;
        ReticleLayer layers[2];
        int from = 0, to = 0;  // the clip playing (equal in a loop)
    };
    // The state whose picture a part of a from -> to clip belongs to (ticks are Standard's unless only Command is involved).
    int ReticlePartState(const ReticlePart& part, int from, int to);

    float ReticleOpen(float radius);
    // Clip rects about the picture's centre: |x|, |y| < band stays still; without `vertical` the picture splits at
    // x = 0 (FNV's > < halves).
    struct ReticleSlice {
        float x0, y0, x1, y1, dx, dy;
    };
    int ReticleSlices(float band, float open, bool vertical, ReticleSlice (&out)[9]);
    // 0 = not cross art: such pictures grow with the spread instead.
    float ReticleCrossBand(std::string_view key);
    // The laser's tall brackets are one shape, so they spread sideways only.
    bool ReticleSpreadsSideways(std::string_view key);
    // `floor` > 0 (picture units below the centre) keeps everything under it still (a launcher's drop ladder).
    int ReticleSlicesSideways(float band, float open, ReticleSlice (&out)[9], float floor = 0.0F);
    float ReticleStillFloor(std::string_view key);
    // Rings of chevrons and a bow's U have no cut that keeps pieces whole: the centre square stays its rest size.
    float ReticleStillCentre(std::string_view key);
    // Empty keeps the style's own: pistols, melee and kinds a pack has no art for.
    std::string WeaponReticleKey(std::string_view kind, std::string_view pack);
    std::string ReticleFixedPart(std::string_view key);
    class ReticlePlayer {
    public:
        // The returned parts stay valid until the next call.
        ReticleFrame At(int requested, float spread, double now);

    private:
        void StartNext(int requested, float spread, double now);
        float TickRadius(double now) const;
        int current_ = 0, from_ = 0, to_ = 0;
        double clipStart_ = -1.0;
        bool ticks_ = false, collapsing_ = false;
        float tickFrom_ = 19.0F, tickTo_ = 19.0F;
        double tickStart_ = -1.0;
        ReticlePart tickParts_[4]{};
    };
}
