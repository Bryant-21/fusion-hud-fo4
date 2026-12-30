#include "pch.h"
#include "GameIDs.h"
#include "core/PathText.h"
#include "fusionui/fo4/MenuRefs.h"
#include "fusionui/UiColors.h"
#include "hud/Keybinds.h"
#include "hud/Pull.h"
#include "hud/Settings.h"
#include "hud/Style.h"
#include "hud/UiText.h"
#include "lists/Typing.h"
#include "lockterm/Stock.h"
#include "lockterm/core/TerminalColor.h"
#include "pipboy/Parts.h"
#include "pipboy/Scaleform.h"
#include "pipboy/core/QuickBoyRules.h"
#include "RE/H/HUDMenuUtils.h"
#include "hud/InputHandlers.h"
#include <RE/B/BSModelDB.h>
#include <RE/B/BSGeometry.h>
#include <RE/I/Interface3D.h>
#include <RE/P/PowerArmorGeometry.h>
#include <Scaleform/G/GFx_Viewport.h>
#include <MinHook.h>
#include <atomic>
#include <chrono>
#include <cstring>
#include <optional>

namespace fusionhud::pipboy::quickboy {
namespace {
using Value = Scaleform::GFx::Value;
using Manager = RE::PipboyManager;
using Renderer = RE::Interface3D::Renderer;
using Clock = std::chrono::steady_clock;
namespace menurefs = fusionui::fo4::menurefs;
namespace settings = fusionhud::settings;
constexpr auto kBackground = "FusionHUDQuickBoyBackground";
constexpr auto kRenderer = kFlatRenderer;
constexpr auto kTerminal = "TerminalMenu";  // the menu, and a terminal's own screen
constexpr auto kProjectionRenderer = "FusionHUDQuickBoyProjection";
constexpr auto kOwnScreen = "Fusion/QuickBoyScreen.nif";
State state;
Settings options;
bool installed{}, movieReady{}, warnedMissing{}, presented{};
// A holotape game draws only on the wrist Pip-Boy's screen (blank on the flat one): Play in the flat view raises the arm
// for it, unsaved, and starts the tape once the arm is up; the saved view returns when the game's menu closes.
RE::BGSNote* pendingTape{};
bool armForTape{};
// The view switched to while FusionHUD.toml could not be written: it holds over the file's for the session.
std::optional<bool> unsavedView;
Clock::time_point settingsRead{}, raisingStarted{};
float closingFor{};
RE::NiPointer<RE::NiNode> screen;
RE::BSGeometry* screenSurface{};
RE::NiTransform surfaceBase;
RE::NiAVObject* screenBackdrop{};
RE::NiTransform backdropBase;
RE::NiAVObject* screenShade{};
RE::NiTransform shadeBase;
RE::NiAVObject* screenSolid{};

using ManagerFn = void (*)(Manager*);
ManagerFn originalShader{}, originalInit{}, originalRefresh{}, originalRaise{}, originalOpenEvent{}, originalCloseEvent{};
void (*originalLower)(Manager*, Manager::LOWER_REASON){};
RE::ImageSpaceModifierInstanceForm* (*originalBlur)(const RE::BSFixedString&){};
void (*originalOpen)(Manager*, const RE::BSFixedString&){};
void (*originalClose)(Manager*, bool){};
void (*originalHolotape)(Manager*, RE::BGSNote*, bool){};
void (*originalCursor)(Manager*, bool){};
void (*originalAdd)(Manager*, RE::IMenu&, const RE::NiRect<float>&, const RE::NiRect<float>&){};
Renderer* (*originalRenderer)(const RE::BSFixedString&){};
void (*originalDrawModel)(Renderer*, RE::NiAVObject*, RE::ShadowSceneNode*, RE::NiCamera*, std::uint32_t, bool, bool, bool){};
void (*originalWorldPoint)(Renderer*, RE::NiPoint3&, RE::NiPoint2&, float, bool){};
void (*originalPostFX)(Renderer*){};
// The pass makes the picture grey and multiplies it by one color; render thread: ours for the screen being drawn, if any.
std::optional<std::uint32_t> passColor;
std::atomic<std::uint32_t> crtColor{0xFFFFFF};
// The open terminal's [Terminals] color with kOwnColor's bit, 0 without one, and whether the terminal is on the Pip-Boy.
constexpr std::uint32_t kOwnColor = 1U << 24;
std::atomic<std::uint32_t> terminalColor{};
std::atomic<bool> terminalOnPipboy{};
void (*originalStartCamera)(RE::PlayerCamera*, bool){};
void (*originalStopCamera)(RE::PlayerCamera*){};
bool (*originalAction)(RE::PlayerControls*, RE::DEFAULT_OBJECT, RE::ActionInput::ACTIONPRIORITY){};
void (*originalEquip)(RE::Actor*, bool){};
using Message = RE::UI_MESSAGE_RESULTS (*)(RE::IMenu*, RE::UIMessage&);
Message originalMessage{}, originalHolotapeMessage{}, originalTerminalMessage{};
void (*originalButton)(RE::BSInputEventUser*, const RE::ButtonEvent*){};
void (*originalAdvance)(RE::PipboyMenu*, float, std::uint64_t){};
void (*originalRemoved)(RE::PipboyMenu*){};
bool (*originalScreenParams)(RE::ImageSpaceEffectPipboyScreen*, RE::ImageSpaceEffectParam*){};
bool (*originalScreenQuads)(RE::GameMenuBase*){};
RE::BSEventNotifyControl (*originalGraph)(Manager*, const RE::BSAnimationGraphEvent&,
    RE::BSTEventSource<RE::BSAnimationGraphEvent>*){};

struct SavedView {
    RE::PipboyMenu* menu{};
    RE::NiRect<float> normal{}, power{};
    RE::BSFixedString renderer;
    Value filters;
    RE::UIShaderColors shader;
    RE::HUDColorTypes colorType{}, backgroundType{};
    bool hadFilter{}, applied{}, customRendering{};
    RE::NiPoint3 itemPosition;
    float itemScale{};
    bool itemScreenCoords{};
};
SavedView saved;

std::string KeyName(int key)
{
    if (!key) return fusionhud::i18n::Text("$FusionHUD_Unbound", "Unbound");
    const auto scan = MapVirtualKeyExW(key, MAPVK_VK_TO_VSC_EX, GetKeyboardLayout(0));
    const auto parameter = static_cast<LONG>((scan & 0xFF) << 16 | (scan & 0xFF00 ? 1 << 24 : 0));
    char name[128]{};
    if (GetKeyNameTextA(parameter, name, sizeof(name))) return name;
    return std::to_string(key);
}

bool OtherProvider()
{
    return GetModuleHandleW(L"BakaFullscreenPipboy.dll") != nullptr ||
        F4SE::GetPluginInfo("BakaFullscreenPipboy") != nullptr;
}

void ReadSettings()
{
    if (Clock::now() < settingsRead) return;
    options = Settings::FromConfig(*settings::Effective());
    options.key = keybinds::Key("quickBoyViewKey").first;
    options.controller = options.controller && keybinds::Pad("quickBoyViewKey") != keybinds::kNoPad;
    if (unsavedView) options.preferred = *unsavedView;
    settingsRead = Clock::now() + std::chrono::seconds(1);
}

// A view switch stops for nothing: a half-done one leaves the Pip-Boy between the arm and the flat view.
void Persist(bool quick)
{
    const bool saved = settings::Update([quick](fusionframework::config::Document& doc) { doc.Set("QuickBoy", "bOpenInQuickBoy", quick); });
    if (!saved) spdlog::error("Quick-Boy: could not persist view in {}; it holds for this session", pathtext::Utf8(settings::Path()));
    unsavedView = saved ? std::nullopt : std::optional{quick};
    options.preferred = quick;
}

void Queue(const char* menu, RE::UI_MESSAGE_TYPE type)
{
    if (auto* queue = RE::UIMessageQueue::GetSingleton()) queue->AddMessage(menu, type);
}

void ClearCursor()
{
    if (auto* cursor = RE::MenuCursor::GetSingleton()) cursor->ClearConstraints();
}

Renderer* FlatRenderer()
{
    return originalRenderer ? originalRenderer(kRenderer) : nullptr;
}

// Inventory3DManager lights only the renderer current at its first model load (addedLightsToScene), and
// the Pip-Boy item list never resets that flag, so a view switch moves the lights. They leave the old
// renderer because closing the Pip-Boy clears only the current one, and the next load would add a second set.
void MoveItemLights(RE::Inventory3DManager& items, Renderer* from, Renderer* to)
{
    if (!to || to == from) return;
    to->Offscreen_ClearLights();
    if (from) {
        for (const auto& params : from->offscreenLights)
            if (const auto* light = params.light.get())
                to->Offscreen_AddLight(light->local.translate, light->diff, light->spec, light->dimmer);
        from->Offscreen_ClearLights();
    }
    items.addedLightsToScene = !to->offscreenLights.empty();
}

Renderer* PreviewRenderer(Renderer* renderer)
{
    if (renderer->name != kRenderer) return nullptr;
    auto* projection = originalRenderer(kProjectionRenderer);
    return projection && projection->pipboyAspect ? projection : nullptr;
}

void DrawModel(Renderer* renderer, RE::NiAVObject* model, RE::ShadowSceneNode* scene,
    RE::NiCamera* camera, std::uint32_t target, bool diffuse, bool clearDepth, bool unjittered)
{
    // Only the offscreen item uses Pip-Boy projection; the panel and mouse retain the native camera.
    if (model == renderer->offscreenElement.get())
        if (auto* projection = PreviewRenderer(renderer)) camera = projection->pipboyAspect.get();
    originalDrawModel(renderer, model, scene, camera, target, diffuse, clearDepth, unjittered);
}

void WorldPoint(Renderer* renderer, RE::NiPoint3& world, RE::NiPoint2& point, float depth, bool scale)
{
    if (auto* projection = PreviewRenderer(renderer)) {
        const auto width = renderer->Offscreen_GetRenderTargetWidth();
        const auto height = renderer->Offscreen_GetRenderTargetHeight();
        if (width && height) {
            RE::NiPoint2 pipboyPoint{point.x * projection->Offscreen_GetRenderTargetWidth() / width,
                point.y * projection->Offscreen_GetRenderTargetHeight() / height};
            originalWorldPoint(projection, world, pipboyPoint, depth, scale);
            return;
        }
    }
    originalWorldPoint(renderer, world, point, depth, scale);
}

void PlaceScreen()
{
    auto* graphics = RE::BSGraphics::State::GetSingleton();
    const auto aspect = graphics && graphics->backBufferHeight ?
        static_cast<float>(graphics->backBufferWidth) / graphics->backBufferHeight : 16.0F / 9.0F;
    const auto center = screenSurface->modelBound.center;
    // The engine applies NiMatrix3 entries transposed; CommonLib's products don't.
    const auto pivot = surfaceBase.rotate.Transpose() * center * surfaceBase.scale + surfaceBase.translate;
    const bool fullscreen = options.style == Style::Fullscreen;
    // The flat renderer, and its camera, appear only after the first placement; the next frame places again.
    const auto* renderer = fullscreen ? FlatRenderer() : nullptr;
    const auto* camera = renderer ? renderer->nativeAspect.get() : nullptr;
    // shortcut: a provider's own screen mesh gets Fusion HUD's panel yaw and size; measure its panel if one ever differs.
    const auto placement = fullscreen ?
        FullscreenPlacement({pivot.x, pivot.y, pivot.z}, camera ? camera->viewFrustum.right : kUiHalfTan * aspect,
                            camera ? camera->viewFrustum.top : kUiHalfTan) :
        ScreenPlacement(aspect, options.scale);
    screen->local.translate = {placement.x, placement.y, placement.z};
    screen->local.scale = 1.0F;
    RE::NiMatrix3 yaw;
    const float cosYaw = std::cos(placement.yaw), sinYaw = std::sin(placement.yaw);
    yaw.entry[0] = {cosYaw, sinYaw, 0.0F, 0.0F};
    yaw.entry[1] = {-sinYaw, cosYaw, 0.0F, 0.0F};
    yaw.entry[2] = {0.0F, 0.0F, 1.0F, 0.0F};
    screenSurface->local = surfaceBase;
    screenSurface->local.rotate = surfaceBase.rotate * yaw;
    screenSurface->local.scale *= placement.scale;
    screenSurface->local.translate = pivot - screenSurface->local.rotate.Transpose() * center * screenSurface->local.scale;
    // The sibling world gradient stays at source size in Offset; Fullscreen grows it about the display's center with the
    // display, so the display keeps the same dark surround.
    if (screenBackdrop) {
        screenBackdrop->local = backdropBase;
        if (fullscreen) {
            screenBackdrop->local.scale *= placement.scale;
            screenBackdrop->local.translate = pivot + (backdropBase.translate - pivot) * placement.scale;
        }
    }
    if (screenShade) {
        screenShade->SetAppCulled(!options.blackBackground || options.solidBlack);
        screenShade->local = shadeBase;
        screenShade->local.scale *= placement.scale;
        screenShade->local.translate = pivot + (shadeBase.translate - pivot) * placement.scale;
    }
    if (screenSolid) screenSolid->SetAppCulled(!options.solidBlack);
    RE::NiUpdateData update;
    screen->Update(update);
}

void PlaceMovie(RE::IMenu& menu, const RE::NiRect<float>& panel)
{
    // Coordinates cover the render texture; the screen mesh supplies placement and perspective.
    if (!menu.uiMovie) return;
    FlatRenderer()->SetViewport(*menu.uiMovie, panel);
    if (auto* projection = originalRenderer(kProjectionRenderer)) {
        Scaleform::GFx::Viewport viewport{};
        menu.uiMovie->GetViewport(&viewport);
        const auto width = projection->Offscreen_GetRenderTargetWidth();
        const auto height = projection->Offscreen_GetRenderTargetHeight();
        if (width && height && viewport.bufferWidth > 0 && viewport.bufferHeight > 0) {
            // Preserve Pip-Boy's logical canvas when the wider full-frame texture is mapped onto the mesh.
            viewport.aspectRatio = (static_cast<float>(width) / height) * viewport.bufferHeight / viewport.bufferWidth;
            menu.uiMovie->SetViewport(viewport);
        }
    }
}

RE::NiRect<float> MovieViewport()
{
    // Offset shifts the movie right to balance the panel's place at the left; Fullscreen centres it on the panel.
    const float left = options.style == Style::Fullscreen ? 0.0F : 0.0735F;
    return {left, left + 1.0F, 0.15F, 0.85F};
}

// FO4's own Pip-Boy screen pass on the flat view. At full frame the pass would read and write target 63; 62 is its twin
// (same size and format), and no other renderer keeps anything there past its own draw.
void ApplyCrt()
{
    auto* renderer = FlatRenderer();
    if (!renderer) return;
    renderer->customSwapTarget = options.crt ? 62 : -1;
    // FO4's power armor screen runs the same pass without scanlines (EnablePipboyShader).
    renderer->pipfx.doScanlines = !options.powerArmorLook;
    renderer->Offscreen_SetPostEffect(options.crt ? RE::Interface3D::PostEffect::kPipboy : RE::Interface3D::PostEffect::kNone);
}

// bPipboyDisableFX swaps the pass for a plain copy; that setting is the arm Pip-Boy's.
void PostFX(Renderer* renderer)
{
    if (renderer->name != kRenderer) {
        if (const auto own = terminalColor.load(); own && (terminalOnPipboy || renderer->name == kTerminal)) passColor = own & 0xFFFFFF;
        originalPostFX(renderer);
        passColor.reset();
        return;
    }
    auto* disable = RE::GetINISetting("bPipboyDisableFX:Pipboy");
    const bool disabled = disable && disable->GetBinary();
    if (disabled) disable->SetBinary(false);
    passColor = crtColor;
    originalPostFX(renderer);
    passColor.reset();
    if (disabled) disable->SetBinary(true);
}

bool PrepareRenderer()
{
    auto* projection = originalRenderer(kProjectionRenderer);
    if (!projection) {
        // The stock Pipboy renderer is created lazily by the wrist shader, which Quick-Boy bypasses.
        projection = Renderer::Create(kProjectionRenderer, RE::UI_DEPTH_PRIORITY::kPipboy, 0.0F, false);
        if (!projection) return false;
        projection->Offscreen_SetRenderTargetSize(RE::Interface3D::OffscreenMenuSize::kPipboy);
        projection->Offscreen_SetPostEffect(RE::Interface3D::PostEffect::kPipboy);
        projection->customRenderTarget = projection->customSwapTarget = -1;
        projection->Disable();
    }
    if (!projection->pipboyAspect) return false;
    if (FlatRenderer()) { PlaceScreen(); return true; }
    if (!screen) {
        const auto args = RE::BSModelDB::DBTraits::ArgsType{RE::ENUM_LOD_MULT::kNone, 0, true, false, false, true, true, true};
        if (const auto provided = pull::QuickBoyScreen(); !provided.empty()) {
            RE::BSModelDB::Demand(provided.c_str(), &screen, args);
            if (screen) spdlog::info("Quick-Boy: screen {}", provided);
            else spdlog::warn("Quick-Boy: provider screen {} absent; using Fusion HUD's own", provided);
        }
        if (!screen) RE::BSModelDB::Demand(kOwnScreen, &screen, args);
        if (!screen) {
            static bool warned{};
            if (!std::exchange(warned, true)) spdlog::warn("Quick-Boy: {} absent; keeping the normal Pip-Boy", kOwnScreen);
            return false;
        }
        auto* surface = screen->GetObjectByName("Screen:0");
        screenSurface = surface ? surface->IsGeometry() : nullptr;
        if (!screenSurface) { screen.reset(); return false; }
        surfaceBase = screenSurface->local;
        screenBackdrop = screen->GetObjectByName("Backdrop:0");
        if (screenBackdrop) backdropBase = screenBackdrop->local;
        // Only Fusion HUD's own mesh has these: a provider's screen gets no Black Background.
        screenShade = screen->GetObjectByName("Shade:0");
        if (screenShade) shadeBase = screenShade->local;
        screenSolid = screen->GetObjectByName("Solid:0");
    }
    PlaceScreen();
    auto* renderer = Renderer::Create(kRenderer, RE::UI_DEPTH_PRIORITY::kPipboy, 0.0F, true);
    if (!renderer) return false;
    renderer->MainScreen_SetBackgroundMode(RE::Interface3D::BackgroundMode::kLive);
    renderer->MainScreen_SetScreenAttached3D(screen.get());
    // The source backdrop extends beyond the menu surface and needs the whole viewport.
    renderer->MainScreen_RegisterGeometryRequiringFullViewport(screen.get());
    renderer->MainScreen_SetPostAA(true);
    // FO4 ANDs these selectors; Screen:0 has no material name.
    renderer->Offscreen_SetDisplayMode(RE::Interface3D::ScreenMode::kScreenAttached, "Screen:0", nullptr);
    // kPipboy + kNone aliases the model's gamma input/output (target 60); full frame uses 52 -> 63.
    renderer->Offscreen_SetRenderTargetSize(RE::Interface3D::OffscreenMenuSize::kFullFrame);
    // FO4's Pipboy post pass updates CRT startup/flicker every frame, including Quick-Boy.
    renderer->Offscreen_SetPostEffect(RE::Interface3D::PostEffect::kNone);
    renderer->customRenderTarget = renderer->customSwapTarget = -1;
    renderer->hideScreenWhenDisabled = true;
    renderer->Disable();
    return true;
}

class Background : public RE::GameMenuBase {
public:
    Background()
    {
        menuName = kBackground;
        customRendererName = kRenderer;
        depthPriority = RE::UI_DEPTH_PRIORITY::kHUD;
        menuFlags.set(RE::UI_MENU_FLAGS::kRendersUnderPauseMenu, RE::UI_MENU_FLAGS::kCustomRendering);
        auto* manager = RE::BSScaleformManager::GetSingleton();
        if (!manager || !scaleform::Load(*manager, *this, "Interface/Fusion/QuickBoyHost.swf")) return;
        uiMovie->Advance(0);
        for (const char* path : {"root1", "root"}) {
            Value version;
            if (uiMovie->GetVariable(&menuObj, path) && menuObj.GetMember("B21QuickBoyVersion", &version) &&
                ((version.IsInt() && version.GetInt() >= 1) || (version.IsUInt() && version.GetUInt() >= 1) ||
                    (version.IsNumber() && version.GetNumber() >= 1))) { ready = true; break; }
        }
        Fit();
    }
    void Fit()
    {
        if (menuObj.IsDisplayObject()) menuObj.SetMember("visible", Value(false));
        const auto rect = MovieViewport();
        if (rect.left == placed.left && rect.right == placed.right && rect.top == placed.top &&
            rect.bottom == placed.bottom) return;
        placed = rect;
        PlaceMovie(*this, rect);
    }
    bool PassesRenderConditionText(RE::MENU_RENDER_CONTEXT reason, const RE::BSFixedString& renderer) const override
    {
        return (reason != RE::MENU_RENDER_CONTEXT::kRenderScreenspace || presented) &&
            RE::IMenu::PassesRenderConditionText(reason, renderer);
    }
    bool ShouldHandleEvent(const RE::InputEvent*) override { return false; }
    RE::UI_MESSAGE_RESULTS ProcessMessage(RE::UIMessage& message) override
    {
        if (*message.type == RE::UI_MESSAGE_TYPE::kScaleformEvent) return RE::UI_MESSAGE_RESULTS::kPassOn;
        return RE::IMenu::ProcessMessage(message);
    }
    bool ready{};
private:
    RE::NiRect<float> placed{};
};
std::unique_ptr<Background> preparedBackground;

bool PrepareMovie()
{
    auto* ui = RE::UI::GetSingleton();
    if (ui && menurefs::IsOpen(kBackground)) return movieReady;
    if (!preparedBackground) preparedBackground = std::make_unique<Background>();
    movieReady = preparedBackground->ready;
    if (!movieReady) {
        preparedBackground.reset();
        if (!std::exchange(warnedMissing, true))
            spdlog::warn("Quick-Boy: host movie absent; keeping the normal Pip-Boy");
    }
    return movieReady;
}

// Focus() as last read on the UI thread, for the equipment task: AddTask runs on a BSJobs thread, where a
// temporary PipboyMenu reference can outlive the UI's own.
std::atomic<bool> focusedOnUi{false};

// A popup inside the Pip-Boy (Assign Favorite, a quantity or confirm box) sets showingModalMessage; the mouse still
// belongs to the Pip-Boy then, so `insidePopup` lets it through.
bool Focus(bool insidePopup = false)
{
    auto* ui = RE::UI::GetSingleton();
    const auto menu = ui ? menurefs::Get<RE::PipboyMenu>() : nullptr;
    auto* manager = Manager::GetSingleton();
    if (!menu || !menu->OnStack() || menu->disableInputCounter || (menu->showingModalMessage && !insidePopup) ||
        menu->pipboyHiddenByAnotherMenu || !menu->IsMenuDisplayEnabled() || !manager ||
        manager->pipboyOpening || manager->pipboyClosing || manager->loweringReason != Manager::LOWER_REASON::kNone)
        return false;
    RE::BSAutoReadLock lock{RE::UI::GetMenuMapRWLock()};
    for (const auto& [name, entry] : ui->menuMap) {
        const auto& other = entry.menu;
        if (!other || !other->OnStack() || name == RE::PipboyMenu::MENU_NAME || name == kBackground ||
            name == "HUDMenu" || name == "ButtonBarMenu" || name == "CursorMenu") continue;
        if (other->menuFlags.any(RE::UI_MENU_FLAGS::kPausesGame, RE::UI_MENU_FLAGS::kModal,
            RE::UI_MENU_FLAGS::kUsesMenuContext, RE::UI_MENU_FLAGS::kInventoryItemMenu)) return false;
    }
    return true;
}

std::optional<RE::NiColor> SchemeColor()
{
    if (settings::MenuStandby() || style::Scheme(style::Family()) != fusionui::fo76::theme::ColorScheme::Fo76) return std::nullopt;
    constexpr auto rgb = fusionui::fo76::theme::kFo76DefaultHud;
    const auto channel = [](int shift) { return static_cast<float>(rgb >> shift & 0xFF) / 255.0F; };
    return RE::NiColor{channel(IM_COL32_R_SHIFT), channel(IM_COL32_G_SHIFT), channel(IM_COL32_B_SHIFT)};
}

// The colour FO4's Pip-Boy screen pass draws the wrist or power armor screen in (ImageSpaceEffectPipboyScreen::UpdateParams).
RE::NiColor EffectColor(bool armor)
{
    const auto channel = [](const char* name) {
        const auto* setting = RE::GetINISetting(name);
        return setting ? setting->GetFloat() : 1.0F;
    };
    return armor ? RE::NiColor{channel("fPAEffectColorR:Pipboy"), channel("fPAEffectColorG:Pipboy"), channel("fPAEffectColorB:Pipboy")} :
                   RE::NiColor{channel("fPipboyEffectColorR:Pipboy"), channel("fPipboyEffectColorG:Pipboy"),
                       channel("fPipboyEffectColorB:Pipboy")};
}

std::uint32_t DisplayColor()
{
    RE::NiColor color{1.0F, 1.0F, 1.0F};
    const ImU32 main = fusionui::uicolors::Picked(fusionui::uicolors::Role::Main);
    const auto scheme = SchemeColor();
    switch (ColorSourceFor(options.colorMode, scheme.has_value(), main != 0,
        options.powerArmorLook || RE::PowerArmor::PlayerInPowerArmor())) {
    case ColorSource::Own: return options.color;
    case ColorSource::Scheme: color = *scheme; break;
    case ColorSource::Pipboy: color = EffectColor(false); break;
    case ColorSource::Picked:
        return (main >> IM_COL32_R_SHIFT & 0xFF) << 16 | (main >> IM_COL32_G_SHIFT & 0xFF) << 8 | (main >> IM_COL32_B_SHIFT & 0xFF);
    case ColorSource::PowerArmor: color = EffectColor(true); break;
    case ColorSource::Hud: color = RE::HUDMenuUtils::GetGameplayHUDColor(); break;
    }
    const auto byte = [](float value) {
        return static_cast<std::uint32_t>(std::clamp(value, 0.0F, 1.0F) * 255.0F);
    };
    return byte(color.r) << 16 | byte(color.g) << 8 | byte(color.b);
}

RE::BSGFxShaderFXTarget& Filter(RE::GameMenuBase& menu)
{
    if (!menu.filterHolder) {
        menu.filterHolder = std::make_unique<RE::BSGFxShaderFXTarget>(*menu.uiMovie, "root1");
        menu.shaderFXObjects.push_back(menu.filterHolder.get());
    }
    return *menu.filterHolder;
}

std::optional<std::uint32_t> TerminalColor(const RE::GameMenuBase& menu)
{
    if (settings::MenuStandby() || (menu.menuName != kTerminal && menu.menuName != "TerminalHolotapeMenu")) return std::nullopt;
    return lockterm::OwnColor(*settings::Effective());
}

void Tint(RE::GameMenuBase& menu)
{
    auto& filter = Filter(menu);
    auto color = TerminalColor(menu).value_or(DisplayColor());
    // The pass colours the whole flat view at once.
    if (const auto own = terminalColor.load(); options.crt && own && terminalOnPipboy) color = own & 0xFFFFFF;
    auto brightness = menu.menuName == kBackground ? 1.0F : TintBrightness(color, options.brightness);
    if (options.crt) {
        const float lit = TintBrightness(color, options.brightness);
        const auto channel = [&](int shift) { return static_cast<std::uint32_t>(static_cast<float>(color >> shift & 0xFF) * lit) << shift; };
        crtColor = channel(16) | channel(8) | channel(0);
        color = 0xFFFFFF;
        brightness = 1.0F;
    }
    filter.CreateAndSetFiltersToColor(static_cast<std::uint8_t>(color >> 16),
        static_cast<std::uint8_t>(color >> 8), static_cast<std::uint8_t>(color),
        brightness);
}

void TintArm(RE::PipboyMenu& menu)
{
    const auto* fx = RE::GetINISetting("bPipboyDisableFX:Pipboy");
    const auto tint = ArmTintFor(fx && fx->GetBinary(), RE::PowerArmor::PlayerInPowerArmor());
    if (tint == ArmTint::None || !menu.filterHolder) return;
    menu.filterHolder->CreateAndSetFiltersToColor(SchemeColor().value_or(EffectColor(tint == ArmTint::PowerArmor)), 1.0F);
}

// The holotape games add their pictures to the stage, beside the root clip the menu's filter is on.
void TintStage(RE::GameMenuBase& menu, const RE::NiColor& color)
{
    namespace stock = lockterm::stock;
    stock::Value root;
    if (!menu.uiMovie->GetVariable(&root, "root1")) return;
    stock::ForEachChild(stock::Member(root, "stage"), [&](stock::Value& child) {
        if (stock::String(child, "name") == "root1") return;
        auto transform = stock::Member(child, "transform"), current = stock::Member(transform, "colorTransform");
        if (!current.IsObject()) return;
        bool changed = false;
        for (const auto& [name, value] : {std::pair{"redMultiplier", color.r}, std::pair{"greenMultiplier", color.g}, std::pair{"blueMultiplier", color.b}}) {
            if (std::abs(stock::Number(current, name, 1.0) - value) < 0.01) continue;
            current.SetMember(name, stock::Value(static_cast<double>(value)));
            changed = true;
        }
        if (changed) transform.SetMember("colorTransform", current);
    });
}

RE::NiColor Rgb(std::uint32_t color)
{
    const auto channel = [color](int shift) { return static_cast<float>(color >> shift & 0xFF) / 255.0F; };
    return {channel(16), channel(8), channel(0)};
}

// Terminals and holotape programs are drawn white for the pass, on a terminal's own screen as on the Pip-Boy's, and
// bPipboyDisableFX is every such screen's. Each frame, as the pass of a terminal's screen comes and goes with its pages.
bool ScreenQuads(RE::GameMenuBase* menu)
{
    const auto own = TerminalColor(*menu);
    if (menu->menuName == kTerminal) {
        terminalColor = own ? *own | kOwnColor : 0;
        terminalOnPipboy = menu->customRendererName != kTerminal;
    }
    // The flat view's are Reclaim's.
    if (menu->uiMovie && menu->customRendererName != kRenderer) {
        const auto* renderer = Renderer::GetByName(menu->customRendererName);
        const auto* fx = RE::GetINISetting("bPipboyDisableFX:Pipboy");
        const bool plain = !settings::MenuStandby() && renderer && renderer->postfx == RE::Interface3D::PostEffect::kPipboy && fx && fx->GetBinary();
        const auto tint = ArmTintFor(plain, RE::PowerArmor::PlayerInPowerArmor());
        const auto color = tint == ArmTint::None ? RE::NiColor{1.0F, 1.0F, 1.0F} :
                           own                   ? Rgb(*own) :
                                                   SchemeColor().value_or(EffectColor(tint == ArmTint::PowerArmor));
        if (tint != ArmTint::None || menu->filterHolder) Filter(*menu).CreateAndSetFiltersToColor(color, 1.0F);
        if (menu->menuName != kTerminal) TintStage(*menu, color);
    }
    return originalScreenQuads(menu);
}

// The wrist and power armor screens' colour: UpdateParams sets fPipboyEffectColor (fPAEffectColor) as pixel constant 3
// every frame, so the scheme's replaces it there rather than in the player's settings.
bool ScreenParams(RE::ImageSpaceEffectPipboyScreen* effect, RE::ImageSpaceEffectParam* param)
{
    const bool result = originalScreenParams(effect, param);
    auto color = SchemeColor();
    if (passColor) color = Rgb(*passColor);
    if (color) {
        static REL::Relocation<void (*)(RE::ImageSpaceEffectParam*, std::int32_t, float, float, float, float)> setConstant{
            RE::ID::ImageSpaceShaderParam::SetPixelConstant};
        setConstant(effect->effectParamList[0], 3, color->r, color->g, color->b, 0.0F);
    }
    return result;
}

void Present(RE::IMenu& menu)
{
    menu.customRendererName = kRenderer;
    menu.menuFlags.set(RE::UI_MENU_FLAGS::kCustomRendering);
}

void Present(bool visible)
{
    if (!saved.menu) return;
    presented = visible;
    Present(*saved.menu);
}

void ApplyView(RE::PipboyMenu& menu)
{
    auto* manager = Manager::GetSingleton();
    if (!saved.applied) {
        saved.renderer = menu.customRendererName;
        saved.customRendering = menu.menuFlags.all(RE::UI_MENU_FLAGS::kCustomRendering);
        menu.uiMovie->GetVariable(&saved.filters, "root1.filters");
        saved.hadFilter = menu.filterHolder != nullptr;
        if (saved.hadFilter) {
            saved.shader = menu.filterHolder->shaderFX;
            saved.colorType = menu.filterHolder->HUDColorType.get();
            saved.backgroundType = menu.filterHolder->backgroundColorType.get();
        }
        saved.itemPosition = manager->inv3DModelManager.modelPosition;
        saved.itemScale = manager->inv3DModelManager.modelScale;
        saved.itemScreenCoords = manager->inv3DModelManager.modelPositionInScreenCoords;
        saved.applied = true;
    }
    Present(true);
    ApplyCrt();
    // Its own setting: the HUD Opacity slider (often lowered for HUD mods) would fade the whole Pip-Boy.
    if (auto* renderer = FlatRenderer()) renderer->MainScreen_SetOpacityAlpha(options.opacity);
    PlaceScreen();
    PlaceMovie(menu, MovieViewport());
    Tint(menu);
    manager->inv3DModelManager.DisableRendering("FusionHUDQuickBoySwitch");
    MoveItemLights(manager->inv3DModelManager, originalRenderer(manager->inv3DModelManager.str3DRendererName), FlatRenderer());
    manager->inv3DModelManager.str3DRendererName = kRenderer;
    manager->inv3DModelManager.EnableRendering("FusionHUDQuickBoySwitch");
    ClearCursor();
}

void RestoreView()
{
    if (!saved.applied || !saved.menu) return;
    auto& menu = *saved.menu;
    presented = false;
    menu.customRendererName = saved.renderer;
    if (saved.customRendering) menu.menuFlags.set(RE::UI_MENU_FLAGS::kCustomRendering);
    else menu.menuFlags.reset(RE::UI_MENU_FLAGS::kCustomRendering);
    menu.uiMovie->SetVariable("root1.filters", saved.filters);
    if (saved.hadFilter && menu.filterHolder) {
        menu.filterHolder->shaderFX = saved.shader;
        menu.filterHolder->HUDColorType = saved.colorType;
        menu.filterHolder->backgroundColorType = saved.backgroundType;
    } else if (menu.filterHolder) {
        const auto it = std::find(menu.shaderFXObjects.begin(), menu.shaderFXObjects.end(), menu.filterHolder.get());
        if (it != menu.shaderFXObjects.end()) menu.shaderFXObjects.erase(it);
        menu.filterHolder.reset();
    }
    TintArm(menu);
    if (auto* manager = Manager::GetSingleton()) {
        manager->inv3DModelManager.DisableRendering("FusionHUDQuickBoySwitch");
        // FinishArm has already pointed the manager back at the Pip-Boy renderer, so name the source.
        MoveItemLights(manager->inv3DModelManager, FlatRenderer(), originalRenderer(saved.renderer));
        manager->inv3DModelManager.str3DRendererName = saved.renderer;
        manager->inv3DModelManager.SetModelScale(saved.itemScale);
        manager->inv3DModelManager.SetModelScreenPosition(saved.itemPosition, saved.itemScreenCoords);
        manager->inv3DModelManager.EnableRendering("FusionHUDQuickBoySwitch");
        originalAdd(manager, menu, saved.normal, saved.power);
    }
    saved.applied = false;
    saved.filters = Value();
}

RE::NiPointer<RE::NiAVObject> hiddenViewModel;

bool FirstPersonCamera()
{
    const auto* camera = RE::PlayerCamera::GetSingleton();
    return camera && camera->QCameraEquals(RE::CameraState::kFirstPerson);
}

void HideViewModel(bool hide)
{
    // Behind the flat view the first-person arms and weapon would show equipment swaps half-applied until FO4
    // re-enters the weapon graph after the close, so they stay hidden like the wrist view's lowered weapon.
    if (!hide) {
        if (ShowViewModelAgain(hiddenViewModel != nullptr, FirstPersonCamera())) hiddenViewModel->SetAppCulled(false);
        hiddenViewModel.reset();
        return;
    }
    auto* player = RE::PlayerCharacter::GetSingleton();
    auto* root = player ? player->Get3D(true) : nullptr;
    if (!root || root->GetAppCulled()) return;
    if (hiddenViewModel && hiddenViewModel.get() != root) hiddenViewModel->SetAppCulled(false);
    root->SetAppCulled(true);
    hiddenViewModel.reset(root);
}

void EndRaise(Manager& manager)
{
    state.raising = false;
    manager.pipboyOpening = false;
}

void FinishArm()
{
    state.quick = false;
    auto* manager = Manager::GetSingleton();
    EndRaise(*manager);
    manager->StartAnimationGraphListening();
    if (auto* renderer = FlatRenderer()) renderer->Disable();
    originalShader(manager);
    RE::ImageSpaceModifierInstanceForm::Stop("PipboyMenuImod");  // Quick-Boy's own blur may still be on
    if (!RE::PowerArmor::PlayerInPowerArmor()) originalBlur("PipboyMenuImod");
    RestoreView();
    originalCursor(manager, true);
    Queue(kBackground, RE::UI_MESSAGE_TYPE::kHide);
    spdlog::info("Quick-Boy: arm view restored on the existing PipboyMenu");
    auto* tape = std::exchange(pendingTape, nullptr);
    if (std::exchange(state.closeQueued, false)) originalClose(manager, false);
    else if (tape) F4SE::GetTaskInterface()->AddUITask([tape] { originalHolotape(Manager::GetSingleton(), tape, false); });
}

void EnterQuick()
{
    Persist(true);
    pendingTape = nullptr;
    armForTape = false;
    auto* manager = Manager::GetSingleton();
    if (auto* renderer = originalRenderer("PipboyMenu")) renderer->Disable();
    manager->StopAnimationGraphListening();
    state.quick = true;
    RE::ImageSpaceModifierInstanceForm::Stop("PipboyMenuImod");
    if (options.blur) originalBlur("PipboyMenuImod");
    if (auto* controls = RE::PlayerControls::GetSingleton())
        originalAction(controls, RE::DEFAULT_OBJECT::kActionPipboyClose, RE::ActionInput::ACTIONPRIORITY::kTry);
    if (auto* player = RE::PlayerCharacter::GetSingleton()) {
        if (player->currentProcess) player->currentProcess->SetWeaponBonesCulled(*player, false, RE::WEAPON_CULL_TYPE::kGeneral);
        if (manager->wasPipboyLightActive) player->ShowPipboyLight(true, true);
    }
    if (auto* armor = RE::PowerArmorGeometry::GetSingleton()) armor->HidePipboyPAGeometry();
    HideViewModel(true);
    ApplyView(*saved.menu);
    FlatRenderer()->Enable();
    Queue(kBackground, RE::UI_MESSAGE_TYPE::kShow);
    spdlog::info("Quick-Boy: flat view applied to the existing PipboyMenu");
}

bool RequestToggle(bool persist = true)
{
    ReadSettings();
    if (!state.Request(Focus(), options.enabled && !OtherProvider() && PrepareRenderer() && PrepareMovie())) return false;
    const auto epoch = state.generation.load();
    // Pip-Boy view, camera and arm state, as PipboyMenu's own handlers change them: on the UI thread.
    F4SE::GetTaskInterface()->AddUITask([epoch, persist] {
        if (!state.Dispatch(epoch, Focus()) || !saved.menu) return;
        if (!state.quick) { EnterQuick(); return; }
        auto* manager = Manager::GetSingleton();
        auto* camera = RE::PlayerCamera::GetSingleton();
        auto* queue = RE::TaskQueueInterface::GetSingleton();
        if (!camera || !queue) return;
        if (persist) Persist(false);
        // The flat view stays up until the arm's animation reports ready. The rising arm drops a close or an Inspect, whose end
        // FO4 would then wait for without taking input again, so the Pip-Boy takes none until then, as in FO4's own opening.
        state.raising = true;
        manager->pipboyOpening = true;
        raisingStarted = Clock::now();
        HideViewModel(false);
        originalStartCamera(camera, false);
        manager->StartAnimationGraphListening();
        if (auto* player = RE::PlayerCharacter::GetSingleton()) {
            if (player->currentProcess) player->currentProcess->SetWeaponBonesCulled(*player, true, RE::WEAPON_CULL_TYPE::kGeneral);
            if (manager->wasPipboyLightActive) player->ShowPipboyLight(false, true);
        }
        queue->QueueShowPipboy(RE::DEFAULT_OBJECT::kActionPipboy);
    });
    return true;
}

// The other covering menu still open as one of them closes.
bool Covered(const RE::BSFixedString& closing)
{
    for (const char* name : {"PauseMenu", "LoadingMenu"})
        if (closing != name && menurefs::IsOpen(name)) return true;
    return false;
}

class Watch : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
public:
    RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event,
        RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
    {
        if (event.menuName == "PipboyHolotapeMenu" && !event.opening) armForTape = false;
        if (event.menuName == kTerminal && !event.opening) terminalOnPipboy = false;
        // The flat renderer draws above the pause and loading menus (FO4 opens the pause menu on alt-tab too), so
        // Quick-Boy steps aside while either covers it, like a lowered Pip-Boy.
        if (state.quick && !state.raising && (event.menuName == "PauseMenu" || event.menuName == "LoadingMenu")) {
            const bool covered = event.opening || Covered(event.menuName);
            auto* manager = Manager::GetSingleton();
            if (covered || (manager && manager->loweringReason == Manager::LOWER_REASON::kNone)) {
                Present(!covered);
                if (auto* renderer = FlatRenderer()) covered ? renderer->Disable() : renderer->Enable();
            }
        }
        if (event.menuName != RE::PipboyMenu::MENU_NAME) return RE::BSEventNotifyControl::kContinue;
        if (event.opening) {
            if (state.quick) Queue(kBackground, RE::UI_MESSAGE_TYPE::kShow);
        } else {
            if (auto* renderer = FlatRenderer()) renderer->Disable();
            Queue(kBackground, RE::UI_MESSAGE_TYPE::kHide);
            HideViewModel(false);
        }
        return RE::BSEventNotifyControl::kContinue;
    }
};

Renderer* GetRenderer(const RE::BSFixedString& name)
{
    return state.quick && name == "PipboyMenu" ? FlatRenderer() : originalRenderer(name);
}

void EnableShader(Manager* manager)
{
    if (!state.quick) { originalShader(manager); return; }
    manager->inv3DModelManager.str3DRendererName = kRenderer;
    if (auto* armor = RE::PowerArmorGeometry::GetSingleton()) armor->HidePipboyPAGeometry();
    FlatRenderer()->Enable();
}

void Init(Manager* manager)
{
    originalInit(manager);
    if (!state.quick) return;
    ClearCursor();
    if (auto* player = RE::PlayerCharacter::GetSingleton()) {
        if (player->currentProcess) player->currentProcess->SetWeaponBonesCulled(*player, false, RE::WEAPON_CULL_TYPE::kGeneral);
        if (manager->wasPipboyLightActive) player->ShowPipboyLight(true, true);
    }
}

void AddMenu(Manager* manager, RE::IMenu& menu, const RE::NiRect<float>& normal, const RE::NiRect<float>& power)
{
    originalAdd(manager, menu, normal, power);
    if (auto* pipboy = RE::fallout_cast<RE::PipboyMenu*>(&menu)) {
        saved.menu = pipboy;
        saved.normal = normal;
        saved.power = power;
        if (state.quick) ApplyView(*saved.menu);
        else TintArm(*pipboy);
    } else if (state.quick) {
        Present(menu);
        PlaceMovie(menu, MovieViewport());
    }
}

void Open(Manager* manager, const RE::BSFixedString& menu)
{
    ReadSettings();
    if (menu != RE::PipboyMenu::MENU_NAME || manager->pipboyOpening || manager->QPipboyActive() || OtherProvider()) {
        originalOpen(manager, menu); return;
    }
    const bool ready = options.enabled && PrepareRenderer() && PrepareMovie();
    state.quick = CanOpen(options, ready, ready, false, menu.c_str());
    if (!state.quick) { originalOpen(manager, menu); return; }
    manager->pipboyOpening = true;
    // As PlayPipboyOpenAnim: first person for the Pip-Boy, pushed from third; Close pops it.
    if (auto* camera = RE::PlayerCamera::GetSingleton()) originalStartCamera(camera, false);
    manager->menuToOpen = menu;
    manager->openAnimEvent = "pipboyOpened";
    originalOpenEvent(manager);
    manager->OnPipboyOpened();
    if (auto* controls = RE::PlayerControls::GetSingleton()) {
        originalAction(controls, RE::DEFAULT_OBJECT::kActionMoveStop, RE::ActionInput::ACTIONPRIORITY::kTry);
    }
}

// FO4 drops every close once it counts the Pip-Boy as closed, so a menu still open then would never go away.
bool OutlivedClose(Manager& manager)
{
    const auto menu = menurefs::Get<RE::PipboyMenu>();
    return menu && menu->OnStack() && !manager.QPipboyActive() && !manager.pipboyOpening && !manager.pipboyClosing;
}

// A whole close at once, for a menu FO4 no longer closes itself. OnPipboyCloseAnim takes the open's blur, light and motion
// blur back only while the Pip-Boy counts as active, and doesn't remove the menu in power armor on every runtime; the arm
// lowers only with a close FO4 accepts.
void RemoveMenu(Manager* manager)
{
    manager->pipboyActive.optionalValue = true;
    originalCloseEvent(manager);
    RE::BSUIMessageData::SendUIBoolMessage("PipboyMenu", RE::UI_MESSAGE_TYPE::kHide, true);
    manager->OnPipboyClosed();
    if (auto* controls = RE::PlayerControls::GetSingleton())
        originalAction(controls, RE::DEFAULT_OBJECT::kActionPipboyClose, RE::ActionInput::ACTIONPRIORITY::kTry);
}

void Close(Manager* manager, bool noAnim)
{
    if (OutlivedClose(*manager)) {
        RemoveMenu(manager);
        spdlog::warn("Quick-Boy: the Pip-Boy menu outlived its close; removed");
        return;
    }
    if (!state.quick) { originalClose(manager, noAnim); return; }
    if (manager->pipboyClosing || !manager->QPipboyActive()) return;
    if (state.raising) {
        if (!noAnim) { state.closeQueued = true; return; }
        EndRaise(*manager);
        manager->StopAnimationGraphListening();
    }
    // ClosedownPipboy's StopPipboyMode is skipped while Quick-Boy shows (StopCamera), so the close pops the camera here.
    if (auto* camera = RE::PlayerCamera::GetSingleton()) originalStopCamera(camera);
    manager->pipboyClosing = true;
    // ForceClose clears queued item use/fast travel in the engine; ordinary hides must keep the pipboyClosed path,
    // including PlayItemAnimOnClose.
    const auto path = Closing(noAnim, RE::PowerArmor::PlayerInPowerArmor());
    if (path == ClosePath::PowerArmor)
        RE::BSUIMessageData::SendUIBoolMessage("PipboyMenu", RE::UI_MESSAGE_TYPE::kHide, true);
    manager->closeAnimEvent = path == ClosePath::Forced ? "ForceClose" :
        path == ClosePath::PowerArmor ? "PowerArmorClose" : "pipboyClosed";
    originalCloseEvent(manager);
    if (path == ClosePath::Arm) {
        manager->OnPipboyClosed();
        if (manager->itemAnimOnClose) {
            manager->PlayItemAnimOnClose();
            manager->itemAnimOnClose = nullptr;
        }
    }
}

void Lower(Manager* manager, Manager::LOWER_REASON reason)
{
    if (state.quick) {
        Present(false);
        if (auto* renderer = FlatRenderer()) renderer->Disable();
    }
    originalLower(manager, reason);
}

RE::ImageSpaceModifierInstanceForm* Blur(const RE::BSFixedString& name)
{
    return state.quick && !options.blur && name == "PipboyMenuImod" ? nullptr : originalBlur(name);
}

void StartCamera(RE::PlayerCamera* camera, bool force) { if (!state.quick) originalStartCamera(camera, force); }
void StopCamera(RE::PlayerCamera* camera) { if (!state.quick) originalStopCamera(camera); }
void Refresh(Manager* manager) { if (!state.quick) originalRefresh(manager); }
void Cursor(Manager* manager, bool enabled) { if (state.quick) ClearCursor(); else originalCursor(manager, enabled); }
void Raise(Manager* manager)
{
    originalRaise(manager);
    if (state.quick) {
        Present(true);
        if (auto* renderer = FlatRenderer()) renderer->Enable();
        ClearCursor();
    }
}
void Holotape(Manager* manager, RE::BGSNote* note, bool noAnim)
{
    if (state.quick && note && note->type == RE::BGSNote::NOTE_TYPE::kProgram && RequestToggle(false)) {
        pendingTape = note;
        armForTape = true;
        spdlog::info("Quick-Boy: holotape game {:08X} plays on the arm view", note->GetFormID());
        return;
    }
    state.loadingHolotape = true;
    originalHolotape(manager, note, noAnim || state.quick);
    state.loadingHolotape = false;
}
void OpenEvent(Manager* manager) { if (state.PassOpenAnim(manager->pipboyOpening)) originalOpenEvent(manager); }
void CloseEvent(Manager* manager) { if (state.PassCloseAnim(manager->pipboyClosing)) originalCloseEvent(manager); }

bool Action(RE::PlayerControls* controls, RE::DEFAULT_OBJECT action, RE::ActionInput::ACTIONPRIORITY priority)
{
    return state.quick && action == RE::DEFAULT_OBJECT::kActionPipboyZoom ? true : originalAction(controls, action, priority);
}

bool LowerWithoutAnimation(RE::Actor* actor)
{
    return state.quick || RE::PowerArmor::ActorInPowerArmor(*actor);
}

bool ProjectMouse(RE::IMenu& menu, float& x, float& y)
{
    auto* renderer = FlatRenderer();
    auto* surface = screen ? screen->GetObjectByName("Screen:0") : nullptr;
    if (!surface || !renderer || !renderer->nativeAspect || !menu.uiMovie) return false;
    static REL::Relocation<void (*)(RE::NiAVObject*)> setScreen{ids::QuickBoy::SetScreenGeometry};
    static REL::Relocation<bool (*)(RE::NiCamera*, bool, float, float)> pick{ids::QuickBoy::PickScreen};
    static REL::Relocation<bool (*)(float&, float&)> position{RE::ID::UIUtils::GetScreenPickUV};
    setScreen(surface);
    const bool hit = pick(renderer->nativeAspect.get(), false, 0.0F, 0.0F) && position(x, y);
    setScreen(nullptr);
    if (!hit) return false;
    Scaleform::GFx::Viewport viewport{};
    menu.uiMovie->GetViewport(&viewport);
    x *= viewport.bufferWidth;
    y *= viewport.bufferHeight;
    return true;
}

RE::UI_MESSAGE_RESULTS RouteMouse(RE::IMenu* menu, RE::UIMessage& message, Message original)
{
    if (!state.quick || menu->customRendererName != kRenderer ||
        *message.type != RE::UI_MESSAGE_TYPE::kScaleformEvent) return original(menu, message);
    auto* data = static_cast<RE::BSUIScaleformData*>(message.QData());
    if (!data || !data->scaleformEvent) return RE::UI_MESSAGE_RESULTS::kPassOn;
    std::uint32_t type;
    std::memcpy(&type, data->scaleformEvent, sizeof(type));
    if (type < 1 || type > 4) return original(menu, message);
    if (menu == saved.menu && !Focus(true)) return RE::UI_MESSAGE_RESULTS::kPassOn;
    MouseEvent event;
    std::memcpy(&event, data->scaleformEvent, sizeof(event));
    if (!ProjectMouse(*menu, event.x, event.y)) {
        if (type != 3) return RE::UI_MESSAGE_RESULTS::kHandled;
        event.x = event.y = -1000000.0F;
    }
    auto* originalEvent = data->scaleformEvent;
    data->scaleformEvent = reinterpret_cast<Scaleform::GFx::Event*>(&event);
    const auto result = menu->RE::IMenu::ProcessMessage(message);
    data->scaleformEvent = originalEvent;
    return result;
}
// Runs after the stock handlers that rename: TerminalMenu's kShow and the PipboyMenu's TerminalRenderOverride update.
RE::UI_MESSAGE_RESULTS Reclaim(RE::IMenu* menu, RE::UI_MESSAGE_RESULTS result)
{
    if (!MovesToFlatView(state.quick, menu->customRendererName.c_str())) return result;
    auto& game = static_cast<RE::GameMenuBase&>(*menu);
    Present(game);
    // TerminalMenu stretches its stage over the whole viewport (ExactFit), and the flat view's viewport is far wider than
    // the Pip-Boy canvas the PipboyMenu letterboxes into.
    if (game.uiMovie) game.uiMovie->SetViewScaleMode(RE::BSScaleformManager::ScaleModeType::kShowAll);
    PlaceMovie(game, MovieViewport());
    // The wrist renderer's Pip-Boy post effect colours a terminal; the flat view's has none.
    Tint(game);
    return result;
}
RE::UI_MESSAGE_RESULTS ProcessMessage(RE::IMenu* menu, RE::UIMessage& message) { return Reclaim(menu, RouteMouse(menu, message, originalMessage)); }
RE::UI_MESSAGE_RESULTS HolotapeMessage(RE::IMenu* menu, RE::UIMessage& message) { return RouteMouse(menu, message, originalHolotapeMessage); }
RE::UI_MESSAGE_RESULTS TerminalMessage(RE::IMenu* menu, RE::UIMessage& message) { return Reclaim(menu, RouteMouse(menu, message, originalTerminalMessage)); }

void Button(RE::BSInputEventUser* menu, const RE::ButtonEvent* event)
{
    ReadSettings();
    // The pad button is the hotkey bar's (hotkeypads::Assign keeps it off the page's own buttons, as INV's SORT on L3).
    if (event && !event->disabled && Focus() && options.enabled && movieReady &&
        event->device == RE::INPUT_DEVICE::kKeyboard && ToggleButton(options, false, static_cast<int>(event->GetBSButtonCode()))) {
        if (event->QJustPressed()) RequestToggle();
        return;
    }
    originalButton(menu, event);
}

// Registered just ahead of MenuOpenHandler, which would turn the release into the pause menu (EscapeKey).
class Escape : public RE::BSInputEventUser {
public:
    bool ShouldHandleEvent(const RE::InputEvent* event) override
    {
        const auto* button = event ? event->As<RE::ButtonEvent>() : nullptr;
        return button && button->device == RE::INPUT_DEVICE::kKeyboard && button->QUserEvent() == "Pause";
    }

    void OnButtonEvent(const RE::ButtonEvent* event) override
    {
        // Disabled: FusionUI holds the keyboard, or text entry (the list search clears on Esc itself).
        const bool focused = !event->disabled && !settings::MenuStandby() && !lists::typing::Active(lists::typing::Target::Pipboy) &&
                             (state.raising || Focus() || OutlivedClose(*Manager::GetSingleton()));
        switch (key.On(focused, event->QJustPressed(), event->QReleased())) {
        case EscapeKey::Act::Pass: return;
        case EscapeKey::Act::Close:
            if (auto* queue = RE::UIMessageQueue::GetSingleton()) queue->AddMessage(RE::PipboyMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
            break;
        case EscapeKey::Act::Swallow: break;
        }
        const_cast<RE::ButtonEvent*>(event)->handled = RE::InputEvent::HANDLED_RESULT::kStop;
    }

private:
    EscapeKey key;
};

void InstallEscape()
{
    static Escape escape;
    auto* controls = RE::MenuControls::GetSingleton();
    if (!controls) return;
    // MenuOpenHandler (incomplete in CommonLib) is a BSInputEventUser at offset 0.
    inputhandlers::RegisterBefore(&escape, reinterpret_cast<RE::BSInputEventUser*>(controls->menuOpenHandler),
        "Pip-Boy: MenuOpenHandler not registered; Esc keeps opening the pause menu");
}

void Equip(RE::Actor* actor, bool cull)
{
    // Weapon-switch culling normally lasts until an animation event, which is paused here. The same bit
    // hides a holstered weapon (WeaponSheatheHandler sets it), so keep it while the weapon is put away.
    if (state.quick && !state.raising && actor == RE::PlayerCharacter::GetSingleton() && actor->GetWeaponMagicDrawn())
        cull = false;
    originalEquip(actor, cull);
}

void UpdateEquipment()
{
    focusedOnUi.store(Focus());
    if (!state.quick || state.raising || state.equipmentQueued || !focusedOnUi.load()) return;
    auto* tasks = F4SE::GetTaskInterface();
    if (!tasks) return;
    state.equipmentQueued = true;
    const auto epoch = state.generation.load();
    tasks->AddTask([epoch] {
        if (epoch != state.generation) return;
        state.equipmentQueued = false;
        if (!state.quick || state.raising || !focusedOnUi.load()) return;
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !player->currentProcess || !player->Get3D()) return;
        // Leave model/skeleton rebuilds with the stock actor update after the paused menu closes.
        // Also release a swap begun in wrist view before switching to Quick-Boy; a holstered weapon stays hidden.
        if (player->GetWeaponMagicDrawn())
            player->currentProcess->SetWeaponBonesCulled(*player, false, RE::WEAPON_CULL_TYPE::kWeaponSwitch);
    });
}

void Advance(RE::PipboyMenu* menu, float delta, std::uint64_t time)
{
    originalAdvance(menu, delta, time);
    ReadSettings();
    auto* manager = Manager::GetSingleton();
    // OnPipboyOpenAnimFailed drops the flag when FO4 refuses the raise.
    if (state.raising && (!manager->pipboyOpening || Clock::now() - raisingStarted > std::chrono::seconds(4))) {
        EndRaise(*manager);
        EnterQuick();
        spdlog::warn("Quick-Boy: the arm did not come up; flat view retained");
        if (std::exchange(state.closeQueued, false)) Close(manager, false);
    }
    // FO4 ends a close on the arm's "pipboyClosed" alone and takes no input until then: without it the menu stays for good.
    // OnPipboyCloseAnim removes the menu, so with the menu still here it has not run yet.
    // Counted in drawn frames, so a loading hitch doesn't cut a close short.
    closingFor = manager->pipboyClosing ? closingFor + std::min(delta, 0.1F) : 0.0F;
    if (closingFor > 4.0F) {
        closingFor = 0.0F;
        RemoveMenu(manager);
        spdlog::warn("Quick-Boy: the arm never reported its close; Pip-Boy closed without it");
    }
    if (state.quick && !state.raising) {
        HideViewModel(true);
        UpdateEquipment();
        PlaceScreen();
        Tint(*menu);
        if (auto* ui = RE::UI::GetSingleton())
            if (const auto menuPtr = menurefs::Get(kBackground)) {
                auto* background = static_cast<Background*>(menuPtr.get());
                background->Fit();
                Tint(*background);
            }
    }
    if (movieReady && Focus() && !state.raising && !armForTape && options.preferred != state.quick && options.enabled) RequestToggle();
}

void Removed(RE::PipboyMenu* menu)
{
    focusedOnUi.store(false);
    // A Quick-Boy menu removed without Close (a load, a forced stack clear) still gives the camera back.
    if (auto* camera = RE::PlayerCamera::GetSingleton(); camera && state.quick) originalStopCamera(camera);
    if (state.raising) EndRaise(*Manager::GetSingleton());
    state.Reset();
    pendingTape = nullptr;
    armForTape = false;
    RestoreView();
    saved = {};
    if (auto* renderer = FlatRenderer()) renderer->Disable();
    HideViewModel(false);
    originalRemoved(menu);
}

RE::BSEventNotifyControl Graph(Manager* manager, const RE::BSAnimationGraphEvent& event,
    RE::BSTEventSource<RE::BSAnimationGraphEvent>* source)
{
    if (state.raising) {
        // Not at "pipboyLightOff", which the arm sends as it starts up.
        // The graph's thread is not the UI thread, which advances the Pip-Boy movie RestoreView changes.
        if (event.tag == "pipboyOpened")
            F4SE::GetTaskInterface()->AddUITask([epoch = state.generation.load()] {
                if (state.raising && state.generation == epoch) FinishArm();
            });
        return RE::BSEventNotifyControl::kContinue;
    }
    if (state.quick) return RE::BSEventNotifyControl::kContinue;
    return originalGraph(manager, event, source);
}

bool Calls(std::uintptr_t site, std::uintptr_t target)
{
    std::int32_t displacement;
    std::memcpy(&displacement, reinterpret_cast<const void*>(site + 1), sizeof(displacement));
    return *reinterpret_cast<const std::uint8_t*>(site) == 0xE8 && site + 5 + displacement == target;
}

std::vector<void*> hooks;
template<class Fn>
bool Hook(REL::VariantID id, Fn replacement, Fn& original)
{
    auto* target = reinterpret_cast<void*>(REL::Relocation<std::uintptr_t>{id}.address());
    if (MH_CreateHook(target, reinterpret_cast<void*>(replacement), reinterpret_cast<void**>(&original)) != MH_OK) return false;
    hooks.push_back(target);
    return true;
}
}

ViewHint UpdateViewHint(bool allowed)
{
    if (!installed) return {};
    ReadSettings();
    // The hint never touches the cursor constraint: the mouse is never constrained, and re-applying the controller's
    // Pip-Boy constraint each time the hint hides (tab-switch and screen FX animations) clamps the cursor to a corner.
    const bool visible = allowed && Focus() && movieReady && options.enabled && !state.raising;
    if (!visible) return {};
    return {true, state.quick ? fusionhud::i18n::Text("$FusionHUD_PipBoyTitle", "PIP-BOY") : fusionhud::i18n::Text("$FusionHUD_QuickBoyTitle", "QUICK-BOY"), KeyName(options.key), options.controller ? "Xenon_Select" : "", DisplayColor()};
}

bool ToggleView()
{
    return installed && RequestToggle();
}

void InstallScreenColor()
{
    ArmAndWrite(REL::Relocation<std::uintptr_t>{RE::VTABLE::ImageSpaceEffectPipboyScreen[0]}, 0x09, originalScreenParams, ScreenParams);
    // GameMenuBase's CacheShaderFXQuadsForRenderer_Impl, which none of the three replaces.
    for (const auto table : {RE::VTABLE::TerminalMenu[0], RE::VTABLE::TerminalHolotapeMenu[0], RE::VTABLE::PipboyHolotapeMenu[0]})
        ArmAndWrite(REL::Relocation<std::uintptr_t>{table}, 0x10, originalScreenQuads, ScreenQuads);
}

void Install()
{
    if (installed) return;
    auto* ui = RE::UI::GetSingleton();
    if (!ui || !F4SE::GetTaskInterface()) return;
    if (OtherProvider()) { spdlog::info("Quick-Boy: Baka owns Pip-Boy presentation; view hooks disabled"); return; }
    if (settings::HintsOnly()) { spdlog::info("Quick-Boy: Pip-Boy hotkey hints only; view hooks not installed"); return; }
    InstallEscape();
    const auto lower = REL::Relocation<std::uintptr_t>{RE::ID::PipboyManager::LowerPipboy}.address() + 0x46;
    const auto raise = REL::Relocation<std::uintptr_t>{RE::ID::PipboyManager::RaisePipboy}.address() + 0xC6;
    const auto armor = REL::Relocation<std::uintptr_t>{RE::ID::PowerArmor::ActorInPowerArmor}.address();
    if (!Calls(lower, armor) || !Calls(raise, armor)) {
        spdlog::error("Quick-Boy: lower/raise call sites differ; normal view retained"); return;
    }
    const auto status = MH_Initialize();
    if (status != MH_OK && status != MH_ERROR_ALREADY_INITIALIZED) return;
    const bool created =
        Hook(RE::ID::Interface3D::GetByName, GetRenderer, originalRenderer) &&
        Hook(ids::QuickBoy::DrawModel, DrawModel, originalDrawModel) &&
        Hook(ids::QuickBoy::DrawPostFX, PostFX, originalPostFX) &&
        Hook(ids::QuickBoy::GetWorldPointFromScreenPoint, WorldPoint, originalWorldPoint) &&
        Hook(RE::ID::PipboyManager::PlayPipboyOpenAnim, Open, originalOpen) &&
        Hook(RE::ID::PipboyManager::PlayPipboyCloseAnim, Close, originalClose) &&
        Hook(RE::ID::PipboyManager::AddMenuToPipboy, AddMenu, originalAdd) &&
        Hook(ids::QuickBoy::EnablePipboyShader, EnableShader, originalShader) &&
        Hook(RE::ID::PipboyManager::InitPipboy, Init, originalInit) &&
        Hook(RE::ID::PipboyManager::RefreshPipboyRenderSurface, Refresh, originalRefresh) &&
        Hook(RE::ID::PipboyManager::RaisePipboy, Raise, originalRaise) &&
        Hook(RE::ID::PipboyManager::LowerPipboy, Lower, originalLower) &&
        Hook(RE::ID::ImageSpaceModifierInstanceForm::Trigger2, Blur, originalBlur) &&
        Hook(RE::ID::PipboyManager::UpdateCursorConstraint, Cursor, originalCursor) &&
        Hook(RE::ID::PipboyManager::PlayPipboyLoadHolotapeAnim, Holotape, originalHolotape) &&
        Hook(RE::ID::PipboyManager::OnPipboyOpenAnim, OpenEvent, originalOpenEvent) &&
        Hook(RE::ID::PipboyManager::OnPipboyCloseAnim, CloseEvent, originalCloseEvent) &&
        Hook(RE::ID::PlayerCamera::StartPipboyMode, StartCamera, originalStartCamera) &&
        Hook(RE::ID::PlayerCamera::StopPipboyMode, StopCamera, originalStopCamera) &&
        Hook(RE::ID::PlayerControls::DoAction, Action, originalAction) &&
        Hook(RE::ID::Actor::HandleItemEquip, Equip, originalEquip);
    bool enabled = created;
    if (created) for (auto* target : hooks) if (MH_EnableHook(target) != MH_OK) { enabled = false; break; }
    if (!enabled) {
        for (auto* target : hooks) { MH_DisableHook(target); MH_RemoveHook(target); }
        hooks.clear();
        spdlog::error("Quick-Boy: a hook is unavailable or already owned; normal view retained"); return;
    }
    static REL::Trampoline trampoline{"FusionHUD_QuickBoy"};
    trampoline.create(32);
    trampoline.write_call<5>(lower, LowerWithoutAnimation);
    trampoline.write_call<5>(raise, LowerWithoutAnimation);
    REL::Relocation<std::uintptr_t> table{RE::VTABLE::PipboyMenu[0]};
    ArmAndWrite(table, 0x03, originalMessage, ProcessMessage);
    ArmAndWrite(table, 0x04, originalAdvance, Advance);
    ArmAndWrite(table, 0x0C, originalRemoved, Removed);
    REL::Relocation<std::uintptr_t> input{RE::VTABLE::PipboyMenu[1]};
    ArmAndWrite(input, 0x08, originalButton, Button);
    REL::Relocation<std::uintptr_t> graph{RE::VTABLE::PipboyManager[0]};
    ArmAndWrite(graph, 0x01, originalGraph, Graph);
    REL::Relocation<std::uintptr_t> holo{RE::VTABLE::PipboyHolotapeMenu[0]};
    ArmAndWrite(holo, 0x03, originalHolotapeMessage, HolotapeMessage);
    REL::Relocation<std::uintptr_t> terminal{RE::VTABLE::TerminalMenu[0]};
    ArmAndWrite(terminal, 0x03, originalTerminalMessage, TerminalMessage);
    ui->RegisterMenu(kBackground, [](const RE::UIMessage&) -> RE::IMenu* {
        if (preparedBackground) return preparedBackground.release();
        return new Background();
    });
    static Watch watch;
    ui->RegisterSink<RE::MenuOpenCloseEvent>(&watch);
    installed = true;
    spdlog::info("Quick-Boy: presentation hooks installed; F11 / View tap / view button, normal menu pause retained");
}

void BeforeLoad()
{
    if (!installed) return;
    const bool wasRaising = state.raising;
    state.Reset();
    pendingTape = nullptr;
    armForTape = false;
    if (wasRaising) {
        if (auto* manager = Manager::GetSingleton()) {
            EndRaise(*manager);
            manager->StopAnimationGraphListening();
        }
        if (auto* camera = RE::PlayerCamera::GetSingleton()) originalStopCamera(camera);
    }
    RestoreView();
    saved = {};
    if (auto* renderer = FlatRenderer()) renderer->Disable();
    HideViewModel(false);
    Queue(kBackground, RE::UI_MESSAGE_TYPE::kHide);
    UpdateViewHint(false);
    settingsRead = {};
}
}
