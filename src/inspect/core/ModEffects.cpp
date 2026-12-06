#include "inspect/core/ModEffects.h"
#include "hud/UiText.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <optional>

namespace fusionhud::inspect {
    namespace {
        using fusionhud::i18n::Text;

        enum class Shown { kNumber, kPair, kAmmo, kText };

        // How a property shows: its name, the sign that makes the number read as the name says, whether less is
        // better. A pair (actor values, damage types) is named by the host.
        struct Stat {
            std::string label;
            double sign = 1.0;
            bool lowerBetter = false;
            Shown shown = Shown::kNumber;
        };

        constexpr std::uint32_t kSet = 0, kMulAdd = 1, kAdd = 2;
        constexpr std::uint32_t kInt = 0, kFloat = 1, kForm = 4, kPair = 6;

        // The named BGSMod::Property::WEAPON ids. Damage at Long Range and Shots to Max Recoil keep their sign: in FO4 more
        // of either is better.
        std::optional<Stat> WeaponStat(std::uint32_t target) {
            switch (target) {
                case 0: return Stat{Text("$FusionHUD_ModWeaponSpeed", "Weapon Speed")};
                case 1: return Stat{Text("$FusionHUD_ModReach", "Reach")};
                // One Range name: FO4's range mods change the minimum and the maximum together.
                case 2: return Stat{Text("$FusionHUD_ModRange", "Range")};
                case 6: return Stat{Text("$FusionHUD_ModLongRangeDamage", "Damage at Long Range")};
                case 7: return Stat{Text("$FusionHUD_ModMeleeDamage", "Melee Damage")};
                case 8: return Stat{Text("$FusionHUD_ModCriticalCharge", "Bonus V.A.T.S. Critical Charge")};
                case 12: return Stat{Text("$FusionHUD_ModAmmoCapacity", "Ammo Capacity")};
                case 28: return Stat{Text("$FusionHUD_ModDamage", "Damage")};
                case 30: return Stat{Text("$FusionHUD_ModWeight", "Weight"), 1.0, true};
                case 34: return Stat{Text("$FusionHUD_ModHipFireAccuracy", "Hip-Fire Accuracy"), -1.0};
                case 39: return Stat{Text("$FusionHUD_ModRecoilForce", "Recoil Force")};
                case 41: return Stat{Text("$FusionHUD_ModRecoil", "Recoil"), 1.0, true};
                case 43: return Stat{Text("$FusionHUD_ModHipRecoil", "Hip Recoil"), 1.0, true};
                case 44: return Stat{Text("$FusionHUD_ModShotsToMaxRecoil", "Shots to Max Recoil")};
                case 47: return Stat{Text("$FusionHUD_ModSightedAccuracy", "Sighted Accuracy"), -1.0};
                case 51: return Stat{Text("$FusionHUD_ModProjectiles", "Projectiles")};
                case 61: return Stat{Text("$FusionHUD_ModAmmo", "Ammo"), 1.0, false, Shown::kAmmo};
                case 66: return Stat{Text("$FusionHUD_ModStability", "Stability")};
                case 67: return Stat{Text("$FusionHUD_ModMagnification", "Magnification"), 1.0, false, Shown::kText};
                case 76: return Stat{Text("$FusionHUD_ModReloadSpeed", "Reload Speed")};
                case 78: return Stat{Text("$FusionHUD_ModVatsAccuracy", "V.A.T.S. Accuracy")};
                case 79: return Stat{Text("$FusionHUD_ModActionPointCost", "Action Point Cost"), 1.0, true};
                case 83: return Stat{Text("$FusionHUD_ModAimSpeed", "Aim Speed"), -1.0};
                case 84: return Stat{Text("$FusionHUD_ModChargeTime", "Seconds to Charge"), 1.0, true};
                case 90: return Stat{Text("$FusionHUD_ModCriticalDamage", "Critical Damage")};
                case 94: return Stat{{}, 1.0, false, Shown::kPair};
                default: return std::nullopt;
            }
        }

        // An armor mod's weight, plus the rating and actor values FO4's armor mods are about.
        std::optional<Stat> ArmorStat(std::uint32_t target) {
            switch (target) {
                case 4: return Stat{Text("$FusionHUD_ModWeight", "Weight"), 1.0, true};
                case 6: return Stat{Text("$FusionHUD_DamageResist", "Damage Resist")};
                case 9:
                case 10: return Stat{{}, 1.0, false, Shown::kPair};
                default: return std::nullopt;
            }
        }

        std::string Signed(double value, bool fraction, bool percent) {
            const double step = fraction && std::abs(value) < 1.0 ? 10.0 : 1.0;
            const double shown = std::round(value * step) / step;
            if (shown == 0.0) return {};
            return std::format("{}{}{}", shown > 0 ? "+" : "", shown, percent ? "%" : "");
        }
    }

    std::vector<fusionui::screens::ModEffect> ModEffects(bool armor, std::span<const ModProperty> properties) {
        std::vector<fusionui::screens::ModEffect> effects;
        for (const auto& property : properties) {
            if (effects.size() == kMaxModEffects) break;
            const auto stat = armor ? ArmorStat(property.target) : WeaponStat(property.target);
            if (!stat) continue;
            fusionui::screens::ModEffect effect;
            if (stat->shown == Shown::kText || stat->shown == Shown::kAmmo) {
                if (property.type != kForm || property.op != kSet) continue;
                if (stat->shown == Shown::kAmmo && property.name.empty()) continue;
                effect.label = stat->shown == Shown::kAmmo ? std::format("{}: {}", stat->label, property.name) : stat->label;
            } else {
                const bool pair = stat->shown == Shown::kPair;
                if (pair ? property.type != kPair || property.name.empty() : property.type != kInt && property.type != kFloat) continue;
                if (property.op != kMulAdd && property.op != kAdd) continue;
                const bool percent = property.op == kMulAdd;
                const double value = property.value * (percent ? 100.0 : 1.0) * stat->sign;
                effect.value = {Signed(value, percent || property.type != kInt, percent), (value > 0) != stat->lowerBetter};
                if (effect.value.text.empty()) continue;
                effect.label = pair ? property.name : stat->label;
            }
            if (std::ranges::any_of(effects, [&](const auto& shown) { return shown.label == effect.label; })) continue;
            effects.push_back(std::move(effect));
        }
        return effects;
    }
}
