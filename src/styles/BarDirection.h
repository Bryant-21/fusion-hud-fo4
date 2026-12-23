#pragma once
#include "core/ConditionFill.h"
#include "fusionui/fo4/Style.h"

#include <imgui.h>

#include <algorithm>
#include <atomic>
#include <cfloat>
#include <optional>

namespace fusionui::styles::bars {
    // [Status] bReverseBars: AP, needs and weapon condition fill from their other end.
    inline std::atomic_bool g_reverse{};
    // Native Equipment Condition's [HUD] bHudBarFlipped: its weapon bar fills from the left. Its author leaves the
    // switch to the HUD that draws the bar, so it applies to ours.
    inline std::atomic_bool g_necWeaponFlipped{};

    // [WeaponCondition] sDirection: the weapon condition's own direction, apart from the other bars'.
    inline std::atomic<fusionhud::conditionfill::End> g_weaponEnd{};

    // The weapon condition meter of a style whose meter fills from the right when `fromRight`.
    inline bool WeaponReversed(bool fromRight) {
        return fusionhud::conditionfill::Reversed(g_weaponEnd, fromRight, g_necWeaponFlipped ? fromRight : g_reverse.load());
    }

    // Mirrors what is drawn while it lives about `axis` (screen x), or else about the middle of what was drawn, so a
    // bar's fill, marks and frame swap ends together without each style learning a second direction. Clip rects
    // pushed inside are mirrored too. Keep labels and icons outside it.
    class Mirror {
    public:
        explicit Mirror(bool on = g_reverse, std::optional<float> axis = {})
            : list_(on ? fusionui::fo4::Canvas() : nullptr), axis_(axis) {
            if (!list_) return;
            vertex_ = list_->VtxBuffer.Size;
            command_ = std::max(0, list_->CmdBuffer.Size - 1);
            outer_ = list_->_CmdHeader.ClipRect;
        }
        Mirror(const Mirror&) = delete;
        Mirror& operator=(const Mirror&) = delete;
        ~Mirror() {
            if (!list_ || list_->VtxBuffer.Size <= vertex_) return;
            auto* first = list_->VtxBuffer.Data + vertex_;
            auto* last = list_->VtxBuffer.Data + list_->VtxBuffer.Size;
            float sum;
            if (axis_) sum = 2 * *axis_;
            else {
                const auto [lo, hi] = std::minmax_element(first, last, [](const ImDrawVert& a, const ImDrawVert& b) { return a.pos.x < b.pos.x; });
                sum = lo->pos.x + hi->pos.x;
            }
            for (auto* v = first; v != last; ++v) v->pos.x = sum - v->pos.x;
            // Commands that still carry the outer rect were not clipped by this bar.
            for (int i = command_; i < list_->CmdBuffer.Size; ++i) {
                auto& clip = list_->CmdBuffer[i].ClipRect;
                if (clip.x == outer_.x && clip.y == outer_.y && clip.z == outer_.z && clip.w == outer_.w) continue;
                clip = {sum - clip.z, clip.y, sum - clip.x, clip.w};
            }
        }

    private:
        ImDrawList* list_;
        std::optional<float> axis_;
        int vertex_ = 0, command_ = 0;
        ImVec4 outer_{};
    };
}
