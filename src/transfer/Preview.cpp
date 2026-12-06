#include "pch.h"
#include "transfer/Preview.h"
#include "GameIDs.h"
#include "transfer/core/PreviewRules.h"
#include <MinHook.h>
#include <RE/B/BSGraphics.h>
#include <RE/B/BSModelDB.h>
#include <RE/B/BSTriShape.h>
#include <RE/I/Interface3D.h>
#include <RE/I/Inventory3DManager.h>
#include <RE/N/NiCamera.h>
#include <RE/N/NiCloningProcess.h>
#include <RE/N/NiUpdateData.h>
#include <chrono>
#include <cmath>
#include <span>

#undef near

namespace fusionhud::transfer {
namespace {
// LoadedInventoryModel (1.10.155 PDB; the same 0xA0 layout in 1.11.221): spModel, the placement
// interpolator's Finish and bFinished, pLightOffsetNode and pRenderCamera. Until bFinished the
// manager rewrites the model's rotation and translation (and the light node's) every frame.
struct LoadedModel {
    std::byte pad0[0x10];
    RE::NiAVObject* model;
    std::byte pad1[0x48];
    RE::NiPoint3 finishPosition;
    RE::NiQuaternion finishRotation;
    std::byte pad2[0x08];
    bool finished;
    std::byte pad3[0x03];
    RE::NiAVObject* lightOffset;
    std::byte pad4[0x08];
    RE::NiCamera* camera;
};
static_assert(offsetof(LoadedModel, model) == 0x10 && offsetof(LoadedModel, finishPosition) == 0x60 &&
              offsetof(LoadedModel, finishRotation) == 0x6C && offsetof(LoadedModel, finished) == 0x84 &&
              offsetof(LoadedModel, lightOffset) == 0x88 && offsetof(LoadedModel, camera) == 0x98 &&
              sizeof(LoadedModel) == 0xA0);

// CommonLib's Inventory3DManager puts loadedModels at +28 (it lacks the padding after modelScale);
// the PDB's LoadedModelsA is at +30 with its size at +40, in OG and AE.
std::span<LoadedModel> LoadedModels(RE::Inventory3DManager& manager)
{
    const auto array = reinterpret_cast<std::uintptr_t>(&manager) + 0x30;
    return { *reinterpret_cast<LoadedModel**>(array), *reinterpret_cast<const std::uint32_t*>(array + 0x10) };
}

// With bUseBoundForScale the manager centres the model's bound on the screen point, radius * z / 100
// from the camera: 6 radii keeps any item clear of the camera before the pose scales it.
constexpr float kRewardDepth = 600.0F;
constexpr float kRewardSize = 0.30F;
// The reward model stays up 138 frames at 30 fps and turns once in that time.
constexpr float kSpinSeconds = 138.0F / 30.0F;
constexpr float kTurn = 6.2831853F;
constexpr std::uint64_t kAppCulled = 1;  // NiAVObject flag bit 0

// The manager's own quaternion-to-matrix conversion: the transpose of the usual rotation.
RE::NiMatrix3 Rotation(const RE::NiQuaternion& q)
{
    RE::NiMatrix3 m;
    m.entry[0] = { 1 - 2 * (q.y * q.y + q.z * q.z), 2 * (q.x * q.y + q.w * q.z), 2 * (q.x * q.z - q.w * q.y), 0 };
    m.entry[1] = { 2 * (q.x * q.y - q.w * q.z), 1 - 2 * (q.x * q.x + q.z * q.z), 2 * (q.y * q.z + q.w * q.x), 0 };
    m.entry[2] = { 2 * (q.x * q.z + q.w * q.y), 2 * (q.y * q.z - q.w * q.x), 1 - 2 * (q.x * q.x + q.y * q.y), 0 };
    return m;
}

// The manager's own bound (nsInventory3DManager::CalcWorldBound): it puts this bound's centre on the
// screen point and keeps it there while turning. NiAVObject::worldBound also counts lights, particles
// and sight glows, so fitting to it scaled items off that point and to the wrong size.
RE::NiBound ItemBound(RE::NiAVObject* model)
{
    using Calc = void (*)(RE::NiAVObject*, RE::NiBound&);
    static REL::Relocation<Calc> calc{ids::InventoryPreview::CalcWorldBound};
    RE::NiBound bound{};
    calc(model, bound);
    return bound;
}

// VatsEffectControl's targets: a BSTArray of VatsEffectTarget smart pointers (data at +0, size at +0x10), each target's
// reference count at its +0. AddTarget restarts the outline's burst, two floats at +0xBC (OG 163 and AE 240 alike).
std::uintptr_t VatsControl()
{
    static REL::Relocation<std::uintptr_t> array{ids::Workshop::VatsTargets};
    return array.address();
}
std::span<void* const> VatsTargets()
{
    return { *reinterpret_cast<void* const* const*>(VatsControl()), *reinterpret_cast<const std::uint32_t*>(VatsControl() + 0x10) };
}
float* VatsBurst() { return reinterpret_cast<float*>(VatsControl() + 0xBC); }

// The workshop icon baker also brings furniture and statics, whose particle emitter shapes crash the bound pass.
// A skipped shape only leaves the bound.
using BoundGeometry = std::uint32_t (*)(void*, RE::BSGeometry*);
BoundGeometry originalBoundGeometry{};

preview::BufferCopy Copy(const RE::BSGraphics::Buffer* buffer)
{
    return buffer ? preview::BufferCopy{true, buffer->data != nullptr, buffer->invalidCpuData} : preview::BufferCopy{};
}

std::uint32_t SkipUnreadableGeometry(void* bound, RE::BSGeometry* geometry)
{
    auto* shape = geometry ? geometry->IsTriShape() : nullptr;
    const auto* data = shape ? static_cast<const RE::BSGraphics::TriShape*>(shape->rendererData) : nullptr;
    if (data && preview::BoundPassReadsNull(Copy(data->vertexBuffer), Copy(data->indexBuffer))) return 0;
    return originalBoundGeometry(bound, geometry);
}

void GuardBoundPass()
{
    static const bool installed = [] {
        auto* target = reinterpret_cast<void*>(REL::Relocation<std::uintptr_t>{ids::InventoryPreview::SetupBoundGeometry}.address());
        const auto init = MH_Initialize();
        if ((init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) ||
            MH_CreateHook(target, reinterpret_cast<void*>(&SkipUnreadableGeometry), reinterpret_cast<void**>(&originalBoundGeometry)) != MH_OK) {
            spdlog::error("Inventory previews: bound pass guard unavailable; a model with a particle emitter shape can crash");
            return false;
        }
        if (MH_EnableHook(target) != MH_OK) {
            MH_RemoveHook(target);
            spdlog::error("Inventory previews: bound pass guard enable failed");
            return false;
        }
        return true;
    }();
    (void)installed;
}
}

KeepVatsTargets::KeepVatsTargets()
{
    for (auto* target : VatsTargets()) {
        if (!target) continue;
        _InterlockedIncrement(static_cast<volatile long*>(target));
        targets_.push_back(target);
    }
    std::copy_n(VatsBurst(), 2, burst_);
}

KeepVatsTargets::~KeepVatsTargets()
{
    static REL::Relocation<void (*)(void* const*)> add{ids::Workshop::VatsAddTarget};
    static REL::Relocation<void (*)(void*)> destroy{ids::Workshop::VatsTargetDestroy};
    bool restored = false;
    for (auto* target : targets_) {
        if (const auto now = VatsTargets(); std::ranges::find(now, target) == now.end()) {
            add(&target);
            restored = true;
        }
        // As VatsEffectControl::ClearTargets frees a target nobody holds.
        if (_InterlockedDecrement(static_cast<volatile long*>(target)) == 0) {
            destroy(target);
            RE::free(target);
        }
    }
    if (restored) std::copy_n(burst_, 2, VatsBurst());
}

struct Preview::Impl {
    alignas(RE::Inventory3DManager) std::byte storage[sizeof(RE::Inventory3DManager)]{};
    RE::Inventory3DManager* manager{};
    RE::Interface3D::Renderer* renderer{};
    RE::TESBoundObject* shown{};
    const RE::ExtraDataList* shownExtra{};
    RE::NiAVObject* posed{};
    float rewardSize{kRewardSize};
    std::chrono::steady_clock::time_point spinTime;

    Impl(const char* rendererName, RE::UI_DEPTH_PRIORITY depth)
    {
        GuardBoundPass();
        RE::BSModelDB::DBTraits::ArgsType args{};
        args.prepareAfterLoad = args.performProcess = args.createFadeNode = args.loadTextures = true;
        RE::NiPointer<RE::NiNode> source;
        if (RE::BSModelDB::Demand("Interface/Objects/HUDGlassFlat.nif", &source, args) != RE::BSResource::ErrorCode::kNone || !source) return;
        RE::NiCloningProcess cloning{};
        cloning.copyType = RE::NiCloningProcess::CopyType::kCopyExact;
        cloning.scale = {1, 1, 1};
        RE::NiPointer<RE::NiObject> clone{source->CreateClone(cloning)};
        source->ProcessClone(cloning);
        auto* root = clone ? clone->IsNode() : nullptr;
        if (!root) return;
        root->local.translate = {0, 350, 0};
        RE::NiUpdateData update;
        root->Update(update);
        const RE::BSFixedString name{rendererName};
        using namespace RE::Interface3D;
        // Keep the movie in its own layer so preview post-effects cannot tint the UI.
        renderer = Renderer::Create(name, depth, 0, true);
        if (!renderer) return;
        renderer->MainScreen_SetBackgroundMode(BackgroundMode::kLive);
        renderer->MainScreen_SetScreenAttached3D(root);
        renderer->Offscreen_Set3D(root);
        renderer->Offscreen_SetRenderTargetSize(OffscreenMenuSize::kFullFrame);
        renderer->Offscreen_SetDisplayMode(ScreenMode::kScreenAttached, nullptr, "Materials\\Interface\\HUDGlassFlat.BGEM");
        renderer->MainScreen_EnableScreenAttached3DMasking("HUDShadow", nullptr);
        renderer->Offscreen_SetPostEffect(PostEffect::kNone);
        renderer->Enable(true);
        using Construct = RE::Inventory3DManager* (*)(void*);
        static REL::Relocation<Construct> construct{ids::InventoryPreview::Construct};
        manager = construct(storage);
        manager->str3DRendererName = name;
        manager->centerOnBoundCenter = true;
        manager->disableInputUserCount = 1;
        manager->Begin3D();
        manager->SetModelScreenPosition({0.5F, 0.41F, 1.0F}, true);
        manager->SetModelScale(0.20F);
        spdlog::info("{} inventory preview initialized", rendererName);
    }
    ~Impl()
    {
        if (manager) {
            manager->End3D();
            using Destroy = void (*)(RE::Inventory3DManager*);
            static REL::Relocation<Destroy> destroy{ids::InventoryPreview::Destroy};
            destroy(manager);
        }
        if (renderer) { renderer->Disable(); renderer->Release(); }
    }
    // Scales the model about its bound centre, which the manager has put on the screen point.
    static void Scale(LoadedModel& entry, float ratio)
    {
        auto* model = entry.model;
        const auto bound = ItemBound(model);
        const auto* parent = model->parent;
        const auto pivot = parent ? parent->world.rotate.Transpose() * (bound.center - parent->world.translate) * (1 / parent->world.scale) : bound.center;
        model->local.translate = pivot + (model->local.translate - pivot) * ratio;
        model->local.scale *= ratio;
        if (entry.lightOffset) entry.lightOffset->local.translate = model->local.translate;
        RE::NiUpdateData update;
        model->Update(update);
    }
    bool Capture(LoadedModel& entry)
    {
        auto* model = entry.model;
        if (!entry.camera) return false;
        model->local.translate = entry.finishPosition;
        model->local.rotate = Rotation(entry.finishRotation);
        if (entry.lightOffset) entry.lightOffset->local.translate = entry.finishPosition;
        RE::NiUpdateData update;
        model->Update(update);
        const auto bound = ItemBound(model);
        const auto& frustum = entry.camera->viewFrustum;
        const float halfHeight = (frustum.top - frustum.bottom) / 2;
        const float distance = frustum.ortho ? 1.0F : (bound.center - entry.camera->world.translate).Length();
        const float size = bound.fRadius / (distance * halfHeight);
        if (!(size > 0) || !std::isfinite(size)) return false;
        float depthScale = 1;
        if (!frustum.ortho) {
            const auto& depth = entry.camera->worldToCam[3];
            const float nearest = bound.center.x * depth[0] + bound.center.y * depth[1] +
                bound.center.z * depth[2] + depth[3] - rewardSize * distance * halfHeight;
            if (!(nearest > 0) || !std::isfinite(nearest)) return false;
            // Small armor's radius-based placement can lie entirely inside the UI camera's near plane.
            depthScale = std::max(1.0F, (frustum.near + 1) / nearest);
            const auto shift = (bound.center - entry.camera->world.translate) * (depthScale - 1);
            const auto* parent = model->parent;
            model->local.translate += parent ? parent->world.rotate.Transpose() * shift * (1 / parent->world.scale) : shift;
            model->Update(update);
        }
        Scale(entry, rewardSize / size * depthScale);
        entry.finished = true;
        return true;
    }
    void Resize(float size)
    {
        const auto models = LoadedModels(*manager);
        if (posed && !models.empty() && models.back().model == posed && size != rewardSize) Scale(models.back(), size / rewardSize);
        rewardSize = size;
    }
    // A freshly loaded model draws at the manager's own, much larger size until Capture scales it: it stays culled
    // until then, or it flashes oversized for the frames between its load and its pose.
    void HideUnposed()
    {
        const auto models = LoadedModels(*manager);
        if (!models.empty() && models.back().model && models.back().model != posed) models.back().model->flags.flags |= kAppCulled;
    }
    void Pose()
    {
        const auto models = LoadedModels(*manager);
        if (models.empty()) { posed = nullptr; return; }
        auto& entry = models.back();
        if (!entry.model) return;
        const auto now = std::chrono::steady_clock::now();
        if (entry.model != posed) {
            if (!Capture(entry)) {
                entry.model->flags.flags |= kAppCulled;
                return;
            }
            entry.model->flags.flags &= ~kAppCulled;
            posed = entry.model;
        } else {
            // The Pip-Boy's own turn: it pivots on the bound without lights, particles and sight glows
            // (nsInventory3DManager::CalcWorldBound) and re-centres every step, so nothing orbits.
            // Capped so a pause or hitch does not jump the turn.
            const RE::NiPoint2 turn{ std::min(std::chrono::duration<float>(now - spinTime).count(), 0.1F) * kTurn / kSpinSeconds, 0 };
            using Rotate = void (*)(RE::Inventory3DManager*, const RE::NiPoint2*);
            static REL::Relocation<Rotate> rotate{ids::InventoryPreview::RotateModel};
            rotate(manager, &turn);
        }
        spinTime = now;
    }
};

Preview::Preview() = default;
Preview::~Preview() = default;
void Preview::Display()
{
    if (!impl_ || !impl_->manager) return;
    const KeepVatsTargets keep;
    using Display = void (*)(RE::Inventory3DManager*);
    static REL::Relocation<Display> display{RE::ID::Inventory3DManager::Display};
    display(impl_->manager);
    // Reward previews are placed by Pose; a model the display just finished loading is not yet.
    if (impl_->manager->useBoundForScale) impl_->HideUnposed();
}
bool Preview::Show(RE::TESBoundObject* item, const RE::ExtraDataList* extra, float x, float y,
                   const char* rendererName, RE::UI_DEPTH_PRIORITY depth, float screenSize, bool postAA)
{
    if (!item || !std::isfinite(screenSize) || screenSize <= 0 || screenSize > 1) return false;
    const KeepVatsTargets keep;
    if (!impl_) {
        impl_ = std::make_unique<Impl>(rendererName, depth);
        // Centred on and placed by the model's bound, so weapons, armor and power armor come out alike.
        if (impl_->manager) impl_->manager->useBoundForScale = true;
    }
    if (!impl_->manager) return false;
    impl_->renderer->MainScreen_SetPostAA(postAA);
    impl_->Resize(screenSize);
    impl_->renderer->Enable(true);
    impl_->manager->SetModelScreenPosition({x, y, kRewardDepth}, true);
    if (impl_->shown != item || impl_->shownExtra != extra) {
        using Load = void (*)(RE::Inventory3DManager*, RE::TESForm*, const RE::ExtraDataList*, std::uint32_t);
        static REL::Relocation<Load> load{RE::ID::Inventory3DManager::LoadInventoryItem};
        load(impl_->manager, item, extra, 1);
        impl_->shown = item;
        impl_->shownExtra = extra;
    }
    impl_->Pose();
    const auto models = LoadedModels(*impl_->manager);
    return !models.empty() && models.back().model && models.back().model == impl_->posed;
}
RE::NiAVObject* Preview::PollModel(RE::TESBoundObject* item, const RE::ExtraDataList* extra, const char* rendererName)
{
    if (!item) return nullptr;
    const KeepVatsTargets keep;
    if (!impl_) impl_ = std::make_unique<Impl>(rendererName, RE::UI_DEPTH_PRIORITY::kStandard3DModel);
    if (!impl_->manager) return nullptr;
    Hide();
    if (impl_->shown != item || impl_->shownExtra != extra) {
        impl_->manager->ClearModel();
        using Load = void (*)(RE::Inventory3DManager*, RE::TESForm*, const RE::ExtraDataList*, std::uint32_t);
        static REL::Relocation<Load> load{RE::ID::Inventory3DManager::LoadInventoryItem};
        load(impl_->manager, item, extra, 1);
        impl_->shown = item;
        impl_->shownExtra = extra;
    }
    Display();
    Hide();
    if (impl_->manager->loadTask) return nullptr;
    const auto models = LoadedModels(*impl_->manager);
    return models.empty() ? nullptr : models.back().model;
}
void Preview::Close()
{
    const KeepVatsTargets keep;
    impl_.reset();
}
void Preview::Unload()
{
    if (!impl_ || !impl_->manager) return;
    const KeepVatsTargets keep;
    impl_->manager->ClearModel();
    impl_->shown = nullptr;
    impl_->shownExtra = nullptr;
}
void Preview::Hide() { if (impl_ && impl_->renderer) impl_->renderer->Disable(); }
bool Preview::Loading() const { return impl_ && impl_->manager && static_cast<bool>(impl_->manager->loadTask); }
}
