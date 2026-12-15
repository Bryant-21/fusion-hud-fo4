#include "pch.h"
#include "hud/MarkerHooks.h"
#include "hud/CompassRelations.h"
#include "hud/HudRules.h"
#include "hud/Pull.h"
#include "hud/Settings.h"
#include "hud/StatusHud.h"
#include "GameIDs.h"

#include <RE/H/HUDMarkerData.h>
#include <MinHook.h>
#include <cmath>
#include <numbers>

namespace fusionhud::markers {
namespace {
using Visible = bool (*)(void*);
using SetData = void (*)(RE::BSGFxShaderFXTarget*, const RE::HUDMarkerData&);
Visible originalVisible{}, originalSticks{};
std::atomic_bool pastView{};
void (*originalUpdateFloating)(void*){};
SetData originalCompassData{};

std::uint32_t Handle(const RE::ObjectRefHandle& handle)
{
    std::uint32_t value;
    std::memcpy(&value, &handle, sizeof(value));
    return value;
}

bool HasKeyword(RE::TESObjectREFR* ref, RE::BGSKeyword* keyword)
{
    if (!ref || !keyword) return false;
    if (ref->HasKeyword(keyword)) return true;
    auto* base = ref->GetObjectReference();
    auto* keywords = base ? base->As<RE::BGSKeywordForm>() : nullptr;
    return keywords && keywords->HasKeyword(keyword);
}

// Mirrors the Full Screen Map's MapBridge MarkerSym so the compass shows the same art.
std::string MapSymbol(const RE::HUDMarkerData& data)
{
    using enum RE::MarkerIconTypes;
    switch (data.markerIconType) {
    case kPlayerSet: return "fo4_PlayerSet";
    case kPowerArmor: return "fo4_PowerArmor";
    case kDogmeat: return "fo4_Dogmeat";
    case kTeammate: return "fo4_Teammate";
    case kLocations: break;
    default: return {};
    }
    const auto ref = data.marketTarget.get();
    auto* marker = ref ? ref->GetMapMarkerData() : nullptr;
    if (!marker) return "fo4_POI";
    const auto type = marker->type.underlying();
    constexpr std::uint16_t kSettlement = 0x0D;
    if (type == kSettlement) {
        const auto keyword = [](std::uint32_t id) {
            auto* handler = RE::TESDataHandler::GetSingleton();
            return handler ? handler->LookupForm<RE::BGSKeyword>(id, "Fallout4.esm") : nullptr;
        };
        static auto* mapMarkerRefType = keyword(0x02271F);  // MapMarkerRefType
        static auto* raider = keyword(0x249FD7);            // WorkshopType02
        static auto* vassal = keyword(0x249FDA);            // WorkshopType02Vassal
        static auto* potentialVassal = keyword(0x249FD9);   // WorkshopType02VassalPotential
        auto* workshop = ref->GetLinkedRef(mapMarkerRefType);
        if (HasKeyword(workshop, vassal)) return "fo4_VassalSettlement";
        if (HasKeyword(workshop, potentialVassal)) return "fo4_PotentialVassalSettlement";
        if (HasKeyword(workshop, raider)) return "fo4_RaiderSettlement";
    }
    return hudrules::MapSymbol(type);
}

// The Full Screen Map's rule: MapMarkerData flag 0x02 (can travel to) unset.
bool Undiscovered(const RE::HUDMarkerData& data)
{
    if (data.markerIconType != RE::MarkerIconTypes::kLocations) return false;
    const auto ref = data.marketTarget.get();
    const auto* marker = ref ? ref->GetMapMarkerData() : nullptr;
    return marker && (marker->flags.underlying() & 0x02) == 0;
}

std::string LocationName(const RE::HUDMarkerData& data)
{
    if (data.markerIconType != RE::MarkerIconTypes::kLocations || !statushud::CompassLocationNames()) return {};
    const auto ref = data.marketTarget.get();
    auto* marker = ref ? ref->GetMapMarkerData() : nullptr;
    if (!marker) return {};
    const char* name = marker->GetLocationName();
    return hudrules::LocationTitle(name ? name : "", !Undiscovered(data));
}

// The Full Screen Map's quest-door rule (QuestMarkerPresentation.h SelectIcon): a door route, or the target is a door.
bool QuestDoor(const RE::HUDMarkerData& data)
{
    if (data.markerIconType == RE::MarkerIconTypes::kQuestDoor) return true;
    const auto ref = data.marketTarget.get();
    const auto* base = ref ? ref->GetObjectReference() : nullptr;
    return base && base->GetFormType() == RE::ENUM_FORM_ID::kDOOR;
}

std::optional<FUSIONHUD_MarkerArea> Area(const RE::HUDMarkerData& marker)
{
    if (marker.markerIconType != RE::MarkerIconTypes::kQuest) return std::nullopt;
    const auto area = pull::MarkerArea(Handle(marker.marketTarget), static_cast<std::int32_t>(marker.markerIconType));
    return (area.set & FUSIONHUD_AREA_FOUND) && area.found ? std::optional{area} : std::nullopt;
}

double CompassBearing(double fromX, double fromY, double toX, double toY)
{
    const auto x = toX - fromX, y = toY - fromY;
    // FO4's unclamped angle differs from atan2 by one turn in the southwest quadrant.
    if (y != 0) return std::atan(x / y) + (y < 0 ? std::numbers::pi : 0);
    return x > 0 ? std::numbers::pi / 2 : x < 0 ? std::numbers::pi * 1.5 : 0;
}

const RE::HUDMarkerData& CompassData(void* marker)
{
    // The OG and AE 1.11.221 vtable getters read heading at D0 and type at DC.
    return *reinterpret_cast<const RE::HUDMarkerData*>(static_cast<const std::byte*>(marker) + 0xB8);
}

const void* World(const RE::TESObjectREFR* ref)
{
    const auto* cell = ref ? ref->GetParentCell() : nullptr;
    return cell && cell->IsExterior() ? cell->worldSpace : nullptr;
}

// bShowPowerArmorCompassMarker points at PlayerCharacter::hLastUsedPowerArmor (+0xD90 on OG 1.10.163 and AE 1.11.240:
// HUDDataModel::UpdateCompassModel, PlayerCharacter::RemoveLastUsedPowerArmor), which the save keeps.
bool PowerArmorShown()
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!player) return false;
    const auto armor = player->lastUsedPowerArmor.get();
    return hudrules::PowerArmorMarkerShown(RE::PowerArmor::PlayerInPowerArmor(), World(armor.get()), World(player));
}

bool CompassVisible(void* marker)
{
    if (!originalVisible(marker)) return false;
    if (settings::Standby()) return true;
    const auto& data = CompassData(marker);
    if (data.markerIconType == RE::MarkerIconTypes::kPowerArmor && statushud::CompassPowerArmor() && !PowerArmorShown()) return false;
    const auto area = Area(data);
    return !area || !area->inside;
}

// CanStickToSides: quest markers park at the view's ends, which hides where past them they are.
bool CompassSticks(void* marker) { return !pastView && originalSticks(marker); }

void StampDistance(RE::BSGFxShaderFXTarget* marker, const RE::HUDMarkerData& data)
{
    marker->SetMember("B21Distance", Scaleform::GFx::Value{data.distanceToPlayerSq >= 0 ? std::sqrt(double(data.distanceToPlayerSq)) : -1.0});
}

void StampActor(RE::BSGFxShaderFXTarget* marker, const RE::HUDMarkerData& data)
{
    StampDistance(marker, data);
    const auto target = data.marketTarget.get();
    auto* actor = target ? target->As<RE::Actor>() : nullptr;
    const char* name = actor ? actor->GetDisplayFullName() : nullptr;
    marker->SetMember("B21Name", Scaleform::GFx::Value{name ? name : ""});
    marker->SetMember("B21Level", Scaleform::GFx::Value{actor ? static_cast<double>(actor->GetLevel()) : -1.0});
}

// RelativeMarkerHeight is set by the engine for every type, locations too.
void StampHeight(RE::BSGFxShaderFXTarget* marker, const RE::HUDMarkerData& data)
{
    marker->SetMember("B21Height", Scaleform::GFx::Value{static_cast<double>(data.relativeMarkerHeight)});
}

void StampObjective(RE::BSGFxShaderFXTarget* marker, const RE::HUDMarkerData& data, bool quest)
{
    const auto objective = quest && statushud::CompassQuestLabels() ? statushud::CompassObjectiveFor(Handle(data.marketTarget))
                                                                     : statushud::CompassObjective{};
    marker->SetMember("B21QuestText", Scaleform::GFx::Value{objective.text.c_str()});
    marker->SetMember("B21QuestCount", Scaleform::GFx::Value{static_cast<double>(objective.count)});
}

void CompassSetData(RE::BSGFxShaderFXTarget* marker, const RE::HUDMarkerData& data)
{
    // Hints only: the markers stay exactly as FO4 (or FallUI) set them.
    if (settings::Standby()) return originalCompassData(marker, data);
    StampHeight(marker, data);
    // FO4 reuses a clip for any marker type, so each type also clears what the others stamped.
    // Allies and neutrals ride the engine's enemy markers; the status HUD reads the name to colour them.
    if (data.markerIconType == RE::MarkerIconTypes::kEnemy) {
        originalCompassData(marker, data);
        const std::string_view look = compass::MarkerLook(Handle(data.marketTarget));
        marker->SetMember("name", Scaleform::GFx::Value{look.data()});
        marker->SetMember("B21Pet", Scaleform::GFx::Value{compass::Pet(Handle(data.marketTarget))});
        marker->SetMember("B21MapSymbol", Scaleform::GFx::Value{""});
        StampObjective(marker, data, false);
        if (statushud::CompassEnemyLabels()) StampActor(marker, data);
        else if (look == "B21:Corpse") StampDistance(marker, data);
        return;
    }
    const bool quest = data.markerIconType == RE::MarkerIconTypes::kQuest || data.markerIconType == RE::MarkerIconTypes::kQuestDoor;
    marker->SetMember("B21MapSymbol", Scaleform::GFx::Value{MapSymbol(data).c_str()});
    marker->SetMember("B21Undiscovered", Scaleform::GFx::Value{Undiscovered(data)});
    marker->SetMember("B21LocationName", Scaleform::GFx::Value{LocationName(data).c_str()});
    StampObjective(marker, data, quest);
    marker->SetMember("B21MainQuest", Scaleform::GFx::Value{quest && statushud::MainQuestTarget(Handle(data.marketTarget))});
    marker->SetMember("name", Scaleform::GFx::Value{quest && QuestDoor(data) ? "B21:QuestDoor" : ""});
    const auto area = Area(data);
    const auto* player = RE::PlayerCharacter::GetSingleton();
    const bool stampDistance = statushud::AdvancedCompass() || data.markerIconType == RE::MarkerIconTypes::kPowerArmor ||
        (data.markerIconType == RE::MarkerIconTypes::kLocations && statushud::CompassLocationNames());
    if (!area || !player) {
        originalCompassData(marker, data);
        if (quest || stampDistance) StampDistance(marker, data);
        return;
    }
    const auto position = player->GetPosition();
    auto adjusted = data;
    const auto oldAngle = CompassBearing(position.x, position.y, data.markerLocation.x, data.markerLocation.y);
    const auto newAngle = CompassBearing(position.x, position.y, area->x, area->y);
    const auto distance = std::hypot(area->x - position.x, area->y - position.y);
    if (data.distanceToPlayerSq > 0) adjusted.heading = static_cast<float>(data.heading + newAngle - oldAngle);
    if (data.distanceToPlayerSq > 0) adjusted.markerDisplayDistance = static_cast<float>(
        std::max(0.0, distance - area->radius) * data.markerDisplayDistance / std::sqrt(data.distanceToPlayerSq));
    adjusted.distanceToPlayerSq = static_cast<float>(distance * distance);
    adjusted.markerLocation = {static_cast<float>(area->x), static_cast<float>(area->y), static_cast<float>(area->z)};
    originalCompassData(marker, adjusted);
    if (quest || stampDistance) StampDistance(marker, adjusted);
}

// The status HUD draws every in-world marker named here in place of FO4's: "B21:ActiveQuest[Door]:Main|Side" for quest
// targets, or "B21:<FO4 type>" for the player-set, companion, location and enemy markers (hudrules::FloatingMarker).
const char* FloatingLook(const RE::HUDMarkerData& data)
{
    using enum RE::MarkerIconTypes;
    const auto main = [&] { return statushud::MainQuestTarget(Handle(data.marketTarget)); };
    switch (data.markerIconType) {
    case kQuest: return main() ? "B21:ActiveQuest:Main" : "B21:ActiveQuest:Side";
    case kQuestDoor: return main() ? "B21:ActiveQuestDoor:Main" : "B21:ActiveQuestDoor:Side";
    case kRecon: return "B21:Recon";
    case kEnemyTargeted: return "B21:EnemyTargeted";
    case kPowerArmor: return "B21:PowerArmorLocMarker";
    case kPlayerSet: return "B21:PlayerSet";
    case kEnemy: return "B21:Enemy";
    case kLocations: return "B21:Location";
    case kDogmeat: return "B21:Dogmeat";
    case kTeammate: return "B21:Teammate";
    default: return "";
    }
}

void Stamp(RE::BSGFxShaderFXTarget* marker, const RE::HUDMarkerData& data)
{
    if (Area(data)) marker->SetMember("alpha", Scaleform::GFx::Value{0.0});
    marker->SetMember("name", Scaleform::GFx::Value{FloatingLook(data)});
    const auto text = data.markerIconType == RE::MarkerIconTypes::kQuest || data.markerIconType == RE::MarkerIconTypes::kQuestDoor ?
        statushud::FloatingObjectiveText(Handle(data.marketTarget)) : std::string{};
    marker->SetMember("B21ObjectiveText", Scaleform::GFx::Value{text.c_str()});
    // A quest marker on an actor shows QuestNPC, a mid-distance one QuestDistance.
    const auto target = data.marketTarget.get();
    marker->SetMember("B21Actor", Scaleform::GFx::Value{target && target->IsActor()});
    marker->SetMember("B21Hostile", Scaleform::GFx::Value{data.hostile});
    StampDistance(marker, data);
    // The native HUD projects its marker from this point itself.
    marker->SetMember("B21WorldX", Scaleform::GFx::Value{double(data.markerLocation.x)});
    marker->SetMember("B21WorldY", Scaleform::GFx::Value{double(data.markerLocation.y)});
    marker->SetMember("B21WorldZ", Scaleform::GFx::Value{double(data.markerLocation.z)});
}

// FO4 hides a quest marker past this distance and fades it on the way there. Raised only while the markers update, so
// another mod's value is left alone, and never below that value.
void UpdateFloatingAtDistance(void* floatingMarkers)
{
    auto* collection = RE::GameSettingCollection::GetSingleton();
    static RE::Setting* const limit = collection ? collection->GetSetting("fFloatQuestMarkerMaxDistance") : nullptr;
    const float own = limit ? limit->GetFloat() : 0.0F, wanted = statushud::QuestMarkerDistance();
    const bool raise = limit && wanted > own && !settings::Standby();
    if (raise) limit->SetFloat(wanted);
    originalUpdateFloating(floatingMarkers);
    if (raise) limit->SetFloat(own);
}

// The markers are stamped once the update has set them all: AE inlines the per-marker setter, so hooking it never ran
// there and every floating marker stayed FO4's. Same layout on OG and AE: the QuestMarker array at +0xF8 (count at
// +0x108), each marker's HUDMarkerData at +0xB0; a marker unused this frame is left with no icon type.
void UpdateFloating(void* floatingMarkers)
{
    UpdateFloatingAtDistance(floatingMarkers);
    if (settings::Standby()) return;
    const auto* base = static_cast<const std::byte*>(floatingMarkers);
    auto* const* markers = *reinterpret_cast<RE::BSGFxShaderFXTarget* const* const*>(base + 0xF8);
    const auto count = *reinterpret_cast<const std::uint32_t*>(base + 0x108);
    for (std::uint32_t i = 0; markers && i < count; ++i) {
        auto* marker = markers[i];
        if (!marker) continue;
        const auto& data = *reinterpret_cast<const RE::HUDMarkerData*>(reinterpret_cast<const std::byte*>(marker) + 0xB0);
        if (data.markerIconType != RE::MarkerIconTypes::kInvalid) Stamp(marker, data);
    }
}
}

void ReachPastView(bool on)
{
    if (!originalSticks || pastView == on) return;
    // The share of the view that other markers stay shown for (1.15). OG and AE both register it under this unrelated name.
    static auto* const share = RE::GetINISetting("fAestheticMaskTuningFactor:Interface");
    static float own{};
    if (!share) return;
    if (on) own = share->GetFloat();
    share->SetFloat(on ? 4.0F : own);
    pastView = on;
}

void Install()
{
    if (originalVisible) return;
    REL::Relocation<std::uintptr_t> table{RE::VTABLE::HUDCompassMarker[0]};
    ArmAndWrite(table, 2, originalVisible, &CompassVisible);
    ArmAndWrite(table, 4, originalSticks, &CompassSticks);
    const auto status = MH_Initialize();
    if (status != MH_OK && status != MH_ERROR_ALREADY_INITIALIZED) {
        spdlog::error("HUD markers: hook initialization failed");
        return;
    }
    const auto hook = [](REL::VariantID id, void* replacement, void** original, const char* name) {
        REL::Relocation<std::uintptr_t> address{id};
        auto* target = reinterpret_cast<void*>(address.address());
        if (MH_CreateHook(target, replacement, original) != MH_OK || MH_EnableHook(target) != MH_OK)
            spdlog::error("HUD markers: {} hook failed", name);
    };
    hook(ids::Markers::UpdateFloatingQuestMarkers, &UpdateFloating, reinterpret_cast<void**>(&originalUpdateFloating), "floating marker");
    hook(ids::Markers::SetCompassMarkerData, &CompassSetData, reinterpret_cast<void**>(&originalCompassData), "compass marker");
}
}
