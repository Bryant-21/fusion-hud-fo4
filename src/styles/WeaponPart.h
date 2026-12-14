#pragma once
#include "core/WeaponLayout.h"
#include "core/HudElements.h"
#include "fusionui/Common.h"
#include "fusionui/fo4/Hud.h"
#include <mutex>

namespace fusionhud::weaponlayout {
    namespace hud = fusionui::fo4::hud;
    namespace he = fusionui::core::hudelements;
    inline void Prepare(hl::Family family) {
        static std::array<std::once_flag, hl::kFamilyCount> ready;
        std::call_once(ready[static_cast<size_t>(family)], [family] {
            auto elements = hud::layout::SavedElements(family);
            if (std::ranges::all_of(entries, [&](const Entry& e) { return elements.contains(e.key); })) return;
            Inherit(elements, hl::Load(hud::layout::File()), family, {}, hud::layout::Saved(family)[hl::Id::Weapon]);
            hud::layout::SetSavedElements(family, elements);
        });
    }

    struct Preview {
        hl::Transform transform;
        hl::Rect defaults, box;
        float alpha = 1;
    };
    struct State {
        bool editing{};
        std::array<Preview, entries.size()> parts{};
    };
    inline State& Current() { return fusionui::common::ContextSlot<State>(); }

    // An unassigned part excludes these vertices from the ammo bounds and visibility.
    class Part {
        hud::Part detached_{hl::Id::None};
        ImDrawList* list_ = fusionui::fo4::Canvas();
        int first_ = list_->VtxBuffer.Size;
        int command_ = list_->CmdBuffer.Size - (list_->CmdBuffer.back().ElemCount == 0 ? 1 : 0);
        ImVec2 clipMin_ = list_->GetClipRectMin(), clipMax_ = list_->GetClipRectMax();
        size_t index_;
        bool left_;
    public:
        explicit Part(Slot slot, bool left = false) : index_(static_cast<size_t>(slot)), left_(left) {}
        ~Part() {
            auto& vertices = list_->VtxBuffer;
            if (vertices.Size == first_) return;
            const auto family = hud::layout::CurrentFamily();
            auto& state = Current();
            auto& preview = state.parts[index_];
            if (!state.editing) Prepare(family);
            const auto t = state.editing ? preview.transform : hud::layout::SavedElement(family, entries[index_].key);
            const float alpha = state.editing ? preview.alpha : t.visible ? 1.F : 0.F;
            const auto size = ImGui::GetIO().DisplaySize;
            const float base = hl::StageScale(size.x, size.y, he::kStageWidth, he::kStageHeight);
            if (base <= 0) return;
            const auto origin = fusionui::fo4::Stage(0, 0);
            const auto fit = hl::StyleFit(family, hl::Id::Weapon);
            const auto local = [&](ImVec2 p) {
                return ImVec2{fit.X((p.x - origin.x) / base, left_ ? 0.F : he::kStageWidth), fit.Y((p.y - origin.y) / base)};
            };
            hl::Rect box{FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX};
            for (int i = first_; i < vertices.Size; ++i) {
                const auto p = local(vertices[i].pos);
                box = {std::min(box.x0, p.x), std::min(box.y0, p.y), std::max(box.x1, p.x), std::max(box.y1, p.y)};
            }
            if (box.Empty()) return;
            const FUSIONUI_HudBox anchor{static_cast<uint32_t>(left_ ? FUSIONUI_HUD_ANCHOR_BOTTOM_LEFT : FUSIONUI_HUD_ANCHOR_BOTTOM_RIGHT),
                left_ ? box.x0 : box.x1 - he::kStageWidth, box.y1 - he::kStageHeight, box.x1 - box.x0, box.y1 - box.y0};
            const auto placed = he::PlaceBox(anchor, anchor.width, anchor.height, t, size.x, size.y);
            const auto screen = [&](ImVec2 p) {
                const auto q = local(p);
                return ImVec2{placed.box.x0 + (q.x - box.x0) * placed.scale, placed.box.y0 + (q.y - box.y0) * placed.scale};
            };
            if (state.editing) {
                preview.defaults = box;
                preview.box = placed.box;
            }
            for (int i = first_; i < vertices.Size; ++i) {
                auto& v = vertices[i];
                v.pos = screen(v.pos);
                const auto a = static_cast<ImU32>((v.col >> IM_COL32_A_SHIFT) * alpha);
                v.col = (v.col & ~IM_COL32_A_MASK) | (a << IM_COL32_A_SHIFT);
            }
            // The notched fill and the lit part of weapon art have their own scissor rectangles.
            for (int i = command_; i < list_->CmdBuffer.Size; ++i) {
                auto& clip = list_->CmdBuffer[i].ClipRect;
                if (clip.x == clipMin_.x && clip.y == clipMin_.y && clip.z == clipMax_.x && clip.w == clipMax_.y) continue;
                const auto lo = screen({clip.x, clip.y}), hi = screen({clip.z, clip.w});
                clip = {std::max(clipMin_.x, lo.x), std::max(clipMin_.y, lo.y), std::min(clipMax_.x, hi.x), std::min(clipMax_.y, hi.y)};
            }
        }
    };
}
