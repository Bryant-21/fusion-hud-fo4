#include "inspect/core/Card.h"
#include "fusionui/Abi.h"
#include "core/HintBarMirror.h"
#include "hud/UiText.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <map>
#include <limits>
#include <utility>

namespace fusionhud::inspect {
    namespace {
        std::vector<StarredLine> EffectLines(std::vector<Effect> effects) {
            std::ranges::stable_sort(effects, {}, &Effect::stars);
            std::vector<StarredLine> lines;
            for (const auto& effect : effects) lines.push_back({effect.text, effect.stars});
            return lines;
        }

        // A wrong star is worse than a missing one, so any name collision gets none.
        std::vector<StarredLine> ModLines(const std::vector<std::string>& names, const std::vector<Effect>& effects) {
            std::vector<StarredLine> lines;
            for (const auto& name : names) {
                int stars = 0;
                if (std::ranges::count(effects, name, &Effect::name) == 1 && std::ranges::count(names, name) == 1)
                    stars = std::ranges::find(effects, name, &Effect::name)->stars;
                lines.push_back({name, stars});
            }
            lines.append_range(UnlistedEffects(names, effects));
            return lines;
        }

        std::vector<std::string> TypeLine(const std::vector<std::string>& keywords) {
            const auto has = [&](std::string_view keyword) { return std::ranges::find(keywords, keyword) != keywords.end(); };
            if (has("WeaponTypeMelee1H") || has("WeaponTypeMelee2H"))
                return {"Melee", has("WeaponTypeMelee2H") ? "Two-Handed" : "One-Handed"};
            if (has("WeaponTypeUnarmed")) return {"Unarmed"};
            std::vector<std::string> parts;
            if (has("WeaponTypeExplosive")) parts.emplace_back("Explosive");
            else if (has("WeaponTypeLaser") || has("WeaponTypePlasma") || has("WeaponTypeEnergy")) parts.emplace_back("Energy");
            else if (has("WeaponTypeBallistic")) parts.emplace_back("Ballistic");
            constexpr std::array<std::pair<std::string_view, std::string_view>, 6> classes{{
                {"WeaponTypeHeavyGun", "Big Gun"},
                {"WeaponTypeShotgun", "Shotgun"},
                {"WeaponTypeRifle", "Rifle"},
                {"WeaponTypePistol", "Pistol"},
                {"WeaponTypeBow", "Bow"},
                {"WeaponTypeThrown", "Thrown"},
            }};
            for (const auto& [keyword, word] : classes) {
                if (has(keyword)) {
                    parts.emplace_back(word);
                    break;
                }
            }
            return parts;
        }

        constexpr int kAmmoDamageType = 10;
        constexpr int kBarDisplayType = 1;
        constexpr int kTwoBoxDisplayType = 2;

        std::optional<double> StockNumber(std::string_view text) {
            double value{};
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
            if (error != std::errc{} || end != text.data() + text.size() || !std::isfinite(value)) return std::nullopt;
            return value;
        }

        // IIF draws each box's tag beside its value.
        std::string BoxText(const std::string& tag, const std::string& value) {
            return tag.empty() || value.empty() ? tag + value : tag + " " + value;
        }

        // Declaration order is display order.
        enum class Place : std::size_t {
            kLegendary, kCondition, kLevel, kDamage, kResist, kAmmo, kCapacity, kFireMode, kFireRate,
            kChargeTime, kChargeBonus, kDps, kRange, kAccuracy, kVatsAccuracy, kApCost, kOther, kWeight, kValue, kCount
        };

        constexpr std::string_view kConditionLabel = "$ItemInfo_CND";

        Place PlaceOf(const SourceRow& row) {
            if (row.id == "CND" || row.text == kConditionLabel) return Place::kCondition;
            if (row.text == "$LEVEL") return Place::kLevel;
            if (row.id == "Fire_Mode") return Place::kFireMode;
            if (row.id == "Stats_VATS") return Place::kVatsAccuracy;
            if (row.id == "Stats_APCost") return Place::kApCost;
            if (row.damageType == kAmmoDamageType) return Place::kAmmo;
            if (row.text == "$dmg") return Place::kDamage;
            if (row.text == "$dr") return Place::kResist;
            if (row.text == "$ROF") return Place::kFireRate;
            if (row.id == "DPS" || row.text == "DPS") return Place::kDps;
            if (row.text == "$rng") return Place::kRange;
            if (row.text == "$acc") return Place::kAccuracy;
            if (row.text == "$wt") return Place::kWeight;
            if (row.text == "$val") return Place::kValue;
            return Place::kOther;
        }

        CardRow FromSource(const SourceRow& row) {
            CardRow card{.label = row.text,
                         .value = row.value,
                         .difference = row.difference,
                         .diffRating = row.diffRating,
                         .precision = row.precision,
                         .originalValue = row.originalValue,
                         .showValue = row.showValue,
                         .valueText = row.valueText,
                         .duration = row.duration,
                         .components = row.components,
                         .number = row.number,
                         .icon = row.icon};
            // A condition mod's own row (Native Equipment Condition): a plain percent under FO4's CND label.
            if (row.displayType < 0 && row.text == kConditionLabel && row.number) {
                card.kind = RowKind::kCondition;
                card.fillPct = *row.number / 100.0;
                return card;
            }
            if (row.displayType == kBarDisplayType) {
                card.kind = RowKind::kCondition;
                card.fillPct = row.fillPct;
                return card;
            }
            if (row.displayType == kTwoBoxDisplayType) {
                const auto left = BoxText(row.leftTag, row.leftValue);
                const auto right = BoxText(row.rightTag, row.rightValue);
                if (card.label.empty() && left.empty()) {
                    card.label = row.rightTag;
                    card.value = row.rightValue;
                } else if (card.label.empty()) {
                    card.label = left;
                    card.value = right;
                } else if (card.value.empty()) {
                    card.value = left.empty() || right.empty() ? left + right : left + "  " + right;
                }
            }
            if (card.value.empty()) card.value = row.valueText;
            if (row.damageType == kAmmoDamageType) card.kind = RowKind::kAmmo;
            else if (row.text == "$val") card.kind = RowKind::kValue;
            else if (row.id == "Fire_Mode") card.kind = RowKind::kFireMode;
            return card;
        }

        // Mirrors ItemCard_MultiEntry.IsEntryValid: zero damage types stay hidden unless a comparison difference is shown.
        bool ShowsPart(const SourceRow& row) { return (!row.value.empty() && row.value != "0") || row.difference != 0.0; }

        // Both charge stats show as hundredths: 2.0 s is a Charge Time of 200.
        long ChargeNumber(double value) { return std::lround(value * 100.0); }

        CardRow ChargeRow(std::string_view label, double value, const std::optional<WeaponStats>& compare, double WeaponStats::*field) {
            const long shown = ChargeNumber(value);
            const bool compared = compare && ShowsCharge(*compare);
            return {.label = std::string(label),
                    .value = std::to_string(shown),
                    .difference = compared ? static_cast<double>(shown - ChargeNumber((*compare).*field)) : 0.0,
                    .originalValue = compared ? std::optional<double>{ChargeNumber((*compare).*field)} : std::nullopt};
        }

        std::optional<double> Number(std::string_view text) {
            while (!text.empty() && text.front() == ' ') text.remove_prefix(1);
            double value{};
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
            if (error != std::errc{} || end == text.data()) return std::nullopt;
            return value;
        }

        std::string PerProjectile(double damage) {
            return damage < 10.0 ? std::format("{}", std::round(damage * 10.0) / 10.0) : std::to_string(std::lround(damage));
        }

        std::string Lasting(std::string value, double duration) {
            const long seconds = std::lround(duration);
            if (value.empty() || seconds <= 0) return value;
            if (seconds < 60) return std::format("{} / {}s", value, seconds);
            return seconds % 60 ? std::format("{} / {}m {}s", value, seconds / 60, seconds % 60) : std::format("{} / {}m", value, seconds / 60);
        }

        int Compare(int diffRating) { return std::clamp(diffRating, -3, 3); }

        // Shown once the change reaches the row's last decimal, as the difference of the values the card shows (FO4 cuts
        // them to `precision` decimals; weight is drawn rounded to tenths). Better or worse by the engine's rating, else a
        // lower AP cost or weight is better.
        fusionui::screens::Delta Change(std::string_view label, std::string_view value, std::optional<double> number, double difference,
                                        std::optional<double> original, int precision, int diffRating) {
            const bool weight = label == "$wt";
            precision = weight ? 1 : std::max(precision, 0);
            const double scale = std::pow(10.0, precision);
            if (!(std::abs(difference) * scale >= 1.0)) return {};
            const auto now = number ? number : Number(value);
            if (!now) return {};
            const auto shown = [&](double v) { return weight ? std::round(v * scale) / scale : Number(FormatStockValue(v, precision, false)).value_or(v); };
            const double change = std::round((shown(*now) - shown(original.value_or(*now - difference))) * scale) / scale;
            if (change == 0.0) return {};
            const bool lowerBetter = weight || label == kApCost || label == kChargeTime;
            return {std::format("{}{}", change > 0 ? "+" : "", change), diffRating != 0 ? diffRating > 0 : (change > 0) != lowerBetter};
        }
    }

    std::string FireModeKey(const WeaponStats& weapon) {
        return ShowsCharge(weapon) ? "Charging" : weapon.automatic ? "$Automatic" : "Semi-Automatic";
    }

    bool ShowsCharge(const WeaponStats& weapon) { return weapon.holdToCharge && weapon.fullPowerSeconds > 0.0; }

    void CompareDamage(std::vector<SourceRow>& rows, std::span<const std::pair<int, double>> original) {
        if (original.empty()) return;
        for (auto& row : rows) {
            if (PlaceOf(row) != Place::kDamage || !row.number) continue;
            const auto was = std::ranges::find(original, row.damageType, &std::pair<int, double>::first);
            row.originalValue = was == original.end() ? 0.0 : was->second;
            row.difference = *row.number - *row.originalValue;
            if (row.diffRating * row.difference <= 0.0) row.diffRating = row.difference > 0.0 ? 1 : row.difference < 0.0 ? -1 : 0;
        }
    }

    void ClearComparison(std::vector<SourceRow>& rows) {
        for (auto& row : rows) {
            row.difference = 0.0;
            row.diffRating = 0;
            row.originalValue.reset();
        }
    }

    void KeepLastDescription(std::vector<SourceRow>& rows) {
        auto left = std::ranges::count_if(rows, &SourceRow::description);
        std::erase_if(rows, [&](const SourceRow& row) { return row.description && --left > 0; });
    }

    SustenanceChange SustenanceOf(const Sustenance& item) {
        // The script floors, raises a gain to the stage's least and caps it.
        const auto change = [&](double share) { return static_cast<int>(std::floor(item.price * share)); };
        const auto gain = [](int amount, std::span<const int, 6> least, int stage, int most) {
            return std::clamp(amount, least[static_cast<std::size_t>(std::clamp(stage, 0, 5))], most);
        };
        constexpr std::array leastFood{12, 12, 12, 24, 24, 56}, leastWater{8, 8, 10, 18, 24, 30};
        SustenanceChange out;
        if (item.food) out.food += gain(change(1.0), leastFood, item.hungerStage, 231);
        else if (item.hungers) out.food += change(-0.65);
        if (item.quenches) out.water += gain(change(1.0), leastWater, item.thirstStage, 167);
        else if (item.parches) out.water += change(-0.5);
        if (item.cola) {
            out.food += change(-0.2);
            out.water += gain(change(0.4), leastWater, item.thirstStage, 167);
        }
        return out;
    }

    std::vector<StarredLine> UnlistedEffects(const std::vector<std::string>& names, const std::vector<Effect>& effects) {
        std::vector<StarredLine> lines;
        for (const auto& effect : effects)
            if (effect.stars > 0 && !effect.name.empty() && !std::ranges::contains(names, effect.name)) lines.push_back({effect.name, effect.stars});
        std::ranges::stable_sort(lines, {}, &StarredLine::stars);
        return lines;
    }

    Card BuildCard(const CardInput& input) {
        Card card{.title = input.title,
                  .stars = input.stars,
                  .effects = EffectLines(input.effects),
                  .mods = input.kind == ItemKind::kOther ? std::vector<StarredLine>{} : ModLines(input.modNames, input.effects),
                  .count = std::max(input.count, 1),
                  .setItem = input.setItem,
                  .setActive = input.setActive};
        if (input.kind == ItemKind::kWeapon) card.typeLine = TypeLine(input.keywords);

        std::array<std::vector<CardRow>, static_cast<std::size_t>(Place::kCount)> placed;
        const auto at = [&](Place place) -> std::vector<CardRow>& { return placed[static_cast<std::size_t>(place)]; };
        CardRow damage{.kind = RowKind::kMulti, .label = "$dmg"};
        CardRow resist{.kind = RowKind::kMulti, .label = "$dr"};
        double displayedDamage{};
        double displayedRate{};
        for (const auto& row : input.rows) {
            if (row.description) {
                if (input.kind == ItemKind::kOther && !row.text.empty()) card.effects.push_back({row.text, 0, true});
                continue;
            }
            const Place place = PlaceOf(row);
            if (place == Place::kCondition && input.condition) continue;
            if (place == Place::kDamage || place == Place::kResist) {
                if (ShowsPart(row)) {
                    (place == Place::kDamage ? damage : resist)
                        .parts.push_back({row.value, row.damageType, row.difference, row.diffRating, row.precision, row.originalValue, row.number});
                    if (place == Place::kDamage) displayedDamage += StockNumber(row.value).value_or(0.0);
                }
                continue;
            }
            if (place == Place::kFireRate) displayedRate = StockNumber(row.value).value_or(0.0);
            at(place).push_back(FromSource(row));
            // Weight keeps both decimals; a plain number would lose its trailing zeros.
            if (place == Place::kWeight && row.number) at(place).back().value = std::format("{:.2f}", *row.number);
        }
        if (input.kind == ItemKind::kWeapon && input.weapon) {
            card.projectiles = input.weapon->projectiles;
            // The strongest of each type: an effect often comes again under other conditions.
            std::map<int, std::pair<long, int>> overTime;
            for (const auto& effect : input.weapon->overTime)
                overTime[effect.damageType] = std::max(overTime[effect.damageType], std::pair{std::lround(effect.perSecond * effect.seconds), effect.seconds});
            for (const auto& [type, effect] : overTime)
                if (effect.first > 0) damage.parts.push_back({.value = std::format("{} / {}s", effect.first, effect.second), .damageType = type, .overTime = true});
        }
        if (!damage.parts.empty()) at(Place::kDamage).push_back(std::move(damage));
        if (!resist.parts.empty()) at(Place::kResist).push_back(std::move(resist));
        if (input.kind == ItemKind::kWeapon && at(Place::kDps).empty() && displayedDamage > 0.0 && displayedRate > 0.0)
            at(Place::kDps).push_back({.label = "DPS", .value = std::to_string(std::lround(WeaponDps(displayedDamage, displayedRate, input.fireRateMult)))});

        if (input.stars > 0) at(Place::kLegendary).push_back({.kind = RowKind::kLegendary, .label = "Legendary", .stars = input.stars});
        if (input.condition && std::isfinite(*input.condition))
            at(Place::kCondition).push_back({.kind = RowKind::kCondition, .label = "$ItemInfo_CND",
                                             .fillPct = std::clamp(*input.condition, 0.0, 2.0), .showValue = false});
        if (input.kind == ItemKind::kWeapon && input.weapon) {
            const auto& weapon = *input.weapon;
            if (weapon.usesAmmo) {
                const auto original = input.compareWeapon && input.compareWeapon->usesAmmo ? std::optional<double>{input.compareWeapon->capacity}
                                                                                            : std::nullopt;
                at(Place::kCapacity).push_back({.label = "$CAPACITY", .value = std::to_string(weapon.capacity),
                                                .difference = original ? weapon.capacity - *original : 0.0, .originalValue = original});
                if (at(Place::kFireMode).empty())
                    at(Place::kFireMode).push_back({.kind = RowKind::kFireMode,
                                                    .label = "$ATTACKMODE",
                                                    .value = FireModeKey(weapon)});
            }
            if (ShowsCharge(weapon)) {
                at(Place::kChargeTime).push_back(ChargeRow(kChargeTime, weapon.fullPowerSeconds, input.compareWeapon, &WeaponStats::fullPowerSeconds));
                at(Place::kChargeBonus).push_back(ChargeRow(kChargeBonus, weapon.chargeBonus, input.compareWeapon, &WeaponStats::chargeBonus));
            }
            if (at(Place::kApCost).empty()) {
                const double cost = std::lround(weapon.apCost);
                const auto original = input.compareWeapon ? std::optional<double>{std::lround(input.compareWeapon->apCost)} : std::nullopt;
                at(Place::kApCost).push_back({.label = std::string(kApCost), .value = std::to_string(static_cast<long>(cost)),
                                              .difference = original ? cost - *original : 0.0, .originalValue = original});
            }
        }

        for (auto& rows : placed)
            for (auto& row : rows) card.rows.push_back(std::move(row));
        return card;
    }

    std::string FormatStockValue(double value, int precision, bool percent) {
        // std::format's shortest round-trip form matches ActionScript Number.toString for card values.
        std::string text = std::format("{}", value);
        if (const auto dot = text.find('.'); dot != std::string::npos)
            text.erase(precision > 0 ? std::min(dot + static_cast<std::size_t>(precision) + 1, text.size()) : dot);
        return percent ? text + "%" : text;
    }

    std::uint64_t SourceSignature(std::string_view title, const std::vector<SourceRow>& rows, const std::vector<std::string>& mods) {
        std::uint64_t hash = 14695981039346656037ull;
        const auto add = [&hash](std::string_view bytes) {
            for (const char byte : bytes) hash = (hash ^ static_cast<unsigned char>(byte)) * 1099511628211ull;
            hash = (hash ^ 0x1F) * 1099511628211ull;
        };
        const auto number = [&add](double value) { add(std::string_view(reinterpret_cast<const char*>(&value), sizeof value)); };
        add(title);
        for (const auto& row : rows) {
            for (const auto* text : {&row.text, &row.id, &row.value, &row.valueText, &row.leftTag, &row.leftValue, &row.rightTag, &row.rightValue, &row.icon})
                add(*text);
            for (const double value : {row.difference, static_cast<double>(row.diffRating), static_cast<double>(row.precision),
                                       row.originalValue.value_or(std::numeric_limits<double>::quiet_NaN()), row.fillPct,
                                       static_cast<double>(row.damageType), static_cast<double>(row.displayType),
                                       static_cast<double>(row.showValue), static_cast<double>(row.description), row.duration,
                                       row.number.value_or(std::numeric_limits<double>::quiet_NaN())})
                number(value);
            for (const auto& component : row.components) {
                add(component.text);
                for (const int value : {component.count, component.favorite, static_cast<int>(component.taggedForSearch)}) number(value);
            }
        }
        for (const auto& mod : mods) add(mod);
        return hash;
    }

    std::string_view DamageIcon(int damageType, bool weapon) {
        switch (damageType) {
            case 1: return weapon ? "stat.damage" : "damage.ballistic";
            case 2: return "damage.poison";
            case 3: return "damage.fire";
            case 4: return "damage.energy";
            case 5: return "damage.cold";
            case 6: return "damage.radiation";
            case kBleedDamageType: return "damage.bleed";
            default: return weapon ? "stat.damage" : "";
        }
    }

    std::string StatLabel(std::string_view key, const Translate& translate) {
        // Fallout 4's own Japanese table has these four in English.
        if (key == "$dmg") return fusionhud::i18n::Text("$FusionHUD_CardDamage", "Damage");
        if (key == kFood) return fusionhud::i18n::Text("$FusionHUD_CardFood", "Food");
        if (key == kWater) return fusionhud::i18n::Text("$FusionHUD_CardWater", "Water");
        if (key == "$dr") return fusionhud::i18n::Text("$FusionHUD_DamageResist", "Damage Resist");
        if (key == "$ROF") return fusionhud::i18n::Text("$FusionHUD_CardFireRate", "Fire Rate");
        if (key == "$rng") return fusionhud::i18n::Text("$FusionHUD_CardRange", "Range");
        if (key == "$acc") return fusionhud::i18n::Text("$FusionHUD_CardAccuracy", "Accuracy");
        if (key == "$APCost") return fusionhud::i18n::Text("$FusionHUD_APCost", "AP Cost");
        if (key == "$CAPACITY") return fusionhud::i18n::Text("$FusionHUD_Capacity", "Capacity");
        if (key == "$ATTACKMODE") return fusionhud::i18n::Text("$FusionHUD_FireMode", "Fire Mode");
        if (key == "$wt") return fusionhud::i18n::Text("$wt", "Weight");
        if (key == "Charge Time") return fusionhud::i18n::Text("$FusionHUD_ChargeTime", "Charge Time");
        if (key == "Charge Bonus") return fusionhud::i18n::Text("$FusionHUD_ChargeBonus", "Charge Bonus");
        if (key == "Charging") return fusionhud::i18n::Text("$FusionHUD_Charging", "Charging");
        if (key == "Semi-Automatic") return fusionhud::i18n::Text("$FusionHUD_SemiAutomatic", "Semi-Automatic");
        if (key == "Melee") return fusionhud::i18n::Text("$FusionHUD_Melee", "Melee");
        if (key == "Two-Handed") return fusionhud::i18n::Text("$FusionHUD_TwoHanded", "Two-Handed");
        if (key == "One-Handed") return fusionhud::i18n::Text("$FusionHUD_OneHanded", "One-Handed");
        if (key == "Unarmed") return fusionhud::i18n::Text("$FusionHUD_Unarmed", "Unarmed");
        if (key == "Explosive") return fusionhud::i18n::Text("$FusionHUD_Explosive", "Explosive");
        if (key == "Energy") return fusionhud::i18n::Text("$FusionHUD_Energy", "Energy");
        if (key == "Ballistic") return fusionhud::i18n::Text("$FusionHUD_Ballistic", "Ballistic");
        if (key == "Big Gun") return fusionhud::i18n::Text("$FusionHUD_BigGun", "Big Gun");
        if (key == "Shotgun") return fusionhud::i18n::Text("$FusionHUD_Shotgun", "Shotgun");
        if (key == "Rifle") return fusionhud::i18n::Text("$FusionHUD_Rifle", "Rifle");
        if (key == "Pistol") return fusionhud::i18n::Text("$FusionHUD_Pistol", "Pistol");
        if (key == "Bow") return fusionhud::i18n::Text("$FusionHUD_Bow", "Bow");
        if (key == "Thrown") return fusionhud::i18n::Text("$FusionHUD_Thrown", "Thrown");
        if (!key.starts_with('$')) return std::string(key);
        auto text = translate(key);
        return text == key ? std::string(key.substr(1)) : text;
    }

    void ApplyCard(fusionui::screens::Item& item, const Card& card, const Translate& translate, bool deltas) {
        if (!card.title.empty()) item.name = card.title;
        if (card.stars > 0) item.legendaryStars = card.stars;
        item.effects.clear();
        item.description.clear();
        for (const auto& line : card.effects) {
            // The card shows an item's description inside it, its lines joined by spaces.
            if (line.text.find_first_not_of(" \t\r\n") == std::string::npos) continue;
            if (line.description) item.description += (item.description.empty() ? "" : " ") + line.text;
            else item.effects.push_back({line.text, line.stars});
        }
        item.mods.clear();
        for (const auto& line : card.mods) item.mods.push_back({line.text, line.stars});
        item.typeLine.clear();
        for (const auto& word : card.typeLine) {
            if (!item.typeLine.empty()) item.typeLine += ", ";
            item.typeLine += StatLabel(word, translate);
        }
        item.setItem = card.setItem;
        item.setActive = card.setActive;
        item.stats.clear();
        const auto value = [&](const CardRow& row) {
            const auto& text = row.value.empty() ? row.valueText : row.value;
            return StatLabel(text, translate);
        };
        const auto compare = [&](int diffRating) { return deltas ? 0 : Compare(diffRating); };
        const auto change = [&](std::string_view label, const auto& row) {
            return deltas ? Change(label, row.value, row.number, row.difference, row.originalValue, row.precision, row.diffRating)
                          : fusionui::screens::Delta{};
        };
        for (const auto& row : card.rows) {
            switch (row.kind) {
                case RowKind::kLegendary: break;
                case RowKind::kCondition:
                    if (row.fillPct >= 0.0) item.condition = static_cast<float>(std::clamp(row.fillPct, 0.0, 2.0));
                    // The meter has the label; the mod's number goes under it.
                    if (row.number && !row.value.empty()) item.stats.push_back({.value = row.value, .valueIcon = row.icon});
                    break;
                case RowKind::kValue:
                    if (const auto n = Number(row.value); n && item.value < 0) {
                        item.value = static_cast<int>(*n);
                        item.valueDelta = change(row.label, row);
                    }
                    break;
                case RowKind::kMulti: {
                    const bool weapon = row.label == "$dmg";
                    bool first = true;
                    for (const auto& part : row.parts) {
                        // FO4's damage is the whole shot's, split between its projectiles.
                        const auto total = part.number ? part.number : Number(part.value);
                        const auto shown = weapon && card.projectiles > 1 && !part.overTime && total
                                               ? std::format("{} x {}", PerProjectile(*total / card.projectiles), card.projectiles) : part.value;
                        item.stats.push_back({first ? StatLabel(row.label, translate) : std::string{}, shown, {},
                                              std::string(DamageIcon(part.damageType, weapon)), compare(part.diffRating),
                                              change(row.label, part)});
                        first = false;
                    }
                    break;
                }
                case RowKind::kAmmo:
                    item.stats.push_back({StatLabel(row.label, translate), value(row), "stat.ammo", {}, 0, change(row.label, row)});
                    break;
                default:
                    if (!row.components.empty()) {
                        for (const auto& part : row.components)
                            item.stats.push_back({StatLabel(part.text, translate), std::to_string(part.count), part.taggedForSearch ? "item.tagged" : ""});
                        break;
                    }
                    if (row.label == "$wt") {
                        if (const auto n = Number(row.value)) item.weight = static_cast<float>(*n);
                        item.weightDelta = change(row.label, row);
                        break;
                    }
                    item.stats.push_back({StatLabel(row.label, translate), Lasting(value(row), row.duration), {}, {}, compare(row.diffRating), change(row.label, row)});
                    break;
            }
        }
        std::erase_if(item.stats, [](const auto& stat) {
            return stat.label.find_first_not_of(" \t\r\n") == std::string::npos &&
                   stat.value.find_first_not_of(" \t\r\n") == std::string::npos &&
                   stat.labelIcon.empty() && stat.valueIcon.empty() && !stat.compare && stat.delta.text.empty();
        });
    }

    std::uint32_t PadButton(std::string_view xenon) {
        const auto pad = hintbar::NamedPad(xenon);
        return pad < FUSIONUI_PAD_COUNT ? pad : FUSIONUI_PAD_COUNT;
    }

    std::string HintLabel(std::string_view key, const Translate& translate) {
        if (!key.starts_with('$')) return std::string(key);
        auto text = translate(key);
        return !text.empty() && text != key ? text : std::string(key.substr(1));
    }

    std::vector<StockInspectHint> DefaultInspectHints(bool singleItem, bool featured) {
        std::vector<StockInspectHint> hints;
        for (const auto& button : kInspectHintButtons) {
            if (button.label == "$TAKE" && !featured) continue;
            if ((button.label == "$PREV" || button.label == "$NEXT") && (singleItem || featured)) continue;
            if (button.label == "$EXIT" && featured) continue;
            hints.push_back({std::string(button.label), std::string(button.key), PadButton(button.xenon)});
        }
        return hints;
    }

    std::vector<InspectHintText> MergeInspectHints(const std::vector<StockInspectHint>& stock, const std::vector<InspectHintText>& added,
                                                   const Translate& translate) {
        std::vector<InspectHintText> hints;
        bool placed{};
        for (const auto& hint : stock) {
            InspectHintText shown{.pad = hint.pad, .key = hint.key, .label = HintLabel(hint.text, translate), .enabled = hint.enabled, .id = hint.text};
            const auto sameLabel = [&](const InspectHintText& other) { return other.label == shown.label; };
            if (std::ranges::any_of(added, sameLabel) || std::ranges::any_of(hints, sameLabel)) continue;
            if (shown.pad >= FUSIONUI_PAD_COUNT)
                if (const auto known = std::ranges::find(kInspectHintButtons, hint.text, &InspectHintButton::label); known != kInspectHintButtons.end())
                    shown.pad = PadButton(known->xenon);
            if (hint.text == "$EXIT" && !std::exchange(placed, true)) hints.insert(hints.end(), added.begin(), added.end());
            hints.push_back(std::move(shown));
        }
        if (!placed) hints.insert(hints.end(), added.begin(), added.end());
        return hints;
    }
}
