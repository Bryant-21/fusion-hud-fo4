#include "pch.h"
#include "workshop/Icons.h"
#include "GameIDs.h"
#include "core/PathText.h"
#include "transfer/Preview.h"
#include "workshop/Pieces.h"
#include "workshop/core/IconRules.h"
#include "fusionframework/Config.h"
#include "fusionframework/ModelPreviewRules.h"
#include "fusionframework/Paths.h"

#include <RE/B/BSGraphics.h>
#include <RE/I/Interface3D.h>
#include <RE/N/NiCamera.h>
#include <RE/N/NiCloningProcess.h>
#include <RE/N/NiUpdateData.h>
#include <d3d11.h>
#include <chrono>
#include <deque>
#include <filesystem>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

namespace fusionhud::workshop::icons {
namespace {
using Clock = std::chrono::steady_clock;
using Renderer = RE::Interface3D::Renderer;
constexpr auto kRendererName = "FusionHUDWorkshopIconBake";
constexpr auto kLoaderName = "FusionHUDWorkshopIconLoad";
// The object fills a square this many pixels across in the middle of the full-frame target: four samples per
// thumbnail pixel, and a small readback.
constexpr unsigned kRenderSide = 512;
// FO4 objects face -Y. The camera stands in front, turned toward the object's right and raised.
constexpr float kYaw = 0.52F, kElevation = 0.35F;
constexpr auto kLoadTimeout = std::chrono::seconds(5);
// A pending material swap keeps the loaded model culled; past this the unswapped model is drawn.
constexpr auto kSwapWait = std::chrono::seconds(1);
// FO4 asks for full-resolution textures as the model enters the inventory manager; they stream in afterwards.
constexpr auto kSettle = std::chrono::milliseconds(250);

struct Job {
    Bake request;
    Clock::time_point started, loaded;
    RE::NiPointer<RE::NiNode> model;
};
struct Readback {
    ID3D11Texture2D* black{};
    ID3D11Texture2D* white{};
    bool bgra{};
    void Release()
    {
        if (black) black->Release();
        if (white) white->Release();
        black = white = nullptr;
    }
};

std::mutex mutex;
std::deque<Bake> wanted;
std::vector<Bake> asked;
// A big mod's category asks for tens of thousands of rows per refresh; a linear duplicate check made that quadratic.
std::unordered_set<std::string> askedTextures;
std::optional<Job> job;
Readback readback;
std::unordered_set<std::string> failed;
// Baked, with the worker still writing the file: the next refresh asks for them again and baked each twice.
std::unordered_set<std::string> writing;
std::mutex bakedMutex;
std::unordered_map<std::string, bool> bakedFiles;
// One loader for a run of bakes, as item icons keep theirs: building a Preview per icon (HUDGlassFlat, a
// renderer, an Inventory3DManager) hitched the frame every bake while the menu baked a category.
transfer::Preview loader;
bool loaderOpen{};
Renderer* renderer{};

std::filesystem::path DataPath(const std::string& texture)
{
    static const auto data = fusionframework::paths::GameRoot() / "Data";
    return data / texture;
}

void Fail(std::string_view reason)
{
    spdlog::warn("Workshop icons: no thumbnail for {:08X}: {}", job->request.form, reason);
    failed.insert(job->request.texture);
    job.reset();
    readback.Release();
    loader.Unload();
}

void Freeze(RE::NiAVObject& object)
{
    object.controllers.reset();
    object.collisionObject.reset();
    object.userData = 0;
    object.fadeAmount = 1;
    // A cloned fade node starts fully faded out and only the world's fade manager raises it; the forward pass
    // drops every shape under a zero fade, so each bake drew nothing. Same writes as the companion portraits.
    if (auto* fade = object.IsFadeNode()) {
        fade->currentFade = fade->currentDecalFade = fade->previousMaxA = 1;
        fade->flags.flags |= 0x8000 | 0x2000000000;
    }
    // The forward draw has no Face or SkinTint shaders (see B21_Teams' companion portraits), so NPC recipes such as
    // vendors and turrets with skin would lose those shapes. The pass cache only rebuilds on a state change.
    if (auto* geometry = object.IsGeometry())
        if (auto* shader = static_cast<RE::BSShaderProperty*>(geometry->properties[1].get())) {
            constexpr std::uint64_t plain = ~((1ULL << 10) | (1ULL << 21));
            const auto* rtti = shader->GetRTTI();
            auto& flags = reinterpret_cast<std::uint64_t&>(shader->flags);
            if (rtti && rtti->GetName() && std::string_view{rtti->GetName()} == "BSLightingShaderProperty" &&
                (flags & ~plain)) {
                flags &= plain;
                shader->lastRenderPassState = 0x7FFFFFFF;
            }
        }
    if (auto* node = object.IsNode())
        for (auto& child : node->children) if (child) Freeze(*child);
}

RE::NiPointer<RE::NiNode> Capture(RE::NiAVObject& source)
{
    RE::NiCloningProcess cloning{};
    cloning.copyType = RE::NiCloningProcess::CopyType::kCopyExact;
    cloning.scale = {1, 1, 1};
    RE::NiPointer<RE::NiObject> clone{source.CreateClone(cloning)};
    source.ProcessClone(cloning);
    auto* root = clone ? clone->IsNode() : nullptr;
    if (!root) return {};
    Freeze(*root);
    root->SetAppCulled(false);
    root->local.rotate.MakeIdentity();
    root->local.translate = {0, 0, 0};
    root->local.scale = 1;
    RE::NiUpdateData update;
    root->Update(update);
    const auto& bound = root->worldBound;
    if (!std::isfinite(bound.fRadius) || bound.fRadius <= 0) return {};
    return RE::NiPointer<RE::NiNode>{root};
}

bool PrepareRenderer()
{
    using namespace RE::Interface3D;
    if (renderer) return true;
    renderer = Renderer::Create(kRendererName, RE::UI_DEPTH_PRIORITY::kHUD, 0, true);
    if (!renderer) return false;
    renderer->Offscreen_SetRenderTargetSize(OffscreenMenuSize::kFullFrame);
    renderer->Offscreen_SetPostEffect(PostEffect::kNone);
    renderer->Offscreen_SetClearRenderTarget(true);
    renderer->Offscreen_SetClearDepthStencil(true);
    renderer->customRenderTarget = renderer->customSwapTarget = -1;
    // Each call allocates a new light; the direction is set per render below.
    renderer->Offscreen_SetDirectionalLight(0, 0, {1, 1, 1}, 1);
    renderer->Disable();
    return true;
}

ID3D11Texture2D* CopyCentre(unsigned width, unsigned height, unsigned side, bool& bgra)
{
    auto* graphics = RE::BSGraphics::GetRendererData();
    auto* targets = RE::BSGraphics::RenderTargetManager::GetSingleton();
    if (!graphics || !targets || !graphics->device || !graphics->context) return nullptr;
    auto* source = reinterpret_cast<ID3D11Texture2D*>(targets->GetRenderTarget(63).texture);
    if (!source) return nullptr;
    D3D11_TEXTURE2D_DESC description{};
    source->GetDesc(&description);
    bgra = description.Format == DXGI_FORMAT_B8G8R8A8_UNORM || description.Format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
    if ((!bgra && description.Format != DXGI_FORMAT_R8G8B8A8_UNORM && description.Format != DXGI_FORMAT_R8G8B8A8_UNORM_SRGB) ||
        description.SampleDesc.Count != 1 || description.Width < width || description.Height < height) return nullptr;
    description.Width = description.Height = side;
    description.MipLevels = description.ArraySize = 1;
    description.Usage = D3D11_USAGE_STAGING;
    description.BindFlags = description.MiscFlags = 0;
    description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    auto* device = reinterpret_cast<ID3D11Device*>(graphics->device);
    auto* context = reinterpret_cast<ID3D11DeviceContext*>(graphics->context);
    ID3D11Texture2D* staging{};
    if (FAILED(device->CreateTexture2D(&description, nullptr, &staging))) return nullptr;
    const unsigned left = (width - side) / 2, top = (height - side) / 2;
    const D3D11_BOX box{left, top, 0, left + side, top + side, 1};
    context->CopySubresourceRegion(staging, 0, 0, 0, 0, source, 0, &box);
    return staging;
}

void Aim(RE::NiCamera& camera, const RE::NiBound& bound, unsigned width, unsigned height, unsigned side)
{
    const float cosine = std::cos(kElevation);
    const RE::NiPoint3 toCamera{-std::sin(kYaw) * cosine, -std::cos(kYaw) * cosine, std::sin(kElevation)};
    const auto direction = -toCamera;
    auto up = RE::NiPoint3{0, 0, 1} - direction * direction.Dot({0, 0, 1});
    up.Unitize();
    const auto right = direction.Cross(up);
    const float radius = bound.fRadius, distance = radius * 4;
    camera.local.translate = bound.center + toCamera * distance;
    // FO4 stores the camera basis in rows: view direction, up, right. Columns aimed it away from the model.
    camera.local.rotate.entry[0] = {direction.x, direction.y, direction.z, 0};
    camera.local.rotate.entry[1] = {up.x, up.y, up.z, 0};
    camera.local.rotate.entry[2] = {right.x, right.y, right.z, 0};
    // The bound's silhouette, with a margin, spans the centre square; the frustum covers the whole target.
    const float tangent = 1.05F * radius / std::sqrt(distance * distance - radius * radius);
    const float halfWidth = tangent * width / side, halfHeight = tangent * height / side;
    camera.viewFrustum = {-halfWidth, halfWidth, halfHeight, -halfHeight, distance - radius * 1.5F, distance + radius * 1.5F, false};
    RE::NiUpdateData update;
    camera.Update(update);
    // A key light from above the camera's left shoulder; directional lights travel along row 0, like the camera.
    // CommonLib only declares NiDirectionalLight; it derives singly from NiLight and NiAVObject.
    if (auto* light = reinterpret_cast<RE::NiAVObject*>(renderer->directionalLight)) {
        auto shine = direction + right * 0.5F - up * 0.7F;
        shine.Unitize();
        auto lightUp = up - shine * shine.Dot(up);
        lightUp.Unitize();
        const auto lightRight = shine.Cross(lightUp);
        light->local.rotate.entry[0] = {shine.x, shine.y, shine.z, 0};
        light->local.rotate.entry[1] = {lightUp.x, lightUp.y, lightUp.z, 0};
        light->local.rotate.entry[2] = {lightRight.x, lightRight.y, lightRight.z, 0};
        light->Update(update);
        renderer->needsLightSetupOffscreen = true;
    }
}

void Render()
{
    if (!PrepareRenderer()) return Fail("renderer unavailable");
    auto* camera = renderer->nativeAspect.get();
    const auto width = renderer->Offscreen_GetRenderTargetWidth(), height = renderer->Offscreen_GetRenderTargetHeight();
    if (!camera || !width || !height) return Fail("render target unavailable");
    const auto side = std::min({kRenderSide, width, height});
    const transfer::KeepVatsTargets keep;
    Aim(*camera, job->model->worldBound, width, height, side);
    renderer->Offscreen_Set3D(job->model.get());
    renderer->Offscreen_Enable3D(true);
    renderer->Enable();
    using Draw = void (*)(Renderer*);
    static REL::Relocation<Draw> draw{RE::ID::Interface3D::RenderPrepassesAndMenus};
    bool bgra{};
    const fusionframework::modelpreview::FullSize full{*RE::BSGraphics::RenderTargetManager::GetSingleton()};
    renderer->Offscreen_SetBackgroundColor({0, 0, 0, 1});
    draw(renderer);
    readback.black = CopyCentre(width, height, side, bgra);
    renderer->Offscreen_SetBackgroundColor({1, 1, 1, 1});
    draw(renderer);
    readback.white = CopyCentre(width, height, side, bgra);
    readback.bgra = bgra;
    renderer->Disable();
    renderer->Offscreen_Clear3D();
    job->model.reset();
    if (!readback.black || !readback.white) Fail("render target unreadable");
}

// Stock pictures an actor recipe without menu art by the first art object sharing one of the actor's keywords
// (WorkshopMenuNode::VisitSelectedChildren).
const RE::BGSArtObject* ArtOf(const RE::TESNPC& npc)
{
    static std::unordered_map<const RE::TESNPC*, const RE::BGSArtObject*> known;
    auto* data = RE::TESDataHandler::GetSingleton();
    if (!data) return nullptr;
    const auto [found, fresh] = known.try_emplace(&npc);
    if (!fresh) return found->second;
    for (const auto* art : data->GetFormArray<RE::BGSArtObject>())
        for (std::uint32_t i = 0; art && i < npc.numKeywords; ++i)
            if (npc.keywords[i] && art->HasKeyword(npc.keywords[i])) return found->second = art;
    return nullptr;
}

bool Save(const std::vector<std::uint8_t>& dds, const std::filesystem::path& path)
{
    return fusionframework::config::WriteFile(path, dds);
}

void Finish()
{
    auto* graphics = RE::BSGraphics::GetRendererData();
    auto* context = graphics ? reinterpret_cast<ID3D11DeviceContext*>(graphics->context) : nullptr;
    D3D11_MAPPED_SUBRESOURCE black{}, white{};
    if (!context) return Fail("readback failed");
    // The copy was queued a tick ago; if the GPU has not finished it, try again next tick instead of stalling the frame.
    auto mapped = context->Map(readback.black, 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &black);
    if (mapped == DXGI_ERROR_WAS_STILL_DRAWING) return;
    if (FAILED(mapped)) return Fail("readback failed");
    mapped = context->Map(readback.white, 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &white);
    if (FAILED(mapped)) {
        context->Unmap(readback.black, 0);
        if (mapped == DXGI_ERROR_WAS_STILL_DRAWING) return;
        return Fail("readback failed");
    }
    D3D11_TEXTURE2D_DESC description{};
    readback.black->GetDesc(&description);
    const auto side = static_cast<int>(description.Width);
    const auto icon = ComposeIcon(
        {static_cast<const std::uint8_t*>(black.pData), black.RowPitch, side, side, readback.bgra},
        {static_cast<const std::uint8_t*>(white.pData), white.RowPitch, side, side, readback.bgra});
    context->Unmap(readback.white, 0);
    context->Unmap(readback.black, 0);
    readback.Release();
    if (!icon) return Fail("the model drew nothing");
    // The file is written off the game thread; the row counts as baked once it is on disk.
    writing.insert(job->request.texture);
    std::thread([dds = IconDds(*icon), texture = job->request.texture, form = job->request.form] {
        // An escape from a detached thread is std::terminate; the row then stays unbaked for the session.
        try {
            const auto path = DataPath(texture);
            const bool saved = Save(dds, path);
            if (saved) {
                const std::lock_guard lock(bakedMutex);
                bakedFiles[texture] = true;
            } else {
                spdlog::warn("Workshop icons: no thumbnail for {:08X}: could not write {}", form, pathtext::Utf8(path));
            }
            const std::lock_guard lock(mutex);
            writing.erase(texture);
            if (!saved) failed.insert(texture);
        } catch (const std::exception& e) {
            spdlog::warn("Workshop icons: no thumbnail for {:08X}: {}", form, e.what());
        }
    }).detach();
    spdlog::info("Workshop icons: baked {:08X} in {} ms", job->request.form,
        std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - job->started).count());
    job.reset();
}

void Step()
{
    if (readback.black) return Finish();
    if (!job) {
        while (!wanted.empty() && !job) {
            auto next = std::move(wanted.front());
            wanted.pop_front();
            if (!failed.contains(next.texture) && !writing.contains(next.texture) && !Baked(next.texture))
                job = Job{std::move(next), Clock::now()};
        }
        if (!job) {
            if (std::exchange(loaderOpen, false)) loader.Close();
            return;
        }
    }
    const auto now = Clock::now();
    if (!job->model) {
        auto* object = RE::TESForm::GetFormByID<RE::TESBoundObject>(job->request.form);
        if (!object) return Fail("form is gone");
        loaderOpen = true;
        auto* model = loader.PollModel(object, nullptr, kLoaderName);
        if (!model || (model->GetAppCulled() && now - job->started < kSwapWait)) {
            if (now - job->started > kLoadTimeout) Fail("model did not load");
            return;
        }
        job->model = Capture(*model);
        loader.Unload();
        if (!job->model) return Fail("model has no bound");
        job->loaded = now;
        return;
    }
    if (now - job->loaded >= kSettle) Render();
}
}

std::optional<Bake> Describe(const RE::TESForm* form)
{
    auto* object = form ? form->As<RE::TESBoundObject>() : nullptr;
    const auto key = modify::Identity(form);
    if (!object || key.plugin.empty()) return std::nullopt;
    const auto* model = RE::fallout_cast<const RE::TESModel*>(form);
    const char* path = model ? model->GetModel() : nullptr;
    if ((!path || !*path) && !object->Is(RE::ENUM_FORM_ID::kNPC_)) return std::nullopt;
    return Bake{object->GetFormID(), BakedIconTexture(key.plugin, key.object, path ? path : "")};
}

std::string Thumbnail(const RE::TESForm* form)
{
    const auto bake = Describe(form);
    if (!bake) return {};
    if (Baked(bake->texture)) return pathtext::Utf8(File(bake->texture));
    if (form->Is(RE::ENUM_FORM_ID::kNPC_)) return {};  // transfer::Preview loads no actors
    const std::lock_guard lock(mutex);
    if (askedTextures.insert(bake->texture).second) asked.push_back(*bake);
    return {};
}

std::string Thumbnail(const RE::BGSConstructibleObject* recipe, const RE::TESForm* object) { return Thumbnail(Pictured(recipe, object)); }

const RE::TESForm* Pictured(const RE::BGSConstructibleObject* recipe, const RE::TESForm* object)
{
    // FO4's workshop bar shows the recipe's menu art instead of the object when it has one.
    static REL::Relocation<RE::BGSArtObject* (*)(const RE::BGSConstructibleObject*)> menuArt{ids::Workshop::GetMenuArt};
    const RE::BGSArtObject* art = recipe ? menuArt(recipe) : nullptr;
    const auto* made = object ? object : recipe ? recipe->GetCreatedItem() : nullptr;
    if (const auto* npc = !art && made ? made->As<RE::TESNPC>() : nullptr) art = ArtOf(*npc);
    return art ? art : made;
}

bool Baked(const std::string& texture)
{
    // The list asks for every row on every refresh; only this baker adds thumbnails while the game runs.
    const std::lock_guard lock(bakedMutex);
    if (const auto found = bakedFiles.find(texture); found != bakedFiles.end()) return found->second;
    std::error_code error;
    return bakedFiles[texture] = std::filesystem::exists(DataPath(texture), error);
}

std::filesystem::path File(const std::string& texture) { return DataPath(texture); }

void Tick()
{
    const std::lock_guard lock(mutex);
    if (!asked.empty()) {
        wanted.assign(std::make_move_iterator(asked.begin()), std::make_move_iterator(asked.end()));
        asked.clear();
        askedTextures.clear();
    }
    Step();
}

void Stop()
{
    const std::lock_guard lock(mutex);
    wanted.clear();
    asked.clear();
    askedTextures.clear();
    job.reset();
    readback.Release();
    loader.Close();
    loaderOpen = false;
    if (renderer) {
        renderer->Disable();
        renderer->Offscreen_Clear3D();
    }
}
}
