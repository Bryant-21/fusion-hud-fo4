#pragma once
#include "core/WeaponLayout.h"
#include "core/HudElements.h"
#include "fusionui/Common.h"
#include "fusionui/fo4/Hud.h"
#include <mutex>
#include <optional>

namespace fusionhud::weaponlayout {
    namespace hud = fusionui::fo4::hud;
    namespace he = fusionui::core::hudelements;
    inline void Prepare(hl::Family family) {
        static std::array<std::once_flag, hl::kFamilyCount> ready;
        std::call_once(ready[static_cast<size_t>(family)], [family] {
            auto elements = hud::layout::SavedElements(family);
            if (std::ranges::all_of(entries, [&](const Entry& e) { return elements.contains(e.key); })) return;
            Inherit(elements, hud::layout::Saved(family));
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

    // `edge` is the one the piece's drawing is anchored to.
    class Part {
        size_t index_;
        int side_;
        hl::Family family_ = hud::layout::CurrentFamily();
        bool inPlace_ = false;
        std::optional<hud::Part> carrier_;
        ImDrawList* list_ = fusionui::fo4::Canvas();
        int first_ = list_->VtxBuffer.Size;
        int command_ = list_->CmdBuffer.Size - (list_->CmdBuffer.back().ElemCount == 0 ? 1 : 0);
        ImVec2 clipMin_ = list_->GetClipRectMin(), clipMax_ = list_->GetClipRectMax();

        // The layout id to draw under. The parent's keeps the text sharp at its scale, but its bounds and visibility must not
        // count this piece where both can draw: the weapon group and the editor.
        hl::Id Carrier() {
            const auto& entry = entries[index_];
            if (Current().editing) return hl::Id::None;
            Prepare(family_);
            if (entry.parent == hl::Id::Weapon) return hl::Id::None;
            const auto parent = hud::layout::Saved(family_)[entry.parent];
            inPlace_ = parent == hud::layout::SavedElement(family_, entry.key);
            return inPlace_ || parent.visible ? entry.parent : hl::Id::None;
        }

    public:
        explicit Part(Slot slot, hud::Edge edge = hud::Edge::Right)
            : index_(static_cast<size_t>(slot)), side_(edge == hud::Edge::Left ? -1 : edge == hud::Edge::Right ? 1 : 0) {
            carrier_.emplace(Carrier());
        }
        ~Part() {
            auto& vertices = list_->VtxBuffer;
            if (vertices.Size == first_ || inPlace_) return;
            const auto zero = hud::ScreenToStage({0, 0});
            const float unit = hud::ScreenToStage({1, 0}).x - zero.x;
            carrier_.reset();
            auto& state = Current();
            auto& preview = state.parts[index_];
            const auto& entry = entries[index_];
            const auto t = state.editing ? preview.transform : hud::layout::SavedElement(family_, entry.key);
            const float alpha = state.editing ? preview.alpha : t.visible ? 1.F : 0.F;
            const auto size = ImGui::GetIO().DisplaySize;
            const float base = hl::StageScale(size.x, size.y, he::kStageWidth, he::kStageHeight);
            if (base <= 0) return;
            const auto fit = hl::StyleFit(family_, entry.parent);
            const float edgeX = side_ < 0 ? 0.F : side_ > 0 ? he::kStageWidth : he::kStageWidth / 2;
            const auto local = [&](ImVec2 p) { return ImVec2{fit.X(zero.x + p.x * unit, edgeX), fit.Y(zero.y + p.y * unit)}; };
            hl::Rect box{FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX};
            for (int i = first_; i < vertices.Size; ++i) {
                const auto p = local(vertices[i].pos);
                box = {std::min(box.x0, p.x), std::min(box.y0, p.y), std::max(box.x1, p.x), std::max(box.y1, p.y)};
            }
            if (box.Empty()) return;
            const auto pivot = hl::Pivot(box, side_, he::kStageHeight);
            const auto placed = hl::Place(hl::EdgeX(side_, size.x, he::kStageWidth * base),
                                          hl::EdgeY(size.y - he::kStageHeight * base, pivot[1], he::kStageHeight), base, t, pivot[0], pivot[1]);
            const auto stage = [&](float x, float y) { return ImVec2{placed.x + placed.scale * x, placed.y + placed.scale * y}; };
            // At the size it was drawn, a whole-pixel move keeps the text sharp.
            const bool moveOnly = std::abs(placed.scale * fit.scale * unit - 1) < 1e-3F;
            const auto atZero = local({0, 0});
            const auto shift = stage(atZero.x, atZero.y);
            const auto screen = [&](ImVec2 p) {
                if (moveOnly) return ImVec2{p.x + std::round(shift.x), p.y + std::round(shift.y)};
                const auto q = local(p);
                return stage(q.x, q.y);
            };
            if (state.editing) {
                const auto lo = stage(box.x0, box.y0), hi = stage(box.x1, box.y1);
                preview.defaults = box;
                preview.box = {lo.x, lo.y, hi.x, hi.y};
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

    // The crosshair's prompt: a plain one and one a held key fills are two pieces.
    class PromptPart {
        std::optional<hud::Part> hold_;
        std::optional<Part> activate_;

    public:
        explicit PromptPart(bool held) {
            if (held) hold_.emplace(hl::Id::Hold);
            else activate_.emplace(Slot::Activate, hud::Edge::Center);
        }
    };
}
