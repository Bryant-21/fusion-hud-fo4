#pragma once
#include <algorithm>
#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <cmath>
#include <optional>
#include <string_view>
#include <utility>

namespace fusionhud::contextual {
    enum class Element : std::uint8_t {
        Health, ActionPoints, Rads, Ammo, Condition, Grenades, Needs, Effects, Magicka, Compass, Crosshair, Quests,
        Experience, HintBar, CarryWeight, kCount
    };
    inline constexpr std::size_t kElements = static_cast<std::size_t>(Element::kCount);
    constexpr std::size_t Index(Element element) { return static_cast<std::size_t>(element); }

    inline constexpr std::array<std::string_view, kElements> kKeys{
        "sHealth", "sActionPoints", "sRads", "sAmmo", "sCondition", "sGrenades", "sNeeds", "sEffects", "sMagicka", "sCompass",
        "sCrosshair", "sQuests", "sExperience", "sHintBar", "sCarryWeight"};

    enum class Mode : std::uint8_t { Always, Contextual, Hidden };
    constexpr Mode DefaultMode(Element element) {
        return element == Element::Compass || element == Element::Crosshair ? Mode::Always : Mode::Contextual;
    }
    inline Mode ParseMode(std::string_view value, Mode fallback) {
        if (value == "always") return Mode::Always;
        if (value == "contextual") return Mode::Contextual;
        if (value == "hidden") return Mode::Hidden;
        return fallback;
    }

    inline constexpr float kDefaultDelay = 4.0F, kDefaultFade = 0.5F;
    struct Settings {
        bool enabled = false;
        std::array<Mode, kElements> modes = [] {
            std::array<Mode, kElements> all{};
            for (std::size_t i = 0; i < kElements; ++i) all[i] = DefaultMode(static_cast<Element>(i));
            return all;
        }();
        float delay = kDefaultDelay;  // seconds an element stays up after the last thing that needed it
        float fade = kDefaultFade;
        // 0..1 of the bar; above 0 the bar ignores every other trigger and shows only while under it (1: any loss).
        float healthBelow = 0, actionPointsBelow = 0;
    };

    // A meter is full when what is missing is under one point, or under 1% of a large pool: regeneration that stalls a
    // hair short of the maximum does not keep the meter up. `lost` is the share radiation took off the maximum.
    inline bool MeterFull(float current, float maximum, float lost = 0) {
        if (!(maximum > 0) || !std::isfinite(current)) return true;
        const float available = maximum * (1 - std::clamp(lost, 0.0F, 1.0F));
        return current >= available - std::max(1.0F, available * 0.01F);
    }

    // Hunger, thirst, hygiene and temperature past this (0..1 of the bar left) stay up; rads past this share of maximum health do too.
    inline constexpr float kNeedWarning = 0.3F, kRadsWarning = 0.25F;

    constexpr std::uint64_t Mix(std::uint64_t seed, std::string_view text) {
        for (const char c : text) seed = (seed ^ static_cast<unsigned char>(c)) * 1099511628211ULL;
        return (seed ^ 0xFF) * 1099511628211ULL;
    }
    inline constexpr std::uint64_t kSeed = 14695981039346656037ULL;

    // A negative number is "not shown".
    struct Sample {
        float hp = -1, ap = -1, rads = -1;
        bool hpFull = true, apFull = true;
        bool weaponDrawn = false;
        std::uint32_t weapon = 0;
        std::optional<std::pair<int, int>> ammo;  // clip / reserve
        float condition = -1;
        std::optional<std::pair<int, int>> leftAmmo;
        float leftCondition = -1;
        int grenades = -1;
        float hunger = -1, thirst = -1, feral = -1, hygiene = -1, temperature = -1;
        int sleep = -1;
        bool tired = false;    // sleep has reached a warning level
        int carried = -1;      // whole carry weight units
        bool heavy = false;    // near or over the carry limit
        float magicka = -1;
        bool magickaFull = true;
        std::uint64_t effects = 0;    // signature of the status-effect cards (icon, sign, stack count)
        std::uint64_t quests = 0;     // signature of the tracked quests and objectives
        std::uint64_t hints = 0;      // signature of the hint bar's hints
        bool experience = false;
        bool crosshairBusy = false;
        bool reloading = false, attacking = false, sprinting = false, inCombat = false;
    };

    struct Wake {
        bool all = false;
        std::bitset<kElements> elements;
        bool operator[](Element element) const { return all || elements[Index(element)]; }
    };

    inline Wake Compare(const Sample& before, const Sample& now) {
        Wake wake;
        const auto set = [&](Element element, bool on) { wake.elements[Index(element)] = wake.elements[Index(element)] || on; };
        // Values quantized to what the bars can show, so float noise is no change.
        const auto step = [](float value, float units) { return value < 0 ? -1L : std::lround(value * units); };
        const bool damaged = before.hp >= 0 && now.hp >= 0 && step(now.hp, 1000) < step(before.hp, 1000);
        const auto spent = [](const auto& was, const auto& is) { return was && is && is->first < was->first; };
        const bool fired = before.weapon == now.weapon && (spent(before.ammo, now.ammo) || spent(before.leftAmmo, now.leftAmmo));
        const bool thrown = before.weapon == now.weapon && before.grenades > 0 && now.grenades >= 0 && now.grenades < before.grenades;
        wake.all = damaged;
        // FO4 sets the gun and melee attack states on its weapon graph's state enter and clears them on the exit, so one
        // whose exit never came stays set with the weapon away (and in the save): they count only while it is drawn.
        if (fired || thrown || (now.weaponDrawn && (now.reloading || now.attacking)) || now.inCombat)
            for (std::size_t i = 0; i < kElements; ++i)
                if (const auto element = static_cast<Element>(i); element != Element::Health && element != Element::Rads) set(element, true);

        const bool hpChanged = step(now.hp, 1000) != step(before.hp, 1000);
        const bool radsChanged = step(now.rads, 1000) != step(before.rads, 1000);
        const bool radsHigh = now.rads >= kRadsWarning;
        // Radiation lives on the health bar in every style, so it brings health with it.
        set(Element::Health, !now.hpFull || hpChanged || radsChanged || radsHigh);
        set(Element::Rads, radsChanged || radsHigh);
        set(Element::ActionPoints, now.sprinting || !now.apFull || step(now.ap, 1000) != step(before.ap, 1000));

        const bool drawn = now.weaponDrawn && (!before.weaponDrawn || before.weapon != now.weapon);
        set(Element::Ammo, now.weaponDrawn && (drawn || before.ammo != now.ammo || before.leftAmmo != now.leftAmmo));
        set(Element::Condition, now.weaponDrawn && (drawn || step(now.condition, 100) != step(before.condition, 100) ||
                                                    step(now.leftCondition, 100) != step(before.leftCondition, 100)));
        set(Element::Grenades, now.weaponDrawn && (drawn || before.grenades != now.grenades));

        const auto low = [](float value) { return value >= 0 && value < kNeedWarning; };
        set(Element::Needs, step(now.hunger, 100) != step(before.hunger, 100) || step(now.thirst, 100) != step(before.thirst, 100) ||
                                step(now.feral, 100) != step(before.feral, 100) || low(now.hunger) || low(now.thirst) ||
                                step(now.hygiene, 100) != step(before.hygiene, 100) || low(now.hygiene) ||
                                step(now.temperature, 100) != step(before.temperature, 100) || low(now.temperature) ||
                                now.sleep != before.sleep || now.tired);
        set(Element::CarryWeight, now.carried >= 0 && (now.carried != before.carried || now.heavy));
        set(Element::Effects, now.effects != before.effects);
        set(Element::Magicka, now.magicka >= 0 && (!now.magickaFull || step(now.magicka, 100) != step(before.magicka, 100)));
        // A new or finished objective also moves the compass's quest markers.
        set(Element::Quests, now.quests != before.quests);
        set(Element::Compass, now.quests != before.quests);
        set(Element::Experience, now.experience);
        set(Element::Crosshair, now.crosshairBusy);
        set(Element::HintBar, now.hints != before.hints);
        return wake;
    }

    inline Wake Compare(const Sample& before, const Sample& now, const Settings& settings) {
        auto wake = Compare(before, now);
        const auto gate = [&](Element element, float below, float value, bool full) {
            if (!(below > 0)) return;
            if (wake.all) {
                wake.elements.set();
                wake.all = false;
            }
            wake.elements[Index(element)] = value >= 0 && (below >= 1 ? !full : value < below);
        };
        gate(Element::Health, settings.healthBelow, now.hp, now.hpFull);
        gate(Element::ActionPoints, settings.actionPointsBelow, now.ap, now.apFull);
        return wake;
    }

    class Visibility {
    public:
        const std::array<float, kElements>& Advance(const Settings& settings, const Wake& wake, float delta) {
            const float step = settings.fade > 0 ? std::max(delta, 0.0F) / settings.fade : 1.0F;
            for (std::size_t i = 0; i < kElements; ++i) {
                const auto element = static_cast<Element>(i);
                switch (settings.enabled || settings.modes[i] == Mode::Hidden ? settings.modes[i] : Mode::Always) {
                case Mode::Always: alpha_[i] = 1; continue;
                case Mode::Hidden: alpha_[i] = 0; continue;
                case Mode::Contextual: break;
                }
                if (wake[element]) up_[i] = settings.delay;
                const bool shown = wake[element] || up_[i] > 0;
                up_[i] = std::max(0.0F, up_[i] - std::max(delta, 0.0F));
                alpha_[i] = std::clamp(alpha_[i] + (shown ? step : -step), 0.0F, 1.0F);
            }
            return alpha_;
        }
        float Alpha(Element element) const { return alpha_[Index(element)]; }

    private:
        std::array<float, kElements> alpha_ = [] {
            std::array<float, kElements> all{};
            all.fill(1);
            return all;
        }();
        std::array<float, kElements> up_{};
    };
}
