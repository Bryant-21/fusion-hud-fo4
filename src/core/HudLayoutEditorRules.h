#pragma once
// The layout editor's own hide lives only in the editor; the layout it saves keeps every piece where and as it was.
#include "core/HudLayout.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace fusionhud::layouteditor {
    namespace hl = fusionui::core::hudlayout;

    // shortcut: the HUD draw has one hidden alpha (the in-game hide's 25%), so a piece hidden while editing is drawn
    // far off the stage instead; give the layout draw a per-piece skip if the editor ever needs it on screen.
    inline constexpr float kOffStage = 100000.0F;

    inline hl::Layout Shown(hl::Layout layout, std::span<const bool> hidden) {
        for (std::size_t i = 0; i < hl::kCount; ++i)
            if (hidden[i]) layout.parts[i].x += kOffStage;
        return layout;
    }

    // Named presets stay: they are the player's saves, not settings.
    inline void ResetLayouts(hl::cfg::Document& document) {
        for (std::size_t family = 0; family < hl::kFamilyCount; ++family) hl::Write(document, static_cast<hl::Family>(family), hl::Layout{});
    }

    // By where the current style puts each piece, so a piece's area differs between styles.
    enum class Area : std::uint8_t { TopLeft, Top, TopRight, Left, Centre, Right, BottomLeft, Bottom, BottomRight, World, Count };
    inline constexpr std::size_t kAreaCount = static_cast<std::size_t>(Area::Count);

    inline Area AreaOf(hl::Id id, const hl::Rect& box, float stageWidth, float stageHeight) {
        if (static_cast<std::size_t>(id) < hl::kCount && hl::InfoOf(id).group == hl::Group::World) return Area::World;
        const auto third = [](float centre, float size) { return std::clamp(static_cast<int>(centre * 3 / size), 0, 2); };
        return static_cast<Area>(third((box.y0 + box.y1) / 2, stageHeight) * 3 + third((box.x0 + box.x1) / 2, stageWidth));
    }

    struct Row {
        hl::Id id;
        Area area;
    };
    inline std::vector<Row> Rows(std::span<const hl::Rect> defaults, float stageWidth, float stageHeight, std::span<const hl::Info> components = hl::kComponents) {
        std::vector<Row> rows;
        for (const auto& info : components) {
            const auto& box = defaults[static_cast<std::size_t>(info.id)];
            if (info.group != hl::Group::World && box.Empty()) continue;
            rows.push_back({info.id, AreaOf(info.id, box, stageWidth, stageHeight)});
        }
        std::ranges::stable_sort(rows, [&](const Row& a, const Row& b) {
            if (a.area != b.area) return a.area < b.area;
            const auto& p = defaults[static_cast<std::size_t>(a.id)];
            const auto& q = defaults[static_cast<std::size_t>(b.id)];
            return p.y0 != q.y0 ? p.y0 < q.y0 : p.x0 < q.x0;
        });
        return rows;
    }

    inline void ToggleArea(auto& layout, std::span<const Row> rows, Area area) {
        const auto in = [&](const Row& row) { return row.area == area && hl::Hideable(row.id); };
        const bool show = std::ranges::none_of(rows, [&](const Row& row) { return in(row) && layout[row.id].visible; });
        for (const auto& row : rows)
            if (in(row)) layout[row.id].visible = show;
    }
}
