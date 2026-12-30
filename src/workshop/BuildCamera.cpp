#include "pch.h"
#include "workshop/BuildCamera.h"
#include "workshop/ModifyBlueprint.h"
#include "workshop/ModifyReplace.h"
#include "workshop/Workshop.h"
#include "workshop/core/CameraRules.h"
#include "workshop/core/WorkshopRules.h"
#include "hud/Settings.h"
#include "hud/Keybinds.h"
#include "fusionui/fo4/MenuRefs.h"

#include <RE/B/BGSPrimitive.h>
#include <RE/E/ExtraLinkedRefChildren.h>
#include <RE/F/FreeCameraState.h>
#include <RE/C/ControlMap.h>
#include <RE/G/GridCellArray.h>
#include <RE/T/TES.h>
#include <RE/W/Workshop.h>
#include "fusionframework/Hooks.h"
#include <atomic>
#include <chrono>
#include <mutex>
#include <numbers>

namespace fusionhud::workshop::camera {
namespace {
using namespace modify;
namespace menurefs = fusionui::fo4::menurefs;
using Clock = std::chrono::steady_clock;
using Rotation = void (*)(const RE::FreeCameraState*, RE::NiQuaternion&);
using Translation = void (*)(const RE::FreeCameraState*, RE::NiPoint3&);
using Update = void (*)(RE::FreeCameraState*, RE::BSTSmartPointer<RE::TESCameraState>&);
using EyeVector = void (*)(const RE::PlayerCharacter*, RE::NiPoint3&, RE::NiPoint3&, bool);
using MenuInput = void (*)(RE::MenuControls*, const RE::InputEvent*);
using Place = bool (*)(const RE::Workshop::ContextData&);
Rotation originalRotation{};
Translation originalTranslation{};
Update originalUpdate{};
EyeVector originalEyeVector{};
MenuInput originalMenuInput{};
Place originalPlace{};

Restoration restoration;
RE::BSTSmartPointer<RE::BSInputEnableLayer> inputLayer;
RE::ObjectRefHandle workshop;
RE::TESObjectCELL* playerCell{};
RE::TESWorldSpace* world{};
Point anchorPosition, anchorAngle, position, lastSafe;
struct Area {
    RE::ObjectRefHandle trigger;
    Point position, angle, radii;
    std::uint16_t scale{};
    RE::BGSPrimitive::PRIMITIVE_TYPE type{};
};
std::vector<Area> areas;
std::vector<BuildVolume> volumes;
BuildVolume room;  // where the camera may fly
RE::BSTPoint2<float> rotation;
CameraSession session;
std::atomic<std::uint64_t> generation{};
std::atomic<std::uint32_t> workshopID{};
std::atomic_bool active{};
// Place Everywhere's on / off key, which the camera's keys leave to it.
std::atomic_uint32_t placeTaken{};
std::atomic_bool menuControls{};
std::atomic_bool enabled{};
std::atomic_bool fastToggles{true};
auto lastUpdate = Clock::now();

struct Input {
    bool forward{}, back{}, left{}, right{}, up{}, down{}, fast{};
    float stickX{}, stickY{}, lookX{}, lookY{}, mouseX{}, mouseY{};
};
Input input;
std::mutex inputMutex;

Point Convert(const RE::NiPoint3& point) { return {point.x, point.y, point.z}; }
RE::NiPoint3 Convert(Point point) { return {point.x, point.y, point.z}; }
bool Same(Point a, Point b) { return a.x == b.x && a.y == b.y && a.z == b.z; }

void ClearInput()
{
    const std::lock_guard lock(inputMutex);
    input = {.fast = input.fast && fastToggles};
}

void Stop(std::string_view reason = "requested")
{
    if (active) spdlog::info("workshop camera: stopped ({})", reason);
    active = false;
    menuControls = false;
    {
        const std::lock_guard lock(inputMutex);
        input = {};
    }
    const auto failures = restoration.Restore();
    if (failures) spdlog::error("workshop camera: {} restoration operations failed", failures);
}

// Every enabled WorkshopLinkedPrimitive child: FO4's build area is all of them together.
bool ReadVolumes(RE::TESObjectREFR& ref)
{
    areas.clear();
    volumes.clear();
    static auto* keyword = RE::TESForm::GetFormByID<RE::BGSKeyword>(0x0B91E6);  // WorkshopLinkedPrimitive
    auto* children = ref.extraList ? ref.extraList->GetByType<RE::ExtraLinkedRefChildren>() : nullptr;
    if (!keyword || !children) return false;
    for (const auto& child : children->linkedChildren) {
        if (child.keyword != keyword) continue;
        const auto trigger = child.REFR.get();
        auto* primitive = trigger && !trigger->IsDisabled() && trigger->extraList ? trigger->extraList->GetPrimitive() : nullptr;
        if (!primitive) continue;
        const auto shape = primitive->type.get();
        if (shape != RE::BGSPrimitive::PRIMITIVE_TYPE::kBox &&
            shape != RE::BGSPrimitive::PRIMITIVE_TYPE::kSphere &&
            shape != RE::BGSPrimitive::PRIMITIVE_TYPE::kEllipsoid) continue;
        RE::NiMatrix3 matrix;
        matrix.FromEulerAnglesXYZ(trigger->data.angle);
        const float scale = trigger->refScale * 0.01F;
        BuildVolume volume;
        volume.center = Convert(trigger->GetPosition());
        volume.radii = {primitive->radii.x * scale, primitive->radii.y * scale, primitive->radii.z * scale};
        // The rows are the box's own axes, as TESObjectREFR::IsLocationInsidePrimitive reads them.
        for (int axis = 0; axis < 3; ++axis) volume.axes[axis] = {matrix.entry[axis].x, matrix.entry[axis].y, matrix.entry[axis].z};
        volume.shape = shape == RE::BGSPrimitive::PRIMITIVE_TYPE::kBox ? VolumeShape::Box : VolumeShape::Ellipsoid;
        if (!Valid(volume, 1) || !RE::Workshop::IsLocationWithinBuildableArea(ref, Convert(volume.center))) continue;
        volumes.push_back(volume);
        areas.push_back({trigger->GetHandle(), Convert(trigger->GetPosition()), Convert(trigger->data.angle),
            Convert(primitive->radii), trigger->refScale, shape});
    }
    return !volumes.empty();
}

std::string_view AreaFailure()
{
    if (areas.empty()) return "build area unavailable";
    for (const auto& area : areas) {
        const auto trigger = area.trigger.get();
        const auto* primitive = trigger && trigger->extraList ? trigger->extraList->GetPrimitive() : nullptr;
        if (!trigger || !primitive) return "build area unavailable";
        if (primitive->type != area.type || trigger->refScale != area.scale ||
            !Same(area.position, Convert(trigger->GetPosition())) || !Same(area.angle, Convert(trigger->data.angle)) ||
            !Same(area.radii, Convert(primitive->radii))) return "build area changed";
        if (trigger->IsDisabled()) return "workshop references disabled";
    }
    return {};
}

std::string_view SessionFailure()
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    const auto ref = workshop.get();
    auto* ui = RE::UI::GetSingleton();
    if (!ref) return "build area unavailable";
    if (const auto failure = AreaFailure(); !failure.empty()) return failure;
    if (ref->IsDisabled()) return "workshop references disabled";
    if (!player || player->lifeState != 0) return "player unavailable or dead";
    if (!playerCell || player->parentCell != playerCell || playerCell->worldSpace != world || !playerCell->IsAttached())
        return "player cell or worldspace changed";
    if (!player->Get3D()) return "player 3D unavailable";
    if (!Same(anchorPosition, Convert(ref->GetPosition())) || !Same(anchorAngle, Convert(ref->data.angle)))
        return "workshop anchor changed";
    if (!ui || !menurefs::IsOpen<RE::WorkshopMenu>()) return "workshop menu closed";
    if (!Active()) return "FO4's workshop menu is up";
    return {};
}
bool ValidSession() { return SessionFailure().empty(); }

// The grid moves only with the player's cell, and leaving that ends the session.
std::optional<GroundArea> LoadedGround()
{
    const auto* tes = RE::TES::GetSingleton();
    const auto* grid = tes && world ? tes->gridCells : nullptr;
    if (!grid) return std::nullopt;
    constexpr float kCell = 4096;
    const auto half = static_cast<std::int32_t>(grid->dimension / 2);
    return GroundArea{(grid->centerX - half) * kCell, (grid->centerY - half) * kCell,
        (grid->centerX + half + 1) * kCell, (grid->centerY + half + 1) * kCell};
}

bool Owns(const RE::FreeCameraState* state)
{
    auto* camera = RE::PlayerCamera::GetSingleton();
    return active && camera && camera->currentState.get() == state &&
        camera->GetState<RE::FreeCameraState>().get() == state;
}

void GetRotation(const RE::FreeCameraState* state, RE::NiQuaternion& result)
{
    if (Owns(state)) const_cast<RE::FreeCameraState*>(state)->rotation = rotation;
    originalRotation(state, result);
}

void GetTranslation(const RE::FreeCameraState* state, RE::NiPoint3& result)
{
    if (Owns(state)) {
        if (const auto constrained = ConstrainCamera(room, position)) lastSafe = *constrained;
        position = lastSafe;
        const_cast<RE::FreeCameraState*>(state)->translation = Convert(lastSafe);
    }
    originalTranslation(state, result);
}

void GetEyeVector(const RE::PlayerCharacter* player, RE::NiPoint3& origin, RE::NiPoint3& direction, bool offset)
{
    if (player == RE::PlayerCharacter::GetSingleton() &&
        (replace::PinnedEye(origin, direction) || blueprint::PinnedEye(origin, direction))) return;
    auto* camera = RE::PlayerCamera::GetSingleton();
    const auto free = camera ? camera->GetState<RE::FreeCameraState>() : nullptr;
    if (player == RE::PlayerCharacter::GetSingleton() && free && Owns(free.get()) && ValidSession()) {
        RE::NiQuaternion quaternion;
        free->GetRotation(quaternion);
        if (const auto axes = CameraAxes({quaternion.w, quaternion.x, quaternion.y, quaternion.z})) {
            free->GetTranslation(origin);
            direction = Convert(axes->forward);
            return;
        }
    }
    originalEyeVector(player, origin, direction, offset);
}

bool PlaceCurrentReference(const RE::Workshop::ContextData& context)
{
    if (!active) return originalPlace(context);
    if (!ValidSession()) { Stop(); return false; }
    const auto ref = workshop.get();
    const auto* data = RE::Workshop::GetCurrentPlacementItemData();
    const auto item = data ? data->placementItem.get() : nullptr;
    if (item && (!Contains(volumes, Convert(item->GetPosition())) ||
        !RE::Workshop::IsLocationWithinBuildableArea(*ref, item->GetPosition()))) {
        spdlog::info("workshop camera: rejected placement outside workshop {:08X}", ref->GetFormID());
        return false;
    }
    RE::Workshop::ContextData cameraContext = context;
    GetEyeVector(RE::PlayerCharacter::GetSingleton(), cameraContext.lookPos, cameraContext.lookDir, false);
    return originalPlace(cameraContext);
}

void CameraUpdate(RE::FreeCameraState* state, RE::BSTSmartPointer<RE::TESCameraState>& next)
{
    if (!active) { originalUpdate(state, next); return; }
    if (!Owns(state)) { Stop("free-camera ownership lost"); return; }
    if (const auto reason = SessionFailure(); !reason.empty()) { Stop(reason); return; }
    const auto now = Clock::now();
    float seconds = std::chrono::duration<float>(now - lastUpdate).count();
    lastUpdate = now;
    Input motion;
    {
        const std::lock_guard lock(inputMutex);
        motion = input;
        input.mouseX = input.mouseY = 0;
    }
    const auto* main = RE::Main::GetSingleton();
    // A key held as a panel opened would keep flying: its release goes to the panel.
    if ((main && main->freezeTime) || PanelOpen()) { seconds = 0; ClearInput(); }
    rotation.y += motion.mouseX * 0.003F + motion.lookX * std::min(seconds, 0.1F) * 2;
    const auto* invert = RE::GetINISetting("bInvertYValues:Controls");
    rotation.x = LookPitch(rotation.x, motion.mouseY, motion.lookY, seconds,
        invert && invert->GetType() == RE::Setting::SETTING_TYPE::kBinary && invert->GetBinary());
    RE::NiQuaternion quaternion;
    GetRotation(state, quaternion);
    if (const auto axes = CameraAxes({quaternion.w, quaternion.x, quaternion.y, quaternion.z}))
        position = AdvanceCamera(position, *axes,
            {float(motion.right) - float(motion.left) + motion.stickX,
             float(motion.forward) - float(motion.back) + motion.stickY, float(motion.up) - float(motion.down)},
            seconds, motion.fast ? 900.0F : 300.0F);
    // FreeCameraState::Update reads these virtual getters before writing the rendered transform.
    // Its own input stays disabled; the getters replace its raw gameplay movement with our owned input.
    state->inputEventHandlingEnabled = true;
    originalUpdate(state, next);
    state->inputEventHandlingEnabled = false;
}

void Queue(bool overhead)
{
    const auto epoch = generation.load();
    const auto id = workshopID.load();
    if (auto* tasks = F4SE::GetTaskInterface()) tasks->AddTask([epoch, id, overhead] {
        if (session.Accepts(id, epoch)) { if (overhead) Overhead(); else Toggle(); }
    });
}

bool CameraKey(const RE::ButtonEvent& button, const char* id)
{
    const auto taken = placeTaken.load();
    return keybinds::Is(button, id) && !(taken && button.device == RE::INPUT_DEVICE::kKeyboard && static_cast<std::uint32_t>(button.idCode) == taken);
}

// Alt and Ctrl come as their left or right key too.
bool HeldKey(const RE::ButtonEvent& button, const char* id)
{
    if (keybinds::Is(button, id)) return true;
    if (button.device != RE::INPUT_DEVICE::kKeyboard) return false;
    const auto key = keybinds::Key(id).first;
    const auto code = static_cast<int>(button.idCode);
    return (key == VK_MENU && (code == VK_LMENU || code == VK_RMENU)) || (key == VK_CONTROL && (code == VK_LCONTROL || code == VK_RCONTROL)) ||
           (key == VK_SHIFT && (code == VK_LSHIFT || code == VK_RSHIFT));
}

bool ReadInput(const RE::InputEvent& event)
{
    const auto* button = event.As<RE::ButtonEvent>();
    const auto code = button ? static_cast<std::uint32_t>(std::to_underlying(button->GetBSButtonCode())) : 0;
    const bool fo76Camera = button && Active() && keybinds::Is(*button, "buildCameraAltKey");
    const bool toggleKey = button && CameraKey(*button, "buildCameraKey"), skyKey = button && CameraKey(*button, "buildSkyCameraKey");
    const bool cameraButton = toggleKey || skyKey || fo76Camera;
    // The build menu stays open under the console, so its keys (V among them) would be taken from the typing.
    if (Blocked()) {
        if (cameraButton && button->QJustPressed()) spdlog::info("workshop camera: key {:X} ignored; a menu is over the workshop", code);
        return false;
    }
    if (button) {
        // By default Back toggles the camera on a pad; R3 is the workshop's Build / Modify switch, so the overhead view is keyboard-only.
        if (cameraButton) {
            if (button->QJustPressed()) Queue(skyKey && !toggleKey && !fo76Camera);
            return true;
        }
        if (active && Active() && CameraKey(*button, "buildCameraControlsKey")) {
            if (button->QJustPressed()) {
                const auto id = workshopID.load();
                const auto epoch = generation.load();
                F4SE::GetTaskInterface()->AddTask([id, epoch] { if (session.Accepts(id, epoch)) ToggleControls(); });
            }
            return true;
        }
        // R3 has no workshop binding, so it maps to gameplay's Sneak, which this camera's movement lock disables; the
        // Build / Modify switch is taken here instead.
        if (active && Active() && event.device == RE::INPUT_DEVICE::kGamepad && keybinds::Is(*button, "workshopModeKey")) {
            if (button->QReleased()) SwitchMode();
            return true;
        }
        if (!active || menuControls || PanelOpen()) return false;
        const std::lock_guard lock(inputMutex);
        bool* held{};
        if (event.device == RE::INPUT_DEVICE::kKeyboard) {
            const auto* map = RE::ControlMap::GetSingleton();
            if (map) {
                for (const auto& [name, motion] : {std::pair{"Forward", &input.forward}, {"Back", &input.back},
                         {"StrafeLeft", &input.left}, {"StrafeRight", &input.right}, {"Sprint", &input.fast}}) {
                    const auto mapped = map->GetMappedKey(name, RE::INPUT_DEVICE::kKeyboard);
                    if (mapped != RE::ControlMap::kInvalid && (code == mapped ||
                        (mapped == VK_SHIFT && (code == VK_LSHIFT || code == VK_RSHIFT)))) {
                        held = motion;
                        break;
                    }
                }
            }
        }
        if (!held) {
            if (HeldKey(*button, "buildCameraRiseKey")) held = &input.up;
            else if (HeldKey(*button, "buildCameraFallKey")) held = &input.down;
            else if (keybinds::Is(*button, "buildCameraFastKey")) held = &input.fast;
        }
        if (held) {
            *held = held == &input.fast ? FastAfter(input.fast, fastToggles, button->QPressed(), button->QJustPressed()) : button->QPressed();
            // Shift pressed in the menu and let go in the camera: the workshop menu must see it come up.
            return held != &input.fast || event.device != RE::INPUT_DEVICE::kKeyboard || button->QPressed();
        }
    } else if (active && !menuControls && !PanelOpen()) {
        const std::lock_guard lock(inputMutex);
        if (const auto* mouse = event.As<RE::MouseMoveEvent>()) {
            input.mouseX += mouse->mouseInputX;
            input.mouseY += mouse->mouseInputY;
            return true;
        }
        if (const auto* stick = event.As<RE::ThumbstickEvent>()) {
            if (stick->idCode == RE::ThumbstickEvent::kLeft) {
                input.stickX = stick->xValue; input.stickY = stick->yValue;
            } else {
                input.lookX = stick->xValue; input.lookY = stick->yValue;
            }
            return true;
        }
    }
    return false;
}

void HandleMenuInput(RE::MenuControls* receiver, const RE::InputEvent* head)
{
    for (auto* event = head; event; event = event->next) {
        // With FO4's own menu up, View is the pad's only way out of the workshop.
        if (!enabled || workshopID == 0 || !Active()) {
            const auto* button = event->As<RE::ButtonEvent>();
            if (button && button->QJustPressed() && Active() && event->device == RE::INPUT_DEVICE::kKeyboard && keybinds::Is(*button, "buildCameraAltKey"))
                spdlog::info("workshop camera: V ignored; enabled={} workshop={:08X}", enabled.load(), workshopID.load());
            continue;
        }
        if (ReadInput(*event))
            const_cast<RE::InputEvent*>(event)->handled = RE::InputEvent::HANDLED_RESULT::kStop;
    }
    originalMenuInput(receiver, head);
}

// Place Everywhere (place.dll) turns its mode on and off with [keys] main in its place.ini, F8 unless set there, and only
// when [main] togglable is set; it reads the key before the game does, so a camera key on it would fire both.
std::uint32_t PlaceEverywhereToggleKey()
{
    if (!GetModuleHandleW(L"place.dll")) return 0;
    const auto ini = std::filesystem::absolute("Data/F4SE/Plugins/place.ini");
    if (GetPrivateProfileIntW(L"main", L"togglable", 0, ini.c_str()) == 0) return 0;
    wchar_t key[16]{};
    GetPrivateProfileStringW(L"keys", L"main", L"0x77", key, static_cast<DWORD>(std::size(key)), ini.c_str());
    return static_cast<std::uint32_t>(std::wcstoul(key, nullptr, 0));
}

class Watch final : public RE::BSTEventSink<RE::Workshop::WorkshopModeEvent>,
                    public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
public:
    RE::BSEventNotifyControl ProcessEvent(const RE::Workshop::WorkshopModeEvent& event,
        RE::BSTEventSource<RE::Workshop::WorkshopModeEvent>*) override
    {
        if (active) spdlog::info("workshop camera: workshop event start={} workshop={:08X}",
            event.start, event.workshop ? event.workshop->GetFormID() : 0);
        Reset();
        if (event.start && event.workshop) {
            workshop = event.workshop->GetHandle();
            workshopID = event.workshop->GetFormID();
            generation = session.Begin(workshopID);
            const auto config = settings::Effective();
            enabled = config->GetBool("Workshop", "bBuildCamera", true);
            fastToggles = config->GetBool("Workshop", "bBuildCameraFastToggle", true);
            placeTaken = PlaceEverywhereToggleKey();
            for (const auto* id : {"buildCameraKey", "buildSkyCameraKey", "buildCameraControlsKey"})
                if (const auto key = static_cast<std::uint32_t>(keybinds::Key(id).first); placeTaken && key == placeTaken)
                    spdlog::info("workshop camera: key {:X} is Place Everywhere's on / off key; the camera leaves it", key);
        }
        return RE::BSEventNotifyControl::kContinue;
    }
    RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event,
        RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
    {
        // Only the workshop-mode end resets the session: a quick exit and re-entry delivers the old menu's close after
        // the new session's start, which would leave the camera disabled for the whole visit.
        if (!event.opening && event.menuName == RE::WorkshopMenu::MENU_NAME) Stop("menu closed");
        else if (active && event.opening && event.menuName != RE::WorkshopMenu::MENU_NAME) {
            // Stopping for the scrap confirm would put the eye back on the player while it asks, moving the workshop's
            // pick (what its accept scraps) off the object the camera aimed at.
            if (OnlyCoversWorkshop(event.menuName.c_str())) {
                ClearInput();
                return RE::BSEventNotifyControl::kContinue;
            }
            auto menu = menurefs::Get(event.menuName);
            if (menu && menu->menuFlags.any(RE::UI_MENU_FLAGS::kPausesGame, RE::UI_MENU_FLAGS::kUsesMenuContext,
                RE::UI_MENU_FLAGS::kUsesCursor)) {
                spdlog::info("workshop camera: competing menu {} opened", event.menuName.c_str());
                Stop("competing menu");
            }
        }
        return RE::BSEventNotifyControl::kContinue;
    }
};
Watch watch;
}

void Reset()
{
    Stop("session reset");
    generation = session.End();
    workshopID = 0;
    workshop = {};
    areas.clear();
    volumes.clear();
    playerCell = nullptr;
    world = nullptr;
    enabled = false;
}

void BeforeSave()
{
    Stop("save requested");
    generation = session.Begin(workshopID);
}

bool Toggle()
{
    if (active) { Stop("camera toggle"); return true; }
    const auto refuse = [](std::string_view reason) { spdlog::info("workshop camera: not started ({})", reason); return false; };
    const auto ref = workshop.get();
    auto* player = RE::PlayerCharacter::GetSingleton();
    auto* camera = RE::PlayerCamera::GetSingleton();
    if (!enabled || !ref || !player || !player->parentCell || !camera || !camera->currentState) return refuse("no workshop, player or camera");
    if (!ReadVolumes(*ref)) return refuse("the workshop has no build volume");
    const auto oldState = camera->currentState;
    if (oldState->id != RE::CameraStates::kFirstPerson && oldState->id != RE::CameraStates::k3rdPerson) return refuse("the camera is not first or third person");
    auto free = camera->GetState<RE::FreeCameraState>();
    if (!free) return refuse("no free camera state");
    playerCell = player->parentCell;
    world = playerCell->worldSpace;
    anchorPosition = Convert(ref->GetPosition());
    anchorAngle = Convert(ref->data.angle);
    if (const auto failure = SessionFailure(); !failure.empty()) return refuse(failure);
    const auto oldPosition = free->translation;
    const auto oldRotation = free->rotation;
    const auto oldInput = free->inputEventHandlingEnabled;
    restoration.Add([camera, free, oldState, oldPosition, oldRotation, oldInput] {
        if (RE::PlayerCamera::GetSingleton() != camera) return;
        if (camera->currentState.get() == free.get()) {
            camera->ToggleFreeCameraMode(false);
            camera->SetState(oldState.get());
        }
        free->translation = oldPosition;
        free->rotation = oldRotation;
        free->inputEventHandlingEnabled = oldInput;
    });
    camera->ToggleFreeCameraMode(false);
    if (camera->currentState.get() != free.get()) { Stop(); return refuse("the free camera did not switch on"); }
    room = CameraRoom(volumes, LoadedGround());
    const auto constrained = ConstrainCamera(room, Convert(free->translation));
    if (!constrained) { Stop(); return refuse("no room for the camera"); }
    auto* manager = RE::BSInputEnableManager::GetSingleton();
    if (!manager || !manager->AllocateNewLayer(inputLayer, "FusionHUDBuildCamera") || !inputLayer) { Stop(); return false; }
    restoration.Add([] { inputLayer.reset(); });
    // WorkshopMenu hides itself (exiting workshop mode) when a non-menu sender disables movement.
    for (const auto flag : {RE::UserEvents::USER_EVENT_FLAG::kMovement, RE::UserEvents::USER_EVENT_FLAG::kLooking,
        RE::UserEvents::USER_EVENT_FLAG::kWheelZoom})
        manager->EnableUserEvent(inputLayer->layerID, flag, false, RE::UserEvents::SENDER_ID::kMenu);
    position = lastSafe = *constrained;
    rotation = free->rotation;
    free->translation = Convert(position);
    free->inputEventHandlingEnabled = false;
    lastUpdate = Clock::now();
    ClearInput();
    active = true;
    spdlog::info("workshop camera: started at workshop {:08X}; {} build volumes", ref->GetFormID(), volumes.size());
    return true;
}

bool Overhead()
{
    if (!active && !Toggle()) return false;
    const auto inside = ConstrainCamera(volumes, position);
    const auto nearest = inside ? std::ranges::find_if(volumes, [&](const BuildVolume& box) { return Contains(box, *inside); }) : volumes.end();
    if (nearest == volumes.end()) return false;
    const auto target = ConstrainCamera(room, ToWorld(*nearest, {0, 0, nearest->radii.z + kCameraHeadroom - 64}));
    if (!target) return false;
    position = lastSafe = *target;
    rotation.x = std::numbers::pi_v<float> / 2 - 0.001F;
    ClearInput();
    return true;
}

bool IsActive() { return active; }
bool ToggleControls()
{
    if (!active || !Active()) return false;
    menuControls = !menuControls.load();
    ClearInput();
    return true;
}
bool MenuControlsActive() { return active && menuControls; }
void UseCameraControls() { menuControls = false; ClearInput(); }

bool Install()
{
    static bool installed{};
    if (installed) return true;
    auto* ui = RE::UI::GetSingleton();
    auto* controls = RE::MenuControls::GetSingleton();
    if (!ui || !controls) return false;
    if (!fusionframework::hooks::Install(
            {RE::ID::Workshop::PlaceCurrentReference, reinterpret_cast<void*>(PlaceCurrentReference), reinterpret_cast<void**>(&originalPlace)},
            "workshop camera")) return false;
    REL::Relocation<std::uintptr_t> freeTable{RE::VTABLE::FreeCameraState[0]};
    ArmAndWrite(freeTable, 0xB, originalUpdate, CameraUpdate);
    ArmAndWrite(freeTable, 0xC, originalRotation, GetRotation);
    ArmAndWrite(freeTable, 0xD, originalTranslation, GetTranslation);
    REL::Relocation<std::uintptr_t> playerTable{RE::VTABLE::PlayerCharacter[0]};
    ArmAndWrite(playerTable, 0xE7, originalEyeVector, GetEyeVector);
    REL::Relocation<std::uintptr_t> inputTable{*reinterpret_cast<std::uintptr_t*>(controls)};
    ArmAndWrite(inputTable, 0, originalMenuInput, HandleMenuInput);
    RE::Workshop::RegisterForWorkshopModeEvent(&watch);
    ui->RegisterSink<RE::MenuOpenCloseEvent>(&watch);
    installed = true;
    return true;
}
}
