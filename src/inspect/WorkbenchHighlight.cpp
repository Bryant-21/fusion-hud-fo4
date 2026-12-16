#include "pch.h"
#include "inspect/Inspect.h"
#include "inspect/Workbenches.h"
#include "inspect/core/WorkbenchHighlight.h"
#include "GameIDs.h"
#include "fusionui/UiColors.h"
#include "fusionui/fo4/MenuRefs.h"
#include "fusionui/fo76/Theme.h"
#include "hud/Settings.h"

#include <atomic>
#include <chrono>
#include <optional>

namespace fusionhud::inspect {
    namespace {
        using core::Highlight;

        // The effect renders every frame a part is highlighted; re-read the setting at most once a second.
        Highlight CurrentHighlight() {
            static std::atomic<std::int64_t> next{};
            static std::atomic<Highlight> value{Highlight::Stencil};
            const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
            if (now >= next.load(std::memory_order_relaxed)) {
                value = settings::MenuStandby() || settings::Effective()->GetBool("Workbench", "bUseOriginalMenus", false)
                            ? Highlight::Vanilla
                            : core::ParseHighlight(settings::Effective()->GetString("Workbench", "sHighlight", "stencil"));
                next = now + std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::seconds(1)).count();
            }
            return value;
        }

        // Every station whose UpdateMenu is WorkbenchMenuBase's (its WorkbenchItem3D renderer); `closing` is a menu on its way out.
        bool WorkbenchOpen(std::string_view closing = {}) {
            for (const auto name : workbenches::kMenuNames)
                if (name != closing && fusionui::fo4::menurefs::IsOpen(RE::BSFixedString{name})) return true;
            return false;
        }

        // The game thread has no FusionUI frame, so common::HudColor() is unset here: the HUD colour comes from the INI,
        // the scheme and highlight override from the process-wide theme (the fo76 style's cream ink).
        ImU32 OutlineColor() {
            const auto channel = [](const char* name, int fallback) {
                const auto* setting = RE::GetINISetting(name);
                return static_cast<ImU32>(std::clamp(setting ? static_cast<int>(setting->GetInt()) : fallback, 0, 255));
            };
            const ImU32 hud = IM_COL32(channel("iHUDColorR:Interface", 18), channel("iHUDColorG:Interface", 255),
                                       channel("iHUDColorB:Interface", 21), 255);
            namespace theme = fusionui::fo76::theme;
            return theme::SchemeInk(theme::Scheme(), theme::Ink, fusionui::uicolors::Color(fusionui::uicolors::Role::Main, hud), theme::Highlight());
        }

        // examinemenu.swf's shouldHighlight (eMode != INVENTORY_MODE): HighlightWeaponPart only marks parts then, so
        // back on the item list the last marks stay and must not be outlined.
        bool ShouldHighlight(RE::ExamineMenu& menu) {
            Scaleform::GFx::Value value;
            return !menu.inspectMode && menu.menuObj.IsObject() && menu.menuObj.GetMember("shouldHighlight", &value) && value.IsBoolean() &&
                   value.GetBoolean();
        }

        // VatsEffectControl::Targets, a BSTArray of VatsEffectTarget*; each target's Objects is a BSTSmallArray of
        // NiPointer<NiAVObject> at +0x8 (capacity, sign bit = inline), its storage at +0x10, its size at +0x30.
        template <class Visit>
        bool AnyTargetObject(Visit visit) {
            static REL::Relocation<std::uintptr_t> targets{ids::Workshop::VatsTargets};
            const auto* buffer = *reinterpret_cast<std::byte* const* const*>(targets.address());
            const auto size = *reinterpret_cast<const std::uint32_t*>(targets.address() + 0x10);
            for (std::uint32_t i = 0; buffer && i < size; ++i) {
                const auto* target = buffer[i];
                if (!target) continue;
                const bool inline_ = *reinterpret_cast<const std::int32_t*>(target + 0x8) < 0;
                const auto* objects = inline_ ? reinterpret_cast<RE::NiAVObject* const*>(target + 0x10)
                                              : *reinterpret_cast<RE::NiAVObject* const* const*>(target + 0x10);
                const auto count = *reinterpret_cast<const std::uint32_t*>(target + 0x30);
                for (std::uint32_t j = 0; objects && j < count; ++j)
                    if (objects[j] && visit(objects[j])) return true;
            }
            return false;
        }

        // RenderMask sets the targets' VATS flags only while it draws the mask and clears them after, so on this thread a
        // small part's flags are gone a frame after HighlightWeaponPart: the targets it added are what the mask outlines.
        bool PartMarked(RE::ExamineMenu& menu) {
            // HighlightWeaponPart targets slotObjects[slotObjectIndex]'s part; a slot without a part adds none.
            const auto& slots = menu.slotObjects;
            if (!slots.empty() && (menu.slotObjectIndex >= slots.size() || !slots[menu.slotObjectIndex].first)) return false;
            // Only a target under the slot's node (or the live model, for an item without slots) counts: a slot the model has
            // no P-<attach point> node for (a material) gets an empty node made for it. The slot pointers are raw and can
            // outlive a model swap, so they are only compared against the targets' parents, never read.
            const RE::NiAVObject* anchor = slots.empty() ? menu.GetCurrent3D() : slots[menu.slotObjectIndex].first;
            if (!anchor) return false;
            return AnyTargetObject([anchor](const RE::NiAVObject* object) {
                for (; object; object = object->parent)
                    if (object == anchor) return true;
                return false;
            });
        }

        // Game thread state the render hooks read.
        std::int32_t g_heldPostEffect{core::kPostEffectNone};
        struct HighlightFields {
            std::int32_t effect;
            bool offscreen;
        };
        std::optional<HighlightFields> g_heldHighlight;  // the renderer's own, while stencil sets them
        std::atomic_bool g_hooked{};
        std::atomic_bool g_outline{};
        std::atomic<std::uint32_t> g_outlineColor{};  // ImU32, the HUD colour
        // The power armor station marks its piece as a VATS target on the world's actor, not on WorkbenchItem3D, so the world's
        // own VATS pass draws it. Vanilla anywhere else: that pass is VATS itself.
        std::atomic<Highlight> g_worldStyle{Highlight::Vanilla};
        thread_local bool t_drawingOutline{};

        Highlight VatsPassStyle() { return t_drawingOutline ? Highlight::Stencil : g_worldStyle.load(); }

        // WorkbenchMenuBase::UpdateMenu sets the renderer's post effect when the station opens (and SetHighlightMode
        // when the highlight mode changes), so it is re-held every frame.
        void ApplyRendererEffects(RE::ExamineMenu& menu) {
            static const RE::BSFixedString name{"WorkbenchItem3D"};  // WorkbenchMenuBase::UpdateMenu names it strWorkbenchItem3D
            auto* renderer = WorkbenchOpen() ? RE::Interface3D::Renderer::GetByName(name) : nullptr;
            if (!renderer) {
                g_outline = false;
                g_worldStyle = Highlight::Vanilla;
                return;
            }
            const auto style = CurrentHighlight();
            g_worldStyle = std::string_view{menu.menuName.c_str()} == RE::PowerArmorModMenu::MENU_NAME ? style : Highlight::Vanilla;
            const auto current = renderer->postfx.underlying();
            const auto wanted = core::HoldPostEffect(style, current, g_heldPostEffect);
            if (wanted != current) renderer->postfx = static_cast<RE::Interface3D::PostEffect>(wanted);

            const bool outline = g_hooked && ShouldHighlight(menu) && core::DrawsOutline(style, PartMarked(menu));
            if (outline && !g_heldHighlight) {
                g_heldHighlight = HighlightFields{renderer->highlightfx.underlying(), renderer->highlightOffscreen};
                renderer->highlightfx = static_cast<RE::Interface3D::HighlightEffect>(core::kHighlightVats);
                renderer->highlightOffscreen = true;
            } else if (!outline && g_heldHighlight) {
                renderer->highlightfx = static_cast<RE::Interface3D::HighlightEffect>(g_heldHighlight->effect);
                renderer->highlightOffscreen = g_heldHighlight->offscreen;
                g_heldHighlight.reset();
            }
            g_outlineColor = OutlineColor();
            g_outline = outline;
        }

        void RefreshWorkbench(RE::ExamineMenu& menu) {
            ApplyRendererEffects(menu);
        }

        class CloseWatch : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
                // The next station's UpdateMenu sets its own post effect, but not the highlight fields.
                if (!event.opening && !WorkbenchOpen(event.menuName.c_str())) {
                    g_heldPostEffect = core::kPostEffectNone;
                    g_outline = false;
                    g_worldStyle = Highlight::Vanilla;
                    if (g_heldHighlight)
                        if (auto* renderer = RE::Interface3D::Renderer::GetByName(RE::BSFixedString{"WorkbenchItem3D"})) {
                            renderer->highlightfx = static_cast<RE::Interface3D::HighlightEffect>(g_heldHighlight->effect);
                            renderer->highlightOffscreen = g_heldHighlight->offscreen;
                        }
                    g_heldHighlight.reset();
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        using RenderEffect = void (*)(RE::ImageSpaceManager*, int, int, int, void*);
        RenderEffect g_renderEffect{};

        using Copy = void (*)(int, int);
        Copy g_copy{};

        // RenderPrepassesAndMenus' RenderEffect(EFFECT_VATS_TARGET, initial, final) for highlight effect 1. With post effect 0
        // both are the output target, and an effect cannot read the target it writes, so the image goes through 37 first.
        void DrawRendererHighlight(RE::ImageSpaceManager* manager, int effect, int source, int target, void* param) {
            if (!g_outline || source != target) return g_renderEffect(manager, effect, source, target, param);
            g_copy(source, core::kModelImageTarget);
            t_drawingOutline = true;
            g_renderEffect(manager, effect, core::kModelImageTarget, target, param);
            t_drawingOutline = false;
        }

        using SetPixelConstant = void (*)(void*, int, float, float, float, float);
        SetPixelConstant g_setRow0{};
        SetPixelConstant g_setRow1{};
        SetPixelConstant g_setRow2{};

        // Row 0 is the texel size the outline kernel spaces its taps by: a larger step draws a wider outline.
        void VatsTargetRow0(void* param, int row, float x, float y, float z, float w) {
            if (VatsPassStyle() == Highlight::Stencil) x *= core::kOutlineWidth, y *= core::kOutlineWidth;
            g_setRow0(param, row, x, y, z, w);
        }

        void VatsTargetRow1(void* param, int row, float burst, float vscan, float brightness, float frequency) {
            auto values = core::VatsRow1{burst, vscan, brightness, frequency};
            if (VatsPassStyle() != Highlight::Vanilla) values = core::OutlineOnly(values);
            g_setRow1(param, row, values.burst, values.vscan, values.brightness, values.scanlineFrequency);
        }

        void VatsTargetRow2(void* param, int row, float r, float g, float b, float a) {
            if (const auto style = VatsPassStyle(); style != Highlight::Vanilla) {
                const auto color = style == Highlight::Stencil ? g_outlineColor.load() : 0U;  // black adds nothing to the image
                r = core::LinearChannel(static_cast<std::uint8_t>(color));
                g = core::LinearChannel(static_cast<std::uint8_t>(color >> 8));
                b = core::LinearChannel(static_cast<std::uint8_t>(color >> 16));
            }
            g_setRow2(param, row, r, g, b, a);
        }

        // A `call rel32` at `site` to `expected`: the original is stored before the call is rewritten.
        template <class Original, class Hook>
        bool HookCall(REL::Trampoline& trampoline, std::uintptr_t site, std::uintptr_t expected, Original& original, Hook hook) {
            if (*reinterpret_cast<const std::uint8_t*>(site) != 0xE8) return false;
            const auto target = site + 5 + *reinterpret_cast<const std::int32_t*>(site + 1);
            if (target != expected) return false;
            original = reinterpret_cast<Original>(target);
            trampoline.write_call<5>(site, hook);
            return true;
        }

        std::uintptr_t Site(REL::VariantID function, std::ptrdiff_t og, std::ptrdiff_t ae) {
            return REL::Relocation<std::uintptr_t>{function}.address() + (REX::FModule::IsRuntimeOG() ? og : ae);
        }
    }

    void InstallWorkbenchHighlight() {
        workbenches::HookAdvance<RefreshWorkbench>();
        if (auto* ui = RE::UI::GetSingleton()) {
            static CloseWatch watch;
            ui->RegisterSink<RE::MenuOpenCloseEvent>(&watch);
        }

        static REL::Trampoline trampoline{"FusionHUD_WorkbenchHighlight"};
        trampoline.create(64);
        const auto setPixelConstant = REL::Relocation<std::uintptr_t>{RE::ID::ImageSpaceShaderParam::SetPixelConstant}.address();
        using namespace ids::Inspect;
        const bool rows =
            HookCall(trampoline, Site(RE::ID::ImageSpaceEffectVatsTarget::UpdateParams, kVatsTargetRow1CallOg, kVatsTargetRow1CallAe),
                     setPixelConstant, g_setRow1, &VatsTargetRow1) &&
            HookCall(trampoline, Site(RE::ID::ImageSpaceEffectVatsTarget::UpdateParams, kVatsTargetRow2CallOg, kVatsTargetRow2CallAe),
                     setPixelConstant, g_setRow2, &VatsTargetRow2);
        // Optional: F4FS may own this site on OG; the outline then keeps the engine's width.
        if (!HookCall(trampoline, Site(RE::ID::ImageSpaceEffectVatsTarget::UpdateParams, kVatsTargetRow0CallOg, kVatsTargetRow0CallAe),
                      setPixelConstant, g_setRow0, &VatsTargetRow0))
            spdlog::warn("workbench highlight: the VATS texel-size call is hooked elsewhere; the stencil outline keeps its width");
        // Without the rows the engine would draw the full VATS fill in place, so stencil only outlines with all three.
        g_copy = reinterpret_cast<Copy>(REL::Relocation<std::uintptr_t>{RE::ID::ImageSpaceManager::Copy}.address());
        if (!rows || !HookCall(trampoline,
                               Site(RE::ID::Interface3D::RenderPrepassesAndMenus, kRendererHighlightCallOg, kRendererHighlightCallAe),
                               REL::Relocation<std::uintptr_t>{RE::ID::ImageSpaceManager::RenderEffect}.address(), g_renderEffect,
                               &DrawRendererHighlight)) {
            spdlog::error("workbench highlight: a call site differs from the verified runtime; stencil shows the item without an outline");
            return;
        }
        g_hooked = true;
        spdlog::info("workbench highlight: none and stencil hold post effect 0, stencil adds the VATS outline ([Workbench] sHighlight)");
    }
}
