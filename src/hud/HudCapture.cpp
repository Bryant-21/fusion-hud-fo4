#include "pch.h"
#include "hud/HudCapture.h"
#include "hud/HudRules.h"
#include "core/Fo4HudGeometry.h"
#include "core/HintBarMirror.h"
#include "lists/Parts.h"
#include "lockterm/Stock.h"
#include "messagebox/core/MessageBox.h"

#include <algorithm>
#include <format>
#include <limits>
#include <mutex>
#include <unordered_map>

namespace fusionhud::hudcapture {
namespace {
using Value = Scaleform::GFx::Value;

double Number(const Value& object, const char* name, double fallback = 0)
{
    Value value;
    if (object.GetMember(name, &value)) {
        if (value.IsNumber()) return value.GetNumber();
        if (value.IsInt()) return value.GetInt();
        if (value.IsUInt()) return value.GetUInt();
    }
    return fallback;
}

bool Boolean(const Value& object, const char* name)
{
    Value value;
    return object.GetMember(name, &value) && value.IsBoolean() && value.GetBoolean();
}

std::string String(const Value& object, const char* name)
{
    Value value;
    const char* text = object.GetMember(name, &value) && value.IsString() ? value.GetString() : nullptr;
    return text ? text : "";
}

bool Member(const Value& parent, const char* name, Value& child)
{
    return parent.IsDisplayObject() && parent.GetMember(name, &child) && child.IsDisplayObject();
}

bool ChildAt(Value& parent, std::uint32_t index, Value& child)
{
    const Value at{index};
    return parent.Invoke("getChildAt", &child, &at, 1) && child.IsDisplayObject();
}

bool Named(Value& parent, const char* name, Value& child)
{
    const Value key{name};
    return parent.Invoke("getChildByName", &child, &key, 1) && child.IsDisplayObject();
}

std::uint32_t Children(const Value& clip) { return static_cast<std::uint32_t>(Number(clip, "numChildren")); }

bool Shown(const Value& clip)
{
    double alpha = 1;
    Value node = clip;
    for (int depth = 0; depth < 32 && node.IsDisplayObject(); ++depth) {
        if (!Boolean(node, "visible")) return false;
        alpha *= Number(node, "alpha", 1);
        Value parent;
        if (!node.GetMember("parent", &parent)) break;
        node = parent;
    }
    return alpha > 0;
}

float Fade(const Value& clip, int nodes)
{
    float alpha = 1;
    Value node = clip;
    for (int depth = 0; depth < nodes && node.IsDisplayObject(); ++depth) {
        if (!Boolean(node, "visible")) return 0;
        alpha *= static_cast<float>(Number(node, "alpha", 1));
        Value parent;
        if (!node.GetMember("parent", &parent)) break;
        node = parent;
    }
    return std::max(alpha, 0.0F);
}

std::string Text(const Value& parent, const char* field)
{
    Value text;
    return Member(parent, field, text) ? String(text, "text") : std::string{};
}

// Only fields that change when SetCompassMarkerData restamps the clip, or slowly with distance; label, position and
// distance stay per frame.
void Details(Value& marker, Marker& row)
{
    row.mapSymbol = String(marker, "B21MapSymbol");
    row.locationName = String(marker, "B21LocationName");
    row.relativeHeight = static_cast<int>(Number(marker, "B21Height", 0));
    row.questText = String(marker, "B21QuestText");
    row.questCount = static_cast<int>(Number(marker, "B21QuestCount", 0));
    row.mainQuest = row.label.starts_with("Quest") && Boolean(marker, "B21MainQuest");
    row.pet = row.label.starts_with("Enemy") && Boolean(marker, "B21Pet");
    if (row.label.starts_with("Enemy") && row.distance >= 0) {
        row.actorName = String(marker, "B21Name");
        row.actorLevel = static_cast<int>(Number(marker, "B21Level", -1));
    }
    // HUDCompassMarker::SetCompassMarkerData steps MarkerIcon_mc to HUDMarkerData::GetMinorFrame: above or below
    // the player past fQuestMarkerZDiffThreshold, level for far quests and in power armor.
    if (Value icon; row.label != "Location" && Member(marker, "MarkerIcon_mc", icon)) {
        const auto frame = String(icon, "currentLabel");
        row.height = frame == "AbovePlayer" ? 1 : frame == "BelowPlayer" ? -1 : 0;
    }
    // FO4 attaches a Location's icon at runtime; its Discovered/Undiscovered frame is the child's.
    row.undiscovered = Boolean(marker, "B21Undiscovered");
    if (row.label == "Location")
        for (std::uint32_t j = 0, icons = Children(marker); j < icons; ++j) {
            Value icon;
            if (!ChildAt(marker, j, icon)) continue;
            const auto frame = String(icon, "currentLabel");
            if (frame != "Discovered" && frame != "Undiscovered") continue;
            row.undiscovered = row.undiscovered || frame == "Undiscovered";
            // HUDCompassMarker::SetCompassMarkerData scales this icon to CalculateLocationMarkerScale and fades
            // it to CalculateLocationMarkerAlpha, both by distance.
            row.iconHeight = Number(icon, "height", -1);
            row.iconAlpha = Number(icon, "alpha", 1);
            break;
        }
}

// HUD advance thread only. A marker's full read costs ~15 Scaleform lookups per frame, hundreds with a city's markers,
// so one past `reach` is skipped: markers::ReachPastView leaves those behind the player shown too.
void Markers(Value& holder, std::vector<Marker>& markers, std::uint64_t frame, double reach)
{
    constexpr std::uint64_t kDetailFrames = 6;
    struct Cached {
        Marker row;
        std::uint64_t read{};
        std::uint64_t seen{};
    };
    // Keyed by an id stamped on each clip: clips are recycled with the "name" MarkerHooks gave them (B21:Ally,
    // B21:QuestDoor...), so several shared one entry and swapped location icons.
    static std::unordered_map<double, Cached> cache;
    static double clips{};
    for (std::uint32_t i = 0, count = Children(holder); i < count; ++i) {
        Value marker;
        if (!ChildAt(holder, i, marker) || !Boolean(marker, "visible") || Number(marker, "alpha", 1) <= 0) continue;
        const double x = Number(marker, "x");
        if (std::abs(x) > reach) continue;
        Marker row{String(marker, "currentLabel"), String(marker, "name"), x};
        row.distance = Number(marker, "B21Distance", -1);
        auto id = Number(marker, "B21Clip", 0);
        if (id == 0 && !marker.SetMember("B21Clip", Value{id = ++clips})) id = 0;
        auto* cached = id == 0 ? nullptr : &cache[id];
        // A recycled clip changes label or symbol: its cached details belong to the marker it showed before.
        if (!cached || !cached->read || cached->row.label != row.label || frame - cached->read >= kDetailFrames ||
            String(marker, "B21MapSymbol") != cached->row.mapSymbol) {
            Details(marker, row);
            if (cached) *cached = {row, frame};
        } else {
            const auto position = row.x;
            const auto distance = row.distance;
            auto name = std::move(row.name);
            row = cached->row;
            row.name = std::move(name);
            row.x = position;
            row.distance = distance;
        }
        if (cached) cached->seen = frame;
        markers.push_back(std::move(row));
    }
    if (frame % 600 == 0) std::erase_if(cache, [frame](const auto& entry) { return frame - entry.second.seen > 600; });
}

std::vector<Hint> Hints(Value& bar)
{
    std::vector<Hint> hints;
    for (std::uint32_t i = 0, holders = Children(bar); i < holders; ++i) {
        Value holder;
        if (!ChildAt(bar, i, holder)) continue;
        for (std::uint32_t j = 0, count = Children(holder); j < count; ++j) {
            Value hint, label, icon, anim, glyph;
            if (!ChildAt(holder, j, hint) || !Boolean(hint, "visible") || !Boolean(hint, "ButtonVisible") || !Named(hint, "textField_tf", label) ||
                !Named(hint, "IconHolderInstance", icon) || !Named(icon, "IconAnimInstance", anim) || !Named(anim, "Icon_tf", glyph)) continue;
            // On a pad Icon_tf holds the $Controller_buttons font letter ("C" is X); BSButtonHint's getters tell it from a key.
            const hintbar::StockHint stock{.text = String(hint, "ButtonText"), .pcKey = String(hint, "PCKey"),
                                           .controller = lockterm::stock::PadNames(hint).first};
            const auto pad = hintbar::Pad(stock);
            hints.push_back({pad == hintbar::kNoPad || stock.pcKey.empty() ? String(glyph, "text") : stock.pcKey, String(label, "text"), pad});
        }
    }
    return hints;
}

bool PromptUp(const Value& rollover, std::string_view text, const std::vector<Hint>& hints)
{
    Value name;
    return hudrules::PromptUp(text, Member(rollover, "RolloverName_tf", name) && Boolean(name, "visible"), !hints.empty());
}

void Hold(Value& center, Capture& capture)
{
    Value rollover, bar;
    if (!Member(center, "RolloverWidget_mc", rollover) || !Member(rollover, "ButtonHintBar_mc", bar)) return;
    capture.rolloverName = Text(rollover, "RolloverName_tf");
    capture.fades.rollover = Fade(rollover, 2);
    const auto hints = Hints(bar);
    capture.rolloverUp = PromptUp(rollover, capture.rolloverName, hints);
    if (!hints.empty()) {
        capture.holdKey = hints.front().key;
        capture.holdAction = hints.front().label;
        capture.holdPad = hints.front().pad;
        if (hints.size() > 1) {
            capture.secondKey = hints[1].key;
            capture.secondAction = hints[1].label;
            capture.secondPad = hints[1].pad;
        }
    }
}

void Missing(const char* part)
{
    static std::mutex mutex;
    static std::vector<std::string> logged;
    std::scoped_lock lock(mutex);
    if (std::ranges::find(logged, part) != logged.end()) return;
    logged.emplace_back(part);
    spdlog::warn("status HUD: stock {} clips missing or renamed (another HUD mod?); FO4's stays", part);
}

std::optional<QuickLoot> ReadQuickLoot(Value& center)
{
    Value widget, items, header, name, field, bar;
    if (!Member(center, "QuickContainerWidget_mc", widget) || !Member(widget, "ListItems_mc", items) ||
        !Member(widget, "ListHeaderAndBracket_mc", header) || !Member(header, "ContainerName_mc", name) ||
        !Member(name, "textField_tf", field) || !Member(widget, "ButtonHintBar_mc", bar)) {
        Missing("quick loot");
        return std::nullopt;
    }
    if (!Shown(widget)) return std::nullopt;
    Value brackets;
    QuickLoot loot{String(field, "text"), {}, Hints(bar),
                   !Member(header, "BracketPairHolder_mc", brackets) || Boolean(brackets, "visible")};
    // Native Equipment Condition's.
    if (Value fridge; Named(name, "NEC_FridgeIcon_mc", fridge)) loot.chilled = Boolean(fridge, "visible");
    if (auto rows = quickloot::Rows()) {
        loot.rows = std::move(*rows);
        return loot;
    }
    // Without the quick-loot hooks: the game's five rows and its own row data.
    for (int i = 0; i < 5; ++i) {
        Value row, data;
        const auto rowName = "ItemText" + std::to_string(i);
        if (!Named(items, rowName.c_str(), row)) {
            Missing("quick loot row");
            return std::nullopt;
        }
        // UpdateList sets data and selected at once but visible only on the next redraw, so a wheel step read before
        // that redraw would drop or shift the selected row; a row with data is shown.
        if (!row.GetMember("data", &data) || !data.IsObject()) continue;
        loot.rows.push_back({.text = String(data, "text"), .count = static_cast<int>(Number(data, "count", 1)), .selected = Boolean(row, "selected"),
                             .favorite = Boolean(data, "favorite"), .legendary = Boolean(data, "isLegendary"),
                             .tagged = Boolean(data, "taggedForSearch"), .better = Boolean(data, "isBetterThanEquippedItem")});
    }
    return loot;
}
}

bool StockParts(Value& clip, int levels, std::vector<Value>& out)
{
    const auto movieUrl = [](const Value& node) {
        Value info;
        return node.GetMember("loaderInfo", &info) && info.IsObject() ? String(info, "url") : std::string{};
    };
    const auto hudUrl = movieUrl(clip);
    return hudrules::LeaseAround(
        clip, levels, out,
        [](const Value& node) {
            Value parent = node;
            std::vector<Value> children;
            for (std::uint32_t i = 0, count = Children(parent); i < count; ++i)
                if (Value child; ChildAt(parent, i, child)) children.push_back(child);
            return children;
        },
        [&](const Value& node) {
            return hudrules::ForeignClip(node.HasMember("numChildren"), node.HasMember("totalFrames"), movieUrl(node), hudUrl);
        });
}

bool CrosshairArt(Value& crosshair, bool hosting, std::vector<Value>& out)
{
    Value base, clips, ticks;
    std::vector<Value> holders;
    if (!Member(crosshair, "CrosshairBase_mc", base) || !Member(base, "CrosshairClips_mc", clips) || !Member(base, "CrosshairTicks_mc", ticks))
        return false;
    std::vector<Value> art;
    bool foreign = false;
    for (std::uint32_t i = 0, count = Children(clips); i < count; ++i)
        if (Value child; ChildAt(clips, i, child)) {
            if (hudrules::ForeignClip(child.HasMember("numChildren"), child.HasMember("totalFrames"), {}, {})) foreign = true;
            else art.push_back(child);
        }
    static std::optional<bool> logged;
    if (std::exchange(logged, foreign) != foreign)
        spdlog::info("status HUD: crosshair {}", foreign ? "holds another mod's clip, which stays up" : "holds no other mod's clip");
    if (!hosting && !foreign) return false;
    for (const char* name : {"Up", "Down", "Left", "Right"})
        if (Value tick; Member(ticks, name, tick)) holders.push_back(tick);
        else return false;
    out.insert(out.end(), art.begin(), art.end());
    for (auto& holder : holders)
        for (std::uint32_t i = 0, count = Children(holder); i < count; ++i)
            if (Value child; ChildAt(holder, i, child)) out.push_back(child);
    return true;
}

namespace {
// The bar's own width: a HUDFramework widget container in it would widen it by the widgets' bounds.
double StockWidth(Value& bar, Value& parent, std::vector<Value>& parts)
{
    const bool whole = StockParts(bar, 1, parts);
    static std::optional<bool> logged;
    if (std::exchange(logged, whole) != whole) spdlog::info("status HUD: compass bar {}", whole ? "leased whole" : "holds foreign clips; only its own parts are leased");
    if (whole) return Number(bar, "width");
    double left = std::numeric_limits<double>::max(), right = std::numeric_limits<double>::lowest();
    for (auto& part : parts) {
        Value bounds;
        if (!part.Invoke("getBounds", &bounds, &parent, 1) || !bounds.IsObject()) continue;
        left = std::min(left, Number(bounds, "x"));
        right = std::max(right, Number(bounds, "x") + Number(bounds, "width"));
    }
    return right > left ? right - left : 0;
}
}

std::optional<Capture> Read(Value& root, Value* powerArmorCompass, bool hold, Found& found, double engineCompassRadius)
{
    Value left, right, top, bottom, center, effects, compass, rads, ammo, enemy, stealth, crit, internal, stars, holder;
    if (!Member(root, "LeftMeters_mc", left) || !Member(root, "RightMeters_mc", right) || !Member(root, "TopCenterGroup_mc", top) ||
        !Member(root, "BottomCenterGroup_mc", bottom) || !Member(root, "CenterGroup_mc", center) ||
        !Member(right, "HUDActiveEffectsWidget_mc", effects) || !Member(effects, "ClipHolderInternal", holder) ||
        !Member(bottom, "CompassWidget_mc", compass) || !Member(left, "RadsMeter_mc", rads) || !Member(right, "AmmoCount_mc", ammo) ||
        !Member(top, "EnemyHealthMeter_mc", enemy) || !Member(top, "StealthMeter_mc", stealth) || !Member(bottom, "CritMeter_mc", crit) ||
        !Member(crit, "CritMeterStars_mc", stars)) return std::nullopt;
    Capture capture;
    const auto flashing = [](const Value& parent, const char* name) -> std::optional<float> {
        Value meter, bar;
        if (!Member(parent, name, meter) || !Member(meter, "MeterBar_mc", bar)) return std::nullopt;
        return MeterFlashOpacity(Number(bar, "currentFrame", 1));
    };
    capture.hpFlashOpacity = flashing(left, "HPMeter_mc");
    if (Value hpMeter, radsBar; Member(left, "HPMeter_mc", hpMeter) && Member(hpMeter, "RadsBar_mc", radsBar))
        capture.radsFlashOpacity = MeterFlashOpacity(Number(radsBar, "currentFrame", 1));
    capture.apFlashOpacity = flashing(right, "ActionPointMeter_mc");
    capture.critFlashOpacity = flashing(bottom, "CritMeter_mc");
    // The widget and its group; the root's alpha is the frame's. Suppress leases only their children, so these stay FO4's.
    const auto fade = [](const Value& parent, const char* name) {
        Value clip;
        return Member(parent, name, clip) ? Fade(clip, 2) : 1.0F;
    };
    capture.fades = {fade(left, "HPMeter_mc"), fade(left, "RadsMeter_mc"), fade(right, "ActionPointMeter_mc"), fade(right, "AmmoCount_mc"),
                     fade(right, "ExplosiveAmmoCount_mc"), fade(right, "HUDActiveEffectsWidget_mc"), fade(top, "EnemyHealthMeter_mc"),
                     fade(top, "StealthMeter_mc"), fade(bottom, "CritMeter_mc"), 0};
    for (std::uint32_t i = 0, count = Children(holder); i < count; ++i) {
        Value entry;
        if (ChildAt(holder, i, entry) && entry.HasMember("IconFrame") && Boolean(entry, "visible"))
            capture.effectFrames.push_back(static_cast<int>(Number(entry, "IconFrame")));
    }
    Value& markers = powerArmorCompass ? *powerArmorCompass : compass;
    if (Value compassBar; Member(markers, "CompassBar_mc", compassBar)) {
        std::vector<Value> parts;
        capture.compassRadius = std::max(0.0, (StockWidth(compassBar, markers, parts) - 2) / 2);
        if (!powerArmorCompass) capture.compassRadius = hudrules::CompassRadius(engineCompassRadius, capture.compassRadius);
        if (!powerArmorCompass) found.compassBar = std::move(parts);
    }
    static std::uint64_t frame{};
    ++frame;
    for (const char* name : {"OtherMarkerHolder_mc", "QuestMarkerHolder_mc"}) {
        Value markerHolder;
        if (!Member(markers, name, markerHolder)) return std::nullopt;
        const bool parks = std::string_view{name} == "QuestMarkerHolder_mc" || capture.compassRadius <= 0;
        Markers(markerHolder, capture.markers, frame, parks ? std::numeric_limits<double>::max() : capture.compassRadius * 1.25);
    }
    Value bar;
    capture.enemyShown = Shown(enemy) && Member(enemy, "MeterBar_mc", bar);
    if (capture.enemyShown) {
        Value background;
        const auto meter = hudrules::EnemyHealth(static_cast<float>(Number(bar, "Percent")),
                                                 Member(enemy, "Optional_mc", background) ? static_cast<float>(Number(background, "Percent")) : 0.0F);
        capture.enemyPercent = meter.health;
        capture.enemyPreview = meter.preview;
        capture.enemyName = Text(enemy, "DisplayText_tf");
        Value icon;
        capture.enemySkull = Member(enemy, "SkullIcon_mc", icon) && Boolean(icon, "visible");
        capture.enemyLegendary = Member(enemy, "LegendaryIcon_mc", icon) && Boolean(icon, "visible");
    }
    capture.stealthShown = Shown(stealth);
    if (capture.stealthShown) {
        capture.stealthText = Text(stealth, "StealthTextInstance");
        // FlashStealth::SetStealthMeterValues passes clamp(afPercent, 0, 100) * 0.7 and StealthMeter.as eases each bracket
        // that far off the text; its LastPercent is internal, so read the gap back off the right bracket.
        Value text, bracket;
        if (Member(stealth, "StealthTextInstance", text) && Member(stealth, "BracketRightInstance", bracket))
            capture.stealthSpread = std::clamp(
                static_cast<float>((Number(bracket, "x") - Number(text, "x") - Number(text, "width")) / 70), 0.0F, 1.0F);
    }
    capture.critShown = Shown(crit) && Member(crit, "MeterBar_mc", bar);
    if (capture.critShown) {
        capture.critFill = static_cast<float>(Number(bar, "Percent"));
        for (std::uint32_t i = 0, count = Children(stars); i < count; ++i) {
            Value star;
            if (ChildAt(stars, i, star)) capture.critStars.push_back(static_cast<int>(Number(star, "currentFrame")));
        }
    }
    Value apMeter, segments;
    if (Member(right, "ActionPointMeter_mc", apMeter) && Member(apMeter, "ActionPointSegments_mc", segments))
        for (std::uint32_t i = 0, count = Children(segments); i < count; ++i) {
            Value segment;
            if (ChildAt(segments, i, segment)) capture.apCosts.push_back(fusionui::core::hud::fo4::ApSegmentCost(Number(segment, "width")));
        }
    Value heat;
    if (Member(right, "OverheatMeter_mc", heat) && Shown(heat) && Member(heat, "MeterBar_mc", bar))
        capture.heat = static_cast<float>(Number(bar, "Percent"));
    capture.radsShown = Shown(rads);
    if (capture.radsShown) capture.radsText = Text(rads, "RadsNumber_tf");
    capture.ammoClip = Text(ammo, "ClipCount_tf");
    capture.ammoReserve = Text(ammo, "ReserveCount_tf");
    if (hold) Hold(center, capture);
    return capture;
}

Extras ReadExtras(Value& root, Found& found)
{
    Extras extras;
    Value center;
    if (!Member(root, "CenterGroup_mc", center)) {
        Missing("centre group");
        return extras;
    }
    Value crosshair, state;
    if (Member(center, "HUDCrosshair_mc", crosshair) && crosshair.GetMember("B21RequestedState", &state) && state.IsString()) {
        if (Shown(crosshair)) extras.crosshairState = state.GetString();
        extras.crosshairRadius = Number(crosshair, "B21RequestedRadius", -1);
        extras.crosshairScale = Number(crosshair, "scaleX", 1) * Number(center, "scaleX", 1);
    } else Missing("crosshair");
    Value threats;
    if (Member(center, "ExplosiveIndicatorBase_mc", threats)) {
        std::vector<Explosive> rows;
        bool complete = true;
        for (std::uint32_t i = 0, count = Children(threats); i < count && complete; ++i) {
            Value warning, arrow, mine, car;
            if (!ChildAt(threats, i, warning) || !Boolean(warning, "visible")) continue;
            complete = Member(warning, "Arrow_mc", arrow) && Member(warning, "MineIcon_mc", mine) && Member(warning, "CarIcon_mc", car);
            // FO4 picks the icon by alpha alone; all three stay visible.
            if (complete) rows.push_back({Number(arrow, "rotation"), Number(mine, "alpha") > 0, Number(car, "alpha") > 0});
        }
        if (complete) extras.explosives = std::move(rows);
        else Missing("explosive warning");
    } else Missing("explosive warning");
    Value base;
    if (Named(root, "FloatingQuestMarkerBase", base)) {
        std::vector<FloatingMarker> rows;
        found.floating.clear();
        found.floatingShown = found.floatingLeased = 0;
        found.floatingUnleased.clear();
        for (std::uint32_t i = 0, count = Children(base); i < count; ++i) {
            Value marker;
            if (!ChildAt(base, i, marker)) continue;
            auto name = String(marker, "name");
            const bool ours = name.starts_with("B21:") && marker.HasMember("B21WorldX");
            const auto alpha = Boolean(marker, "visible") ? Number(marker, "alpha", 1) : 0.0;
            found.floatingShown += alpha > 0;
            if (ours) {
                found.floating.push_back(marker);
                found.floatingLeased += alpha > 0;
            } else if (alpha > 0) {
                found.floatingUnleased += std::format(" '{}'", name.empty() ? "?" : name);
            }
            if (!ours || static_cast<float>(alpha) <= 0) continue;
            rows.push_back({std::move(name), String(marker, "B21ObjectiveText"), static_cast<float>(Number(marker, "B21WorldX")),
                            static_cast<float>(Number(marker, "B21WorldY")), static_cast<float>(Number(marker, "B21WorldZ")),
                            static_cast<float>(alpha), Number(marker, "B21Distance", -1), Boolean(marker, "B21Actor"),
                            Boolean(marker, "B21Hostile")});
        }
        extras.floating = std::move(rows);
    } else Missing("floating marker");
    extras.quickLoot = ReadQuickLoot(center);
    Value rollover, bar;
    if (Member(center, "RolloverWidget_mc", rollover) && Member(rollover, "ButtonHintBar_mc", bar)) {
        extras.hoverShown = Shown(rollover);
        if (extras.hoverShown) {
            extras.hoverName = Text(rollover, "RolloverName_tf");
            // Native Equipment Condition's bar, the only place it offers a loose food's freshness: both boxes are 1 unit wide
            // before scaling.
            if (Value meter, fill, track; Named(rollover, "NEC_PickupCondition_mc", meter) && Boolean(meter, "visible") &&
                                          Named(meter, "NEC_ConditionFill_mc", fill) && Named(meter, "NEC_ConditionTrack_mc", track))
                if (const double full = Number(track, "scaleX"); full > 0)
                    extras.hoverCondition = static_cast<float>(std::clamp(Number(fill, "scaleX") / full, 0.0, 1.0));
            Value tagged;
            extras.hoverTagged = Member(rollover, "TaggedForSearchIcon_mc", tagged) && Boolean(tagged, "visible");
            auto hints = Hints(bar);
            extras.hoverUp = PromptUp(rollover, extras.hoverName, hints);
            if (!hints.empty()) {
                if (hints.size() > 1) extras.hoverSecondHint = std::move(hints[1]);
                extras.hoverHint = std::move(hints.front());
            }
        }
    } else Missing("rollover");
    return extras;
}

namespace {
template <class Row>
void Rows(Value& list, const char* internal, std::vector<Row>& rows, auto&& read)
{
    std::vector<std::pair<double, Row>> found;
    for (std::uint32_t i = 0, count = Children(list); i < count; ++i) {
        Value item, inner;
        if (!ChildAt(list, i, item) || !Member(item, internal, inner)) continue;
        Row row{};
        row.alpha = Fade(inner, 4);  // row, item, list, notification group
        if (row.alpha <= 0 || !read(item, inner, row) || row.text.empty()) continue;
        found.emplace_back(Number(item, "y"), std::move(row));
    }
    std::ranges::stable_sort(found, {}, &std::pair<double, Row>::first);
    for (auto& [y, row] : found) rows.push_back(std::move(row));
}
}

Notices ReadNotices(Value& root)
{
    Notices notices;
    Value group, clip;
    if (Member(root, "HUDNotificationsGroup_mc", group)) {
        notices.groupAlpha = Fade(group, 1);
        if ((notices.messagesFound = Member(group, "Messages_mc", clip)))
            Rows(clip, "HUDMessageItemInternal_mc", notices.messages, [](Value& item, Value& inner, Notices::Message& row) {
                Value icon;
                row.text = Text(inner, "MessageText_tf");
                // A HUD replacer that draws the words in a clip of its own leaves a dot here, and a button's glyph reads as its
                // bare letter; the row's data still holds both.
                if (Value data; item.GetMember("data", &data) && data.IsObject())
                    if (const auto html = String(data, "messageText"); row.text == "." || html.find("</") != std::string::npos)
                        row.text = messagebox::TextFromHtml(html);
                row.radio = Member(inner, "RadioStationIcon_mc", icon) && Boolean(icon, "visible");
                return true;
            });
        else Missing("HUD message");
        if ((notices.objectivesFound = Member(group, "ObjectiveUpdates_mc", clip)))
            Rows(clip, "HUDObjectiveItemInternal_mc", notices.objectives, [](Value&, Value& inner, Notices::Objective& row) {
                Value icons;
                row.text = Text(inner, "ObjectiveMessage_tf");
                row.completed = Member(inner, "ObjectiveIcons_mc", icons) && Boolean(icons, "visible");
                return true;
            });
        else Missing("objective popup");
        if ((notices.questFound = Member(group, "QuestUpdates_mc", clip))) {
            notices.questType = Text(clip, "UpdateType_tf");
            notices.questTitle = Text(clip, "QuestName_tf");
            notices.questAlpha = Fade(clip, 2);
            notices.questShown = notices.questAlpha > 0;
        } else Missing("quest notice");
    } else Missing("notification group");
    Value left, text;
    if (Member(root, "LeftMeters_mc", left) && Member(left, "LocationText_mc", clip) && Member(clip, "RegionText", text)) {
        notices.locationFound = true;
        notices.location = String(text, "text");
        notices.locationAlpha = Fade(text, 3);
    }
    if (!notices.locationFound) Missing("location name");
    Value bottom, speaker;
    if (Member(root, "BottomCenterGroup_mc", bottom) && Member(bottom, "SubtitleText_mc", clip) && Member(clip, "SubtitleText_tf", text)) {
        notices.subtitlesFound = true;
        notices.subtitleText = String(text, "text");
        if (Member(clip, "SpeakerName_tf", speaker) && Boolean(speaker, "visible")) notices.subtitleSpeaker = String(speaker, "text");
        notices.subtitleAlpha = Fade(clip, 2);
    } else Missing("subtitle");
    return notices;
}

Widgets ReadWidgets(Value& root)
{
    Widgets widgets;
    Value right, clip;
    if (Member(root, "RightMeters_mc", right)) {
        if ((widgets.fatigueFound = Member(right, "FatigueWarning_mc", clip))) widgets.fatigue = Fade(clip, 2);
        else Missing("fatigue warning");
        if ((widgets.flashlightFound = Member(right, "FlashLightWidget_mc", clip))) widgets.flashlight = Fade(clip, 2);
        else Missing("Pip-Boy light");
        if ((widgets.powerArmorFound = Member(right, "PowerArmorLowBatteryWarning_mc", clip))) {
            widgets.powerArmor = Fade(clip, 2);
            Value holder, text;
            if (Member(clip, "WarningTextHolder_mc", holder) && Member(holder, "PowerArmorLowBatteryWarning_tf", text))
                widgets.powerArmorText = String(text, "text");
        } else Missing("power armor warning");
    } else Missing("right meter group");
    Value group;
    if (Member(root, "HUDNotificationsGroup_mc", group) && Member(group, "TutorialText_mc", clip)) widgets.tutorialFound = true;
    else Missing("tutorial");
    return widgets;
}
}
