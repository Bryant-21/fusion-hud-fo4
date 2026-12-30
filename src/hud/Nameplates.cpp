#include "pch.h"
#include "hud/Nameplates.h"
#include "core/NameCase.h"
#include "hud/HudRules.h"
#include "hud/Pull.h"
#include "lists/ItemSorter.h"
#include "fusionframework/FormLookup.h"
#include <RE/B/bhkPickData.h>
#include <RE/M/Main.h>
#include <RE/N/NiCamera.h>
#include <chrono>
#include <array>
#include <map>
#include <mutex>

namespace fusionhud::nameplates {
namespace {
namespace hud = fusionui::screens::hud;
using Clock = std::chrono::steady_clock;
struct Resistance { const RE::ActorValueInfo* value; std::string label; int icon; };
struct ResistanceValue { std::string label; float value; int icon; };
struct Entry {
    std::uint32_t id;
    std::string name;
    RE::NiPoint3 world;
    Standing standing;
    float health, distance, height, current{}, maximum{};
    int level, rank;
    bool boss, inTeam;
    bool pet{}, legendary{};
    std::vector<ResistanceValue> resistances;
    int encounter{};
    std::vector<std::string> dots;
    RE::ObjectRefHandle handle{};
    std::string weapon;
};
std::mutex mutex;
Options current;
std::vector<Entry> entries;
std::map<std::uint32_t, hudrules::HealthTrail> trails;
std::optional<Entry> targetEntry;
Clock::time_point sampled;
struct VisibleAt { bool visible; Clock::time_point when; };
constexpr int kPicksPerTick = 16;
constexpr auto kVisibleFor = std::chrono::milliseconds(350);
std::map<std::uint32_t, VisibleAt> visibility;  // Sample's thread only
std::vector<RE::ObjectRefHandle> struck;  // Only After Damage's woken actors; Sample's thread only

bool Visible(RE::PlayerCharacter& player, RE::Actor& actor)
{
    auto* cell = player.GetParentCell();
    auto* camera = RE::Main::WorldRootCamera();
    if (!cell || !camera) return false;
    if (!cell->GetbhkWorld()) return true;
    RE::NiPoint3 from, direction;
    camera->ViewPointToRay(.5F, .5F, &from, &direction);
    const auto position = actor.GetPosition();
    const auto scale = actor.refScale/100.0F;
    const auto low = actor.GetBoundMin()*scale, high = actor.GetBoundMax()*scale;
    const auto height = std::max(0.0F, high.z-low.z);
    auto middle = position;
    middle.z += low.z + height*.6F;
    RE::NiPoint3 side{-(middle.y-from.y), middle.x-from.x, 0};
    side.Unitize();
    side *= std::clamp(std::max(high.x-low.x, high.y-low.y)*.35F, 8.0F, 64.0F);
    auto upper = middle, lower = middle;
    upper.z = position.z + low.z + height*.9F;
    lower.z = position.z + low.z + height*.25F;
    for (const auto& point : std::array{middle, upper, lower, middle-side, middle+side}) {
        RE::bhkPickData pick;
        pick.SetStartEnd(from, point);
        pick.allowFailedPicks = false;
        pick.customCollideLayers =
            (1ULL << std::to_underlying(RE::COL_LAYER::kStatic)) | (1ULL << std::to_underlying(RE::COL_LAYER::kAnimStatic)) |
            (1ULL << std::to_underlying(RE::COL_LAYER::kTerrain)) | (1ULL << std::to_underlying(RE::COL_LAYER::kGround)) |
            (1ULL << std::to_underlying(RE::COL_LAYER::kTrees));
        (void)cell->Pick(pick);
        if (pick.pickFailed || !pick.result.hitResult.val()) return true;
    }
    return false;
}

const std::vector<Resistance>& Resistances()
{
    static const auto catalog = [] {
        std::vector<Resistance> result;
        const auto* values = RE::ActorValue::GetSingleton();
        const auto add = [&](const RE::ActorValueInfo* value, int icon = 0) {
            if (!value || (values && (value == values->electricalResistance || value == values->radIngestionResistance)) ||
                std::any_of(result.begin(), result.end(), [&](const auto& row) { return row.value == value; })) return;
            std::string name = value->GetFullName();
            // GetFormEditorID, not CommonLib's AVIF formEditorID member: that is the AE offset (0x88); OG keeps it at 0x68.
            if (const char* editorID = value->GetFormEditorID(); name.empty() && editorID) name = editorID;
            result.push_back({value, std::move(name), icon});
        };
        if (values) {
            // ExamineMenu's first six frames are resistance icons; later frames are weapon damage.
            add(values->damageResistance, 1);
            add(values->energyResistance, 4);
            add(values->fireResistance, 3);
            add(values->frostResistance, 5);
            add(values->poisonResistance, 2);
            add(values->radExposureResistance, 6);
        }
        if (auto* data = RE::TESDataHandler::GetSingleton())
            for (const auto* type : data->GetFormArray<RE::BGSDamageType>())
                if (type) add(type->data.resistance);
        return result;
    }();
    return catalog;
}

}

std::vector<std::string> Dots(RE::Actor& actor)
{
    std::vector<std::string> keys;
    const auto* values = RE::ActorValue::GetSingleton();
    const auto* effects = actor.GetActiveEffectList();
    if (!effects || !values) return keys;
    for (const auto& entry : effects->data) {
        const auto* active = entry.get();
        if (!active || !active->effect || !active->effect->effectSetting ||
            active->flags.any(RE::ActiveEffect::Flags::kInactive, RE::ActiveEffect::Flags::kDispelled,
                RE::ActiveEffect::Flags::kWornOff, RE::ActiveEffect::Flags::kRemovedEffects) ||
            !(active->duration > 0) || !(active->elapsedSeconds < active->duration)) continue;
        const auto& data = active->effect->effectSetting->data;
        if (data.primaryAV != values->health || !data.flags.any(RE::EffectSetting::EffectSettingData::Flag::kHostile,
                RE::EffectSetting::EffectSettingData::Flag::kDetrimental)) continue;
        // A recovering effect lowers the maximum and gives it back when it ends: a penalty, not damage over time.
        if (data.flags.any(RE::EffectSetting::EffectSettingData::Flag::kRecover)) continue;
        int frame = 0;
        for (const auto& resistance : Resistances())
            if (resistance.value == data.resistVariable) frame = resistance.icon;
        auto key = hudrules::DotKey(frame);
        if (std::find(keys.begin(), keys.end(), key) == keys.end()) keys.push_back(std::move(key));
    }
    return keys;
}

namespace {

// The player's team: a provider's roster, or FO4's own teammate flag (IsPlayerTeammate reads bit 26 on OG and AE).
bool InTeam(RE::Actor& actor)
{
    return (actor.niFlags.flags & (1U << 26)) != 0 || pull::Actor(&actor).teammate != 0;
}

bool Allied(RE::Actor& actor)
{
    static const auto* settlers = fusionframework::forms::LookupForm<RE::TESFaction>(0x0337F3, "Fallout4.esm");
    return InTeam(actor) || (settlers && actor.IsInFaction(settlers));
}

float MaximumHealth(RE::Actor& actor, const RE::ActorValueInfo& health)
{
    return actor.GetPermanentActorValue(health) + actor.GetModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary, health);
}

// The keyword FO4's own target bar shows its star by (the LegendaryNPCKeyword_DO default object).
bool Legendary(RE::Actor& actor)
{
    static const auto* legendary = fusionframework::forms::LookupForm<RE::BGSKeyword>(0x1CF26C, "Fallout4.esm");
    return legendary && actor.HasKeyword(legendary);
}

std::optional<Entry> Read(RE::Actor& actor, Standing standing, float distance, bool resistances, int playerLevel)
{
    const auto* values = RE::ActorValue::GetSingleton();
    const auto* model = actor.Get3D();
    if (!values || !values->health || !model) return std::nullopt;
    const auto hp = actor.GetActorValue(*values->health);
    const auto maximum = MaximumHealth(actor, *values->health);
    const auto fraction = HealthFraction(hp, maximum);
    if (!fraction) return std::nullopt;
    const auto head = HeadAnchor(actor);
    const RE::NiPoint3 world{head.x, head.y, head.z};
    const auto height = std::max(0.0F, (actor.GetBoundMax().z-actor.GetBoundMin().z)*actor.refScale/100.0F);
    const auto info = pull::Actor(&actor);
    Entry row{actor.formID, actor.GetDisplayFullName(), world, standing, *fraction, distance, height,
        std::max(0.0F, hp), maximum, actor.GetLevel(),
        info.stars, info.boss != 0, InTeam(actor), {}};
    row.encounter = standing == Standing::Enemy ? hudrules::EncounterLevel(row.level, playerLevel, row.boss) : 0;
    row.pet = Pet(actor, row.inTeam);
    row.legendary = Legendary(actor);
    row.dots = Dots(actor);
    row.handle = actor.GetHandle();
    if (resistances)
        for (const auto& resistance : Resistances()) {
            const auto value = actor.GetActorValue(*resistance.value);
            if (std::isfinite(value)) row.resistances.push_back({resistance.label, value, resistance.icon});
        }
    return row;
}

std::string WeaponName(RE::Actor& actor)
{
    RE::BGSObjectInstance equipped{nullptr, nullptr};
    actor.GetEquippedItem(&equipped, RE::BGSEquipIndex{0});
    auto* weapon = equipped.object ? equipped.object->As<RE::TESObjectWEAP>() : nullptr;
    if (!weapon) return {};
    std::string name;
    if (auto* inventory = actor.inventoryList) {
        RE::BSAutoReadLock lock{inventory->rwLock};
        for (auto& item : inventory->data) {
            if (item.object != weapon) continue;
            std::uint32_t index = 0;
            for (auto* stack = item.stackData.get(); stack && name.empty(); stack = stack->nextStack.get(), ++index)
                if (const char* shown = stack->IsEquipped() ? item.GetDisplayFullName(index) : nullptr) name = shown;
            if (!name.empty()) break;
        }
    }
    if (name.empty()) name = RE::TESFullName::GetFullName(*weapon);
    return WeaponRow(weapon->GetPlayable(equipped.instanceData.get()), itemsorter::Of(weapon, name).name);
}

std::vector<hud::Resistance> Resistances(const Entry& entry)
{
    std::vector<hud::Resistance> rows;
    for (const auto& [label, value, icon] : entry.resistances) {
        const auto shown = static_cast<int>(std::lround(value));
        if (auto key = hudrules::ResistanceKey(icon); !key.empty() && shown != 0) rows.push_back({std::move(key), shown});
    }
    return rows;
}

ImU32 NeutralColor() { return fusionui::colorblind::Recolor(fusionui::colorblind::Role::Friendly, hud::Palette{}.friendly); }

ImU32 PlateColor(const Entry& entry, const Options& options)
{
    const auto color = hudrules::StandingColor(entry.standing, options.ColorFor(entry.standing, entry.inTeam), NeutralColor());
    return color || entry.standing == Standing::Enemy ? color : fusionui::uicolors::Picked(fusionui::uicolors::Role::Friendly);
}

hud::Nameplate Look(const Entry& entry, const Options& options, float trail)
{
    hud::Nameplate plate;
    plate.scale = PlateScale(entry.distance);
    plate.name = options.uppercaseNames ? namecase::Upper(entry.name) : entry.name;
    plate.level = entry.level;
    plate.stars = hudrules::EnemyStars(entry.rank, entry.legendary);
    plate.legendary = plate.stars > 0;
    plate.encounter = entry.encounter > 0 ? hud::EncounterType::Skull : hud::EncounterType::None;
    plate.encounterLevel = entry.encounter;
    plate.disposition = hudrules::DispositionOf(entry.standing);
    plate.color = PlateColor(entry, options);
    plate.health = entry.health;
    plate.trail = trail;
    plate.dots = entry.dots;
    plate.expanded = options.expandedPanel;
    plate.healthText = hudrules::HealthText(entry.current, entry.maximum);
    plate.resistances = Resistances(entry);
    plate.pet = entry.pet;
    return plate;
}
}

bool Pet(RE::Actor& actor, bool teammate)
{
    if (!teammate) return false;
    static const auto* dogmeat = fusionframework::forms::LookupForm<RE::BGSKeyword>(0x06E5A5, "Fallout4.esm");
    static const auto* animal = fusionframework::forms::LookupForm<RE::BGSKeyword>(0x013798, "Fallout4.esm");
    static const auto* creature = fusionframework::forms::LookupForm<RE::BGSKeyword>(0x013795, "Fallout4.esm");
    const auto* race = static_cast<const RE::BGSKeywordForm*>(actor.race);
    const auto has = [&](const RE::BGSKeyword* keyword) { return keyword && (actor.HasKeyword(keyword) || (race && race->HasKeyword(keyword))); };
    return IsPet(teammate, {has(dogmeat), has(animal), has(creature)});
}

overlay::WorldPoint HeadAnchor(RE::Actor& actor)
{
    auto world = actor.GetPosition();
    world.z += AnchorHeight(actor.GetBoundMax().z*actor.refScale/100.0F);
    return {world.x, world.y, world.z};
}

void Track()
{
    std::scoped_lock lock(mutex);
    for (auto& entry : entries)
        if (const auto ref = entry.handle.get())
            if (auto* actor = ref->As<RE::Actor>(); actor && actor->Get3D()) {
                const auto head = HeadAnchor(*actor);
                entry.world = {head.x, head.y, head.z};
            }
}

void Sample(RE::PlayerCharacter* player, RE::Actor* target, Options options)
{
    std::vector<Entry> next;
    std::optional<Entry> nextTarget;
    if (target && (options.expandedPanel || options.customTeamColor)) {
        const auto standing = Classify(player && target->GetHostileToActor(player), InTeam(*target));
        nextTarget = Read(*target, standing, 0, options.expandedPanel, player ? player->GetLevel() : 1);
        if (nextTarget && options.expandedPanel && options.targetWeapon) nextTarget->weapon = WeaponName(*target);
    }
    const auto* processes = RE::ProcessLists::GetSingleton();
    const auto* values = RE::ActorValue::GetSingleton();
    if (!options.Enabled() || !options.onlyAfterDamage) struck.clear();
    if (options.Enabled() && player && processes && values && values->health) {
        std::erase_if(struck, [&](const RE::ObjectRefHandle& handle) {
            const auto ref = handle.get();
            auto* actor = ref ? ref->As<RE::Actor>() : nullptr;
            if (!actor || actor->IsDead(false) || actor->IsDeleted() || !actor->Get3D()) return true;
            const auto health = HealthFraction(actor->GetActorValue(*values->health), MaximumHealth(*actor, *values->health));
            return !KeepsBar(health.value_or(1.0F), actor->IsInCombat() && actor->GetHostileToActor(player));
        });
        struct Candidate { RE::NiPointer<RE::Actor> actor; Standing standing; float distance; };
        std::vector<Candidate> candidates;
        for (const auto& handle : processes->highActorHandles) {
            const auto actor = handle.get();
            if (!actor || actor.get() == player || actor->IsDead(false) || actor->IsDisabled() || actor->IsDeleted() ||
                !actor->Get3D() || !actor->IsVisible() || !actor->GetParentCell() || !player->GetParentCell()) continue;
            if (actor->GetParentCell() != player->GetParentCell() &&
                (actor->GetParentCell()->IsInterior() || player->GetParentCell()->IsInterior())) continue;
            const auto distance = (actor->GetPosition() - player->GetPosition()).Length();
            if (!std::isfinite(distance) || distance > 3000) continue;
            if (options.onlyAfterDamage && std::ranges::find(struck, RE::ObjectRefHandle{handle}) == struck.end()) continue;
            const auto standing = Classify(actor->GetHostileToActor(player), Allied(*actor));
            if (options.Shows(standing)) candidates.push_back({actor, standing, distance});
        }
        std::sort(candidates.begin(), candidates.end(), [](const auto& a, const auto& b) { return a.distance < b.distance; });
        // Each pick is five Havok rays and occluded actors cost most: a result stays for a few ticks and a tick tests at most
        // kPicksPerTick actors, nearest first (the rest wait for the next tick).
        const auto stamp = Clock::now();
        std::erase_if(visibility, [&](const auto& kept) { return stamp - kept.second.when > kVisibleFor; });
        int picks = 0;
        for (const auto& candidate : candidates) {
            if (next.size() >= 32) break;
            auto& actor = *candidate.actor;
            auto cached = visibility.find(actor.formID);
            if (cached == visibility.end()) {
                if (picks >= kPicksPerTick) continue;
                ++picks;
                cached = visibility.insert_or_assign(actor.formID, VisibleAt{Visible(*player, actor), stamp}).first;
            }
            if (!cached->second.visible) continue;
            if (auto row = Read(actor, candidate.standing, candidate.distance, options.expandedPanel, player->GetLevel()))
                next.push_back(std::move(*row));
        }
    }
    std::scoped_lock lock(mutex);
    const auto now = Clock::now();
    const double seconds = std::chrono::duration<double>(now.time_since_epoch()).count();
    std::map<std::uint32_t, hudrules::HealthTrail> nextTrails;
    for (const auto& row : next) {
        auto& trail = nextTrails[row.id];
        if (const auto kept = trails.find(row.id); kept != trails.end()) trail = kept->second;
        trail.Sample(row.health, seconds);
    }
    trails = std::move(nextTrails);
    current = options;
    entries = std::move(next);
    targetEntry = std::move(nextTarget);
    sampled = now;
}

void Clear()
{
    std::scoped_lock lock(mutex);
    current = {};
    entries.clear();
    targetEntry.reset();
    sampled = {};
    trails.clear();
    struck.clear();
}

bool AfterDamage()
{
    std::scoped_lock lock(mutex);
    return current.Enabled() && current.onlyAfterDamage;
}

void Struck(RE::Actor& victim, RE::Actor* attacker)
{
    const auto handle = victim.GetHandle();
    if (std::ranges::find(struck, handle) != struck.end()) return;
    const bool byPlayerSide = attacker && (attacker == RE::PlayerCharacter::GetSingleton() || Allied(*attacker));
    if (CountsHit(byPlayerSide, Allied(victim))) struck.push_back(handle);
}

std::vector<Plate> Plates()
{
    std::vector<Plate> plates;
    std::scoped_lock lock(mutex);
    const auto elapsed = std::chrono::duration<float>(Clock::now()-sampled).count();
    if (!current.Enabled() || elapsed >= .5F) return plates;
    const double seconds = std::chrono::duration<double>(Clock::now().time_since_epoch()).count();
    for (const auto& entry : entries) {
        const auto& world = entry.world;
        const auto trail = trails.find(entry.id);
        plates.push_back({{world.x, world.y, world.z}, {world.x, world.y, world.z - entry.height},
                          Look(entry, current, trail != trails.end() ? trail->second.At(seconds) : -1.0F)});
    }
    return plates;
}

bool Any()
{
    std::scoped_lock lock(mutex);
    return current.Enabled() && std::chrono::duration<float>(Clock::now() - sampled).count() < .5F && !entries.empty();
}

std::optional<Target> CurrentTarget()
{
    std::scoped_lock lock(mutex);
    if (!targetEntry || std::chrono::duration<float>(Clock::now()-sampled).count() >= .5F) return std::nullopt;
    const auto& entry = *targetEntry;
    return Target{entry.id, entry.standing, PlateColor(entry, current),
                  current.expandedPanel, hudrules::HealthText(entry.current, entry.maximum), Resistances(entry), entry.encounter,
                  entry.weapon};
}
}
