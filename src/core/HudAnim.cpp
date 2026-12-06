#include "core/HudAnim.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <span>
#include <utility>

namespace fusionui::core::hud {
    namespace {
        constexpr float kFps = 30.0F;
        // Frame numbers of the "show" label's keys: pop ends at frame 13, fade-out starts after `hold`.
        constexpr float kPopFrames = 12.0F;
        struct NumberTimeline {
            float popScale, fadeStart, end;
        };
        constexpr NumberTimeline kBase{1.388F, 22.0F, 40.0F}, kCrit{1.288F, 24.0F, 50.0F};
    }

    float EaseOut(float t) {
        t = 1.0F - std::clamp(t, 0.0F, 1.0F);
        return 1.0F - t * t * t;
    }

    NumberPose DamageNumberPose(float age, bool crit) {
        const auto& tl = crit ? kCrit : kBase;
        const float frame = age * kFps + 2.0F;  // the clip starts playing at frame 2 ("show")
        if (age < 0.0F || frame >= tl.end) return {1.0F, 0.0F};
        const float pop = std::clamp((frame - 2.0F) / kPopFrames, 0.0F, 1.0F);
        NumberPose pose;
        pose.scale = tl.popScale + (1.0F - tl.popScale) * EaseOut(pop);
        pose.alpha = pop;
        if (frame > tl.fadeStart) pose.alpha = 1.0F - (frame - tl.fadeStart) / (tl.end - tl.fadeStart);
        return pose;
    }

    float DamageNumberLife(bool crit) { return ((crit ? kCrit : kBase).end - 2.0F) / kFps; }

    HitPose HitMarkerPose(float age) {
        struct Key {
            float radius, thick, length, alpha, blur, strength;
            unsigned color;
        };
        // Dash centre radius, width / length against the frame-2 dash, colour transform alpha and the GlowFilter.
        static constexpr Key keys[] = {
            {24.3F, 0.999F, 0.999F, 1.000F, 32.00F, 2.000F, 0xff5f3d}, {26.7F, 0.991F, 0.988F, 1.000F, 30.50F, 1.898F, 0xff5a3a},
            {33.7F, 0.968F, 0.954F, 1.000F, 26.00F, 1.617F, 0xff482e}, {45.5F, 0.929F, 0.897F, 1.000F, 18.50F, 1.148F, 0xff2a1b},
            {62.0F, 0.875F, 0.818F, 1.000F, 8.00F, 0.500F, 0xff0000},  {64.1F, 0.750F, 0.818F, 0.875F, 6.50F, 0.430F, 0xff0000},
            {66.2F, 0.625F, 0.818F, 0.750F, 5.00F, 0.367F, 0xff0000},  {68.3F, 0.499F, 0.818F, 0.625F, 3.50F, 0.309F, 0xff0000},
            {70.4F, 0.374F, 0.818F, 0.500F, 2.00F, 0.250F, 0xff0000},  {72.4F, 0.263F, 0.818F, 0.332F, 1.67F, 0.199F, 0xff0000},
            {74.2F, 0.152F, 0.818F, 0.168F, 1.33F, 0.137F, 0xff0000},  {76.0F, 0.040F, 0.818F, 0.000F, 1.00F, 0.098F, 0xff0000},
        };
        const int last = static_cast<int>(std::size(keys)) - 1;
        const float frame = age * kFps;  // 0 = the "Start" label
        if (age < 0.0F || frame >= static_cast<float>(last)) return {};
        const int i = static_cast<int>(frame);
        const float t = frame - static_cast<float>(i);
        const Key& a = keys[i];
        const Key& b = keys[i + 1];
        const auto lerp = [&](float x, float y) { return x + (y - x) * t; };
        const auto channel = [&](int shift) {
            return static_cast<unsigned>(std::lround(lerp(static_cast<float>((a.color >> shift) & 0xff), static_cast<float>((b.color >> shift) & 0xff))));
        };
        constexpr float kLength = 20.0F, kThickness = 5.5F;
        return {lerp(a.radius, b.radius), kLength * lerp(a.length, b.length), kThickness * lerp(a.thick, b.thick), lerp(a.alpha, b.alpha),
                lerp(a.blur, b.blur), lerp(a.strength, b.strength), channel(16) << 16 | channel(8) << 8 | channel(0)};
    }

    HitMarkerStyle ParseHitMarkerStyle(std::string_view key) {
        if (key == "fo76") return HitMarkerStyle::Fallout76;
        if (key == "fo4") return HitMarkerStyle::Fallout4;
        if (key == "fo3nv") return HitMarkerStyle::PipBoy;
        if (key == "skyrim") return HitMarkerStyle::Skyrim;
        if (key == "starfield") return HitMarkerStyle::Starfield;
        return HitMarkerStyle::Default;
    }

    CrosshairSet ParseCrosshairSet(std::string_view key) {
        if (key == "fo76") return CrosshairSet::Fallout76;
        if (key == "fo4") return CrosshairSet::Fallout4;
        if (key == "fnv") return CrosshairSet::PipBoy;
        if (key == "skyrim") return CrosshairSet::Skyrim;
        if (key == "starfield") return CrosshairSet::Starfield;
        return CrosshairSet::Default;
    }

    std::string_view CrosshairPack(CrosshairSet set, std::string_view stylePack) {
        switch (set) {
        case CrosshairSet::Fallout76: return "fo76";
        case CrosshairSet::Fallout4: return "fo4";
        case CrosshairSet::PipBoy: return "fnv";
        case CrosshairSet::Skyrim: return "skyrim";
        case CrosshairSet::Starfield: return "starfield";
        default: return stylePack;
        }
    }

    std::string_view CrosshairSetFromStateKeys(std::span<const std::string> keys) {
        std::string_view found;
        for (const std::string_view key : keys) {
            if (key.empty()) continue;
            const auto dot = key.find(".crosshair.");
            if (dot == std::string_view::npos) return "auto";
            auto game = key.substr(0, dot);
            // The Pip-Boy 3000 style draws Fallout 3 and New Vegas with one set.
            if (game == "fo3") game = "fnv";
            if (ParseCrosshairSet(game) == CrosshairSet::Default || (!found.empty() && found != game)) return "auto";
            found = game;
        }
        return found.empty() ? "auto" : CrosshairPack(ParseCrosshairSet(found), "auto");
    }

    void HitClock::Hit(double at, bool critical, bool weakSpot) {
        hit_ = at;
        heavy_ = weakSpot;
        if (critical) crit_ = at;
    }

    bool HitClock::Near(const Mark (&marks)[8], std::uint32_t victim, double at) {
        return std::ranges::any_of(marks, [&](const Mark& m) { return m.at >= 0 && m.victim == victim && std::abs(m.at - at) <= kKillWindow; });
    }

    void HitClock::Struck(double at, std::uint32_t victim) {
        if (Near(deaths_, victim, at)) kill_ = std::max(kill_, at);
        strikes_[nextStrike_++ % 8] = {victim, at};
    }

    void HitClock::Death(double at, std::uint32_t victim, bool playerKiller) {
        if (!playerKiller) return;
        if (Near(strikes_, victim, at)) kill_ = std::max(kill_, at);
        deaths_[nextDeath_++ % 8] = {victim, at};
    }

    HitAges HitClock::At(double now, bool kills) const {
        constexpr double kLife = 2.0;
        const auto age = [&](double at) { return at >= 0 && now >= at && now - at < kLife ? static_cast<float>(now - at) : -1.0F; };
        if (!kills) return {age(hit_), -1.0F, age(crit_), heavy_, hit_ >= 0 && crit_ == hit_};
        return {hit_ > kill_ ? age(hit_) : -1.0F, age(kill_), age(crit_), heavy_, hit_ >= 0 && crit_ == hit_};
    }

    namespace {
        float Keyed(std::span<const float> keys, float frame) {
            if (frame <= 0) return keys.front();
            const auto last = static_cast<float>(keys.size() - 1);
            if (frame >= last) return keys.back();
            const auto i = static_cast<std::size_t>(frame);
            return keys[i] + (keys[i + 1] - keys[i]) * (frame - static_cast<float>(i));
        }
    }

    StarfieldHitPose StarfieldHit(float age, bool highDamage) {
        // hudmenu.swf sprite 244 frames 1-13 (Hit_HighDmg's 14-26 repeat them without the echo dashes).
        // The 80-unit ring "criticalHit" is placed with visible = false and no script shows it; the quartered "crit" disc
        // blends additively, which never reaches the screen in Starfield (both confirmed in play), so neither draws.
        static constexpr float kDashRadius[] = {3.0F, 7.9F, 7.9F, 8.0F, 8.2F, 9.2F, 12.4F, 17.8F, 18.4F, 18.7F, 19.2F};
        static constexpr float kDashScale[] = {0.25F, 0.25F, 0.667F, 0.917F, 1.0F, 0.917F, 0.667F, 0.25F};
        static constexpr float kDashAlpha[] = {0, 1, 1, 1, 1, 1, 1, 1, 0.668F, 0.332F, 0};
        static constexpr float kEchoRadius[] = {28.4F, 28.4F, 28.4F, 28.4F, 28.4F, 28.4F, 28.4F, 28.4F, 26.3F};
        static constexpr float kEchoAlpha[] = {0, 0, 0, 0, 0.5F, 1, 1, 0.5F, 0.25F, 0};
        static constexpr float kCrossScale[] = {1, 1, 1.006F, 1.023F, 1.051F, 1.09F, 1.141F, 1.202F, 1.276F, 1.36F};
        static constexpr float kCrossAlpha[] = {0, 1, 0.984F, 0.938F, 0.859F, 0.75F, 0.609F, 0.438F, 0.234F, 0};
        const float frame = age * kFps;
        if (age < 0 || frame >= 10) return {};
        StarfieldHitPose pose{Keyed(kDashRadius, frame), Keyed(kDashScale, frame), Keyed(kDashAlpha, frame),
                              Keyed(kEchoRadius, frame), Keyed(kEchoAlpha, frame), Keyed(kCrossScale, frame), Keyed(kCrossAlpha, frame)};
        if (highDamage) pose.echoAlpha = 0;
        return pose;
    }

    float StarfieldKillAlpha(float age) {
        if (age < 0) return 0;
        return std::clamp((19.0F - age * kFps) / 10.0F, 0.0F, 1.0F);  // 10 frames full, then a linear 10-frame fade
    }

    StarfieldCritPose StarfieldCrit(float age) {
        // CritBanner_43 from its "CriticalHit" label (frame 2): the bar flashes on frames 3-7, then widens 0.757 -> 1.339 and
        // fades by frame 33 on one quadratic ease in-out; the text holds, then drifts right and fades by frame 39.
        static constexpr float kFlash[] = {0, 1, 0, 1, 0.012F, 1};
        static constexpr float kTextAlpha[] = {1, 0.961F, 0.922F, 0.875F, 0.824F, 0.766F, 0.707F, 0.641F, 0.570F,
                                               0.496F, 0.422F, 0.340F, 0.258F, 0.176F, 0.086F, 0};
        static constexpr float kTextX[] = {48.9F, 48.9F, 49.0F, 49.0F, 49.0F, 49.1F, 49.1F, 49.2F, 49.2F, 49.4F, 49.4F, 49.5F, 49.7F,
                                           49.9F, 50.1F, 50.4F, 50.6F, 51.0F, 51.4F, 51.8F, 52.2F, 52.8F, 53.4F, 54.0F, 54.8F,
                                           55.5F, 56.4F, 57.3F, 58.3F, 59.4F, 60.4F, 61.5F, 62.7F, 63.9F, 65.1F, 66.3F};
        const float frame = age * kFps + 2.0F;
        if (age < 0 || frame >= 39) return {};
        StarfieldCritPose pose;
        if (frame < 8) {
            pose.barAlpha = kFlash[std::clamp(static_cast<int>(frame) - 2, 0, 5)];
            pose.barWidth = 0.757F;
        } else {
            const float t = std::min((frame - 7.0F) / 26.0F, 1.0F);
            const float eased = t < 0.5F ? 2 * t * t : 1 - 2 * (1 - t) * (1 - t);
            pose.barAlpha = 1 - eased;
            pose.barWidth = 0.757F + 0.582F * eased;
        }
        pose.textAlpha = frame < 3 ? 0.0F : Keyed(kTextAlpha, frame - 24.0F);
        pose.textX = Keyed(kTextX, frame - 4.0F);
        return pose;
    }

    MarkPose HitMark(float age) {
        if (age < 0 || age >= 0.3F) return {};
        return {EaseOut(age / 0.3F), 1.0F - age / 0.3F};
    }

    MarkPose CritMark(float age) {
        if (age < 0 || age >= 0.45F) return {};
        return {EaseOut(age / 0.08F), Envelope(age, 0.0F, 0.15F, 0.3F)};
    }

    MarkPose KillMark(float age) {
        if (age < 0 || age >= 0.6F) return {};
        return {EaseOut(age / 0.08F), Envelope(age, 0.0F, 0.3F, 0.3F)};
    }

    namespace {
        float ClipHold(const ClipSegments& clip, float show) { return std::max(show, (clip.stop - clip.in) / kFps); }
    }

    float ClipFrame(const ClipSegments& clip, float age, float show) {
        const float hold = ClipHold(clip, show);
        if (age < hold) return std::min(clip.in + std::max(age, 0.0F) * kFps, clip.stop);
        return clip.off + (age - hold) * kFps;
    }

    float ClipLife(const ClipSegments& clip, float show) { return ClipHold(clip, show) + (clip.end - clip.off) / kFps; }

    AreaPose AreaRollPose(bool inside, float age) {
        if (age < 0.0F) return inside ? AreaPose{1.0F, 1.0F, 0.0F} : AreaPose{};
        const float f = age * kFps;
        const auto ramp = [](float x, float from, float to) { return std::clamp((x - from) / (to - from), 0.0F, 1.0F); };
        if (inside) {
            const float frame = 2.0F + f;
            return {EaseOut(ramp(frame, 2, 10)), ramp(frame, 2, 10), frame < 34 ? ramp(frame, 10, 34) : 1.0F - ramp(frame, 34, 49)};
        }
        const float frame = 141.0F + f;
        return {1.0F - ramp(frame, 141, 147), 1.0F - ramp(frame, 141, 146), 0.0F};
    }

    float ExplosivePulse(float age) {
        const float frame = std::fmod(std::max(age, 0.0F) * kFps, 28.0F);
        return 1.0F + 0.461F * std::sin(3.14159265F * frame / 28.0F);
    }

    PulsePose MarkerPulse(float age) {
        if (age < 0.0F) return {};
        const float t = std::fmod(age * kFps, 60.0F) / 60.0F;
        return {0.444F + (1.108F - 0.444F) * t, 1.0F - t};
    }

    float CurrencyLife() { return 67.0F / kFps; }

    CurrencyPose CurrencyFlyoutPose(float age) {
        const float f = age * kFps + 2.0F;  // "rollOn" is frame 2, "rollOut" 59, the end 69
        if (age < 0.0F || f >= 69.0F) return {};
        const auto ramp = [](float x, float a, float b) { return std::clamp((x - a) / (b - a), 0.0F, 1.0F); };
        CurrencyPose pose;
        // Icon keys at frames 2, 3, 4, 5 then settling to 0.963 by frame 10.
        static constexpr float kIconScale[] = {0.189F, 1.039F, 1.192F, 0.895F, 0.904F, 0.996F, 0.975F, 0.95F, 0.963F};
        const int i = std::clamp(static_cast<int>(f) - 2, 0, 8);
        pose.iconScale = kIconScale[i];
        pose.iconAlpha = f < 3.0F ? 0.0F : 1.0F;
        pose.totalAlpha = ramp(f, 5.0F, 10.0F);
        pose.totalDx = -65.0F * (1.0F - EaseOut(ramp(f, 5.0F, 10.0F)));
        pose.changeAlpha = ramp(f, 11.0F, 15.0F) * (1.0F - ramp(f, 46.0F, 50.0F));
        pose.changeDy = f < 46.0F ? -44.0F * (1.0F - EaseOut(ramp(f, 11.0F, 15.0F))) : -41.0F * ramp(f, 46.0F, 50.0F);
        pose.roll = ramp(f, 51.0F, 59.0F);
        const float out = 1.0F - ramp(f, 59.0F, 69.0F);
        pose.iconAlpha *= out;
        pose.totalAlpha *= out;
        return pose;
    }

    float Envelope(float age, float in, float hold, float out) {
        if (age < 0.0F || age > in + hold + out) return 0.0F;
        if (age < in) return in > 0.0F ? age / in : 1.0F;
        if (age <= in + hold) return 1.0F;
        return out > 0.0F ? 1.0F - (age - in - hold) / out : 0.0F;
    }

    namespace {
        struct ClipFrame {
            unsigned short first, count;
        };
        struct ClipRange {
            unsigned short first, count;
        };
#include "core/ReticleClips.inc"
        constexpr int kNone = 0, kDot = 1, kStandard = 2, kActivate = 3, kCommand = 4;
        constexpr float kDefaultTickRadius = kReticleRestRadius, kTickEase = 0.15F;

        ReticlePoly Rect(float x0, float y0, float x1, float y1) {
            return {{{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}, 4};
        }
        // Local shapes of the clip symbols (HUDMenu shapes 1509, 1512/1514, 1519, 1522/1524, 1547).
        int LocalPolys(ReticlePart::Kind kind, ReticlePoly (&out)[8]) {
            switch (kind) {
            case ReticlePart::Dot: out[0] = Rect(-1.75F, -1.75F, 1.75F, 1.75F); return 1;
            case ReticlePart::TickLeft: out[0] = Rect(-17.8F, -1.25F, 0.0F, 1.25F); return 1;
            case ReticlePart::TickRight: out[0] = Rect(0.0F, -1.25F, 17.8F, 1.25F); return 1;
            case ReticlePart::TickUp: out[0] = Rect(-1.25F, -17.8F, 1.25F, 0.0F); return 1;
            case ReticlePart::TickDown: out[0] = Rect(-1.25F, 0.0F, 1.25F, 17.8F); return 1;
            case ReticlePart::Arrow: out[0] = {{{0.0F, 0.0F}, {4.85F, -13.3F}, {-4.85F, -13.3F}, {}}, 3}; return 1;
            case ReticlePart::BarH: out[0] = Rect(-0.75F, -0.5F, 10.75F, 1.0F); return 1;
            case ReticlePart::BarV: out[0] = Rect(-0.5F, -0.75F, 1.0F, 10.75F); return 1;
            case ReticlePart::Brackets: {
                // activateLoop: corner brackets at +-18.15, 11-unit arms, 1.5 thick.
                int n = 0;
                for (const float sx : {-1.0F, 1.0F})
                    for (const float sy : {-1.0F, 1.0F}) {
                        const float x0 = sx * 18.15F, y0 = sy * 18.15F;
                        out[n++] = Rect(std::min(x0, x0 - sx * 11), std::min(y0, y0 - sy * 1.5F), std::max(x0, x0 - sx * 11), std::max(y0, y0 - sy * 1.5F));
                        out[n++] = Rect(std::min(x0, x0 - sx * 1.5F), std::min(y0, y0 - sy * 11), std::max(x0, x0 - sx * 1.5F), std::max(y0, y0 - sy * 11));
                    }
                return n;
            }
            }
            return 0;
        }

        std::span<const ReticlePart> FrameParts(int clipFrame) {
            const auto& f = kReticleFrames[clipFrame];
            return {kReticleParts + f.first, f.count};
        }

        enum Class { kClassDot, kClassTicks, kClassArrow, kClassBrackets, kClasses };
        Class ClassOf(ReticlePart::Kind kind) {
            switch (kind) {
            case ReticlePart::Dot: return kClassDot;
            case ReticlePart::Arrow: return kClassArrow;
            case ReticlePart::BarH: case ReticlePart::BarV: case ReticlePart::Brackets: return kClassBrackets;
            default: return kClassTicks;
            }
        }
        int StateOf(Class cls, int from, int to) {
            switch (cls) {
            case kClassDot: return kDot;
            case kClassArrow: return kCommand;
            case kClassBrackets: return kActivate;
            default: return from == kStandard || to == kStandard || (from != kCommand && to != kCommand) ? kStandard : kCommand;
            }
        }
        float Reach(const ReticlePart& part) {
            ReticlePoly polys[8];
            float reach = 0.0F;
            for (int i = 0, n = ReticlePolys(part, polys); i < n; ++i)
                for (int k = 0; k < polys[i].n; ++k) reach = std::max(reach, std::hypot(polys[i].p[k].x, polys[i].p[k].y));
            return reach;
        }
        // Each class's reach in its own state's loop (ticks: Standard's, not Command's taller ones).
        const std::array<float, kClasses>& RestReach() {
            static const auto rest = [] {
                std::array<float, kClasses> r{};
                for (const int s : {kDot, kStandard, kActivate, kCommand})
                    for (const auto& part : FrameParts(kReticleClips[s][s].first))
                        if (const auto cls = ClassOf(part.kind); StateOf(cls, kStandard, kStandard) == s) r[cls] = std::max(r[cls], Reach(part));
                return r;
            }();
            return rest;
        }
    }

    int ReticlePartState(const ReticlePart& part, int from, int to) { return StateOf(ClassOf(part.kind), from, to); }

    float ReticleOpen(float radius) { return std::isfinite(radius) ? std::max(0.0F, radius - kDefaultTickRadius) : 0.0F; }

    int ReticleSlices(float band, float open, bool vertical, ReticleSlice (&out)[9]) {
        constexpr float reach = 1.0e5F;
        band = std::max(0.0F, band);
        if (!vertical) {
            out[0] = {-reach, -reach, 0, reach, -open, 0};
            out[1] = {0, -reach, reach, reach, open, 0};
            return 2;
        }
        out[0] = {-band, -band, band, band, 0, 0};
        out[1] = {-reach, -band, -band, band, -open, 0};
        out[2] = {band, -band, reach, band, open, 0};
        out[3] = {-band, -reach, band, -band, 0, -open};
        out[4] = {-band, band, band, reach, 0, open};
        out[5] = {-reach, -reach, -band, -band, -open, -open};
        out[6] = {band, -reach, reach, -band, open, -open};
        out[7] = {-reach, band, -band, reach, -open, open};
        out[8] = {band, band, reach, reach, open, open};
        return 9;
    }

    namespace {
        // Weapon crosshairs (ui/tools/draw_weapon_crosshairs.py) by key without its pack, measured on the 100-unit art:
        // the still centre's half width, and whether only the sides open. 0 grows the whole picture (rings, launchers).
        enum class Cut : std::uint8_t { Cross, Sideways, Grow };
        struct WeaponSpread {
            std::string_view pack, kind;
            float band;
            Cut cut = Cut::Cross;
            float floor = 0.0F;  // Sideways: still below this (of 100 units), else 0
        };
        constexpr WeaponSpread kWeaponSpreads[] = {
            // The fo4 and fo76 styles' bars: arms start 9-14 out, the dots inside them. The shotgun's arcs sit wholly
            // off the axes (x, y >= 7.6), so they slide out diagonally; the heavy's ( . ) brackets open sideways; the
            // launcher's arms open over its drop ladder (from y 9.6), which stays. The automatic's burst dots reach 6.9
            // in (a 2.28 radius at 13 out).
            {"fo4", "rifle", 0.07F}, {"fo4", "automatic", 0.06F}, {"fo4", "bow", 0.07F}, {"fo4", "laser", 0.07F, Cut::Sideways},
            {"fo4", "sniper", 0.1F}, {"fo4", "shotgun", 0.05F}, {"fo4", "heavy", 0.05F, Cut::Sideways},
            {"fo4", "launcher", 0.05F, Cut::Sideways, 0.08F},
            {"fo76", "rifle", 0.07F}, {"fo76", "automatic", 0.06F}, {"fo76", "bow", 0.07F}, {"fo76", "laser", 0.07F, Cut::Sideways},
            {"fo76", "sniper", 0.1F}, {"fo76", "shotgun", 0.05F}, {"fo76", "heavy", 0.05F, Cut::Sideways},
            {"fo76", "launcher", 0.05F, Cut::Sideways, 0.08F},
            // Skyrim blades: the drop spikes under the launcher and the laser's diamond stay on the centre line. The
            // shotgun's eight inward blades: the axis ones within |y| 0.9, the diagonal ones past 10. The bow's U crosses
            // every axis, so it grows round the still dot.
            {"skyrim", "rifle", 0.07F}, {"skyrim", "automatic", 0.045F}, {"skyrim", "heavy", 0.06F},
            {"skyrim", "launcher", 0.05F, Cut::Sideways}, {"skyrim", "laser", 0.05F, Cut::Sideways}, {"skyrim", "sniper", 0.04F},
            {"skyrim", "shotgun", 0.05F}, {"skyrim", "bow", 0.03F, Cut::Grow},
            // New Vegas chevrons: the > < pairs open sideways round their dots (the bow's tips end 2.9 out, past its 1.6
            // dot). The four-way rifle, automatic and heavy leave no room for a cut between a chevron's half height and its
            // inner tip (6.5 / 6.93, 5.12 / 4.95, 10.7 / 9.9), so they grow round the aim (none has a dot).
            // The shotgun's six chevrons: the side ones within |y| 4.6, the others past x 7.1. The launcher's pair meets
            // at the aim, so it parts at x 0 over its still ladder (from y 13.8); the laser's four thin chevrons overlap
            // every axis cut, so they grow round the diamond.
            {"fnv", "rifle", 0.05F, Cut::Grow}, {"fnv", "automatic", 0.05F, Cut::Grow}, {"fnv", "heavy", 0.05F, Cut::Grow}, {"fnv", "bow", 0.025F, Cut::Sideways},
            {"fnv", "sniper", 0.1F, Cut::Sideways}, {"fnv", "shotgun", 0.05F}, {"fnv", "launcher", 0.001F, Cut::Sideways, 0.115F},
            {"fnv", "laser", 0.04F, Cut::Grow},
        };
        const WeaponSpread* SpreadOf(std::string_view key) {
            const auto dot = key.find(".crosshair.");
            if (dot == std::string_view::npos) return nullptr;
            const auto pack = key.substr(0, dot), kind = key.substr(dot + 11);
            for (const auto& row : kWeaponSpreads)
                if (row.pack == pack && row.kind == kind) return &row;
            return nullptr;
        }
    }

    std::string WeaponReticleKey(std::string_view kind, std::string_view pack) {
        if (kind.empty()) return "";
        if (pack == "starfield") {
            if (kind == "pistol" || kind == "shotgun" || kind == "laser") return "starfield.crosshair." + std::string(kind);
            if (kind == "melee") return "starfield.crosshair.unarmed";
            return kind == "rifle" || kind == "automatic" || kind == "sniper" || kind == "heavy" ? "starfield.crosshair.rifle" : "";
        }
        if (kind == "pistol" || kind == "melee") return "";
        if (pack == "fo3") pack = "fnv";
        if (pack != "fo4" && pack != "fo76" && pack != "fnv" && pack != "skyrim") return "";
        return std::string(pack) + ".crosshair." + std::string(kind);
    }

    std::string ReticleFixedPart(std::string_view key) {
        return key == "fo4.crosshair.sniper" || key == "fo76.crosshair.sniper" ? std::string(key) + "_ring" : "";
    }

    bool ReticleSpreadsSideways(std::string_view key) {
        const auto* weapon = SpreadOf(key);
        return key == "starfield.crosshair.laser" || (weapon && weapon->cut == Cut::Sideways);
    }

    float ReticleStillFloor(std::string_view key) {
        const auto* weapon = SpreadOf(key);
        return weapon && weapon->cut == Cut::Sideways ? weapon->floor : 0.0F;
    }

    float ReticleStillCentre(std::string_view key) {
        if (key == "starfield.crosshair.shotgun") return 0.1F;
        const auto* weapon = SpreadOf(key);
        return weapon && weapon->cut == Cut::Grow ? weapon->band : 0.0F;
    }

    int ReticleSlicesSideways(float band, float open, ReticleSlice (&out)[9], float floor) {
        constexpr float reach = 1.0e5F;
        band = std::max(0.0F, band);
        const float bottom = floor > 0 ? floor : reach;
        out[0] = {-band, -reach, band, bottom, 0, 0};
        out[1] = {-reach, -reach, -band, bottom, -open, 0};
        out[2] = {band, -reach, reach, bottom, open, 0};
        if (floor <= 0) return 3;
        out[3] = {-reach, floor, reach, reach, 0, 0};
        return 4;
    }

    float ReticleCrossBand(std::string_view key) {
        // Measured from each picture's own frame: Starfield's pistol ring ends at 5 of 80 units, Skyrim's arms
        // start at 4.5 of 60 px, the fo4 and fo76 styles' ticks at 19 of 80.
        if (key == "starfield.crosshair.pistol") return 0.075F;
        // Of 100 units: the rifle's, laser's and tool's centre dots end by 2, their bars/brackets start past 8; the
        // cutter's inner triangle fits in 15 with its top dash and corner ticks outside; the unarmed dot never moves.
        // Only the shotgun's ring grows.
        if (key == "starfield.crosshair.rifle" || key == "starfield.crosshair.laser" || key == "starfield.crosshair.tool")
            return 0.05F;
        if (key == "starfield.crosshair.cutter") return 0.15F;
        if (key == "starfield.crosshair.unarmed") return 0.5F;
        // Skyrim's shape (of 100): arms reach 5.7 off the centre lines and the left one starts 8.4 out; 7.5 cut its fringe.
        if (key == "skyrim.crosshair.standard") return 0.07F;
        if (key == "fo4.crosshair.standard" || key == "fo76.crosshair.standard") return 0.2F;
        if (const auto* weapon = SpreadOf(key); weapon && weapon->cut != Cut::Grow) return weapon->band;
        return 0.0F;
    }

    int ReticlePolys(const ReticlePart& part, ReticlePoly (&out)[8]) {
        const int n = LocalPolys(part.kind, out);
        for (int i = 0; i < n; ++i)
            for (auto& p : out[i].p) p = {part.a * p.x + part.c * p.y + part.tx, part.b * p.x + part.d * p.y + part.ty};
        return n;
    }

    float ReticlePlayer::TickRadius(double now) const {
        const float t = std::clamp(static_cast<float>((now - tickStart_) / kTickEase), 0.0F, 1.0F);
        return tickFrom_ + (tickTo_ - tickFrom_) * t * t;
    }

    void ReticlePlayer::StartNext(int requested, float spread, double now) {
        if (current_ == kStandard && requested == kStandard) {
            ticks_ = true;
            collapsing_ = false;
            tickFrom_ = kDefaultTickRadius;
            tickTo_ = spread;
            tickStart_ = now;
            return;
        }
        ticks_ = false;
        from_ = current_;
        to_ = requested;
        clipStart_ = now;
    }

    ReticleFrame ReticlePlayer::At(int requested, float spread, double now) {
        requested = std::clamp(requested, kNone, kCommand);
        if (clipStart_ < 0 && !ticks_) StartNext(requested, spread, now);
        ReticleFrame frame;
        if (ticks_) {
            const bool settled = now - tickStart_ >= kTickEase;
            if (requested != kStandard) {
                if (!collapsing_) {
                    collapsing_ = true;
                    tickFrom_ = TickRadius(now), tickTo_ = kDefaultTickRadius, tickStart_ = now;
                } else if (settled) {
                    StartNext(requested, spread, now);
                    return At(requested, spread, now);
                }
            } else {
                if (collapsing_) tickFrom_ = TickRadius(now), tickStart_ = now, collapsing_ = false;
                // As FO4's CrosshairBase: the ticks ease open, then follow the engine's radius directly. Restarting the
                // ease on every change crawls under FO4, which sends a new radius every frame while moving.
                tickTo_ = std::max(spread, kDefaultTickRadius);
            }
            frame.radius = TickRadius(now);
            const float r = frame.radius;
            tickParts_[0] = {ReticlePart::TickLeft, 1, 0, 0, 1, -r, 0, 1};
            tickParts_[1] = {ReticlePart::TickUp, 1, 0, 0, 1, 0, -r, 1};
            tickParts_[2] = {ReticlePart::TickRight, 1, 0, 0, 1, r, 0, 1};
            tickParts_[3] = {ReticlePart::TickDown, 1, 0, 0, 1, 0, r, 1};
            frame.parts = tickParts_;
            frame.layers[0] = {kStandard, 1.0F, 1.0F};
            frame.from = frame.to = kStandard;
            return frame;
        } else {
            const auto& clip = kReticleClips[from_][to_];
            const auto index = static_cast<int>((now - clipStart_) * kFps);
            if (index >= clip.count) {
                current_ = to_;
                StartNext(requested, spread, now);
                return At(requested, spread, now);
            }
            frame.parts = FrameParts(clip.first + std::max(index, 0));
        }
        const int from = from_, to = to_;
        frame.from = from, frame.to = to;
        std::array<float, kClasses> reach{}, alpha{};
        std::array<bool, kClasses> seen{};
        for (const auto& part : frame.parts) {
            const auto cls = ClassOf(part.kind);
            seen[cls] = true;
            reach[cls] = std::max(reach[cls], Reach(part));
            alpha[cls] = std::max(alpha[cls], part.alpha);
        }
        const auto& rest = RestReach();
        for (int slot = 0; slot < 2 && (slot == 0 || to != from); ++slot) {
            const int state = slot == 0 ? from : to;
            float grow = 0.0F, a = 0.0F;
            int classes = 0;
            for (int cls = 0; cls < kClasses; ++cls) {
                if (!seen[cls] || StateOf(static_cast<Class>(cls), from, to) != state) continue;
                grow += rest[cls] > 0 ? reach[cls] / rest[cls] : 1.0F;
                a = std::max(a, alpha[cls]);
                ++classes;
            }
            if (classes) frame.layers[slot] = {state, grow / static_cast<float>(classes), a};
        }
        return frame;
    }
}
