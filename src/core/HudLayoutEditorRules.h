#pragma once
// The layout editor's own hide lives only in the editor; the layout it saves keeps every piece where and as it was.
#include "core/HudLayout.h"
#include "fusionui/HudElements.h"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fusionhud::layouteditor {
    namespace hl = fusionui::core::hudlayout;

    // The HUD's own pieces by hudlayout::Info::key and other mods' elements by "<Mod>.<element>", whose dot no key of
    // ours has: the editor treats both alike. It also holds the places of elements whose mod is not installed.
    using Layout = hl::ExtLayout;
    using Keys = std::set<std::string, std::less<>>;

    inline Layout Joined(const hl::Layout& own, const hl::ExtLayout& elements) {
        Layout layout = elements;
        for (const auto& info : hl::kComponents) layout[std::string(info.key)] = own[info.id];
        return layout;
    }
    inline hl::Layout Own(const Layout& layout) {
        hl::Layout own;
        for (const auto& info : hl::kComponents)
            if (const auto found = layout.find(info.key); found != layout.end()) own[info.id] = found->second;
        return own;
    }
    inline hl::ExtLayout Elements(Layout layout) {
        for (const auto& info : hl::kComponents) layout.erase(std::string(info.key));
        return layout;
    }

    // shortcut: the HUD draw has one hidden alpha (the in-game hide's 25%), so a piece hidden while editing is drawn
    // far off the stage instead; give the layout draw a per-piece skip if the editor ever needs it on screen.
    inline constexpr float kOffStage = 100000.0F;

    inline hl::Layout Shown(const Layout& layout, const Keys& hidden) {
        auto own = Own(layout);
        for (const auto& info : hl::kComponents)
            if (hidden.contains(info.key)) own[info.id].x += kOffStage;
        return own;
    }

    // Named presets stay: they are the player's saves, not settings.
    inline void ResetLayouts(hl::cfg::Document& document) {
        for (std::size_t family = 0; family < hl::kFamilyCount; ++family) {
            hl::Write(document, static_cast<hl::Family>(family), hl::Layout{});
            hl::ClearExt(document, static_cast<hl::Family>(family));
        }
    }

    // Pieces the HUD never shows together, so styles give them one place. `first` is the one the editor draws while they
    // still share it, until `second` is picked.
    struct Twins {
        std::string_view first, second;
    };
    template <class Picked>
    std::string_view Covered(const Layout& layout, const Twins& twins, Picked picked) {
        const auto first = layout.find(twins.first), second = layout.find(twins.second);
        if (first == layout.end() || second == layout.end()) return {};
        const auto &a = first->second, &b = second->second;
        if (a.x != b.x || a.y != b.y || a.scale != b.scale) return {};
        if (!picked(twins.second)) return twins.second;
        return picked(twins.first) ? std::string_view{} : twins.first;
    }

    struct Piece {
        std::string key, name;
        bool world = false;  // follows a point in the world: shown or hidden only
        bool hideable = true;
        hl::Rect defaults{};             // stage units; empty for one this style does not draw
        hl::Rect box{};                  // display pixels; empty while it is not on the screen
        FUSIONUI_HudElementId element{};  // another mod's, 0 for the HUD's own
    };

    // A whole layout taken up (a preset, a reset): a listed piece it does not name goes to `rest`, and an element whose
    // mod is not installed keeps its place.
    inline void Take(Layout& layout, std::span<const Piece> pieces, const hl::Layout& own, const hl::ExtLayout& elements, const hl::Transform& rest) {
        for (const auto& piece : pieces) layout[piece.key] = rest;
        for (const auto& [key, transform] : Joined(own, elements)) layout[key] = transform;
    }

    // By where the current style puts each piece, so a piece's area differs between styles.
    enum class Area : std::uint8_t { TopLeft, Top, TopRight, Left, Centre, Right, BottomLeft, Bottom, BottomRight, World, Count };
    inline constexpr std::size_t kAreaCount = static_cast<std::size_t>(Area::Count);

    inline Area AreaOf(const Piece& piece, float stageWidth, float stageHeight) {
        if (piece.world) return Area::World;
        const auto third = [](float centre, float size) { return std::clamp(static_cast<int>(centre * 3 / size), 0, 2); };
        const auto& box = piece.defaults;
        return static_cast<Area>(third((box.y0 + box.y1) / 2, stageHeight) * 3 + third((box.x0 + box.x1) / 2, stageWidth));
    }

    struct Row {
        const Piece* piece;
        Area area;
    };
    inline std::vector<Row> Rows(std::span<const Piece> pieces, float stageWidth, float stageHeight) {
        std::vector<Row> rows;
        for (const auto& piece : pieces)
            if (piece.world || !piece.defaults.Empty()) rows.push_back({&piece, AreaOf(piece, stageWidth, stageHeight)});
        std::ranges::stable_sort(rows, [&](const Row& a, const Row& b) {
            if (a.area != b.area) return a.area < b.area;
            const auto &p = a.piece->defaults, &q = b.piece->defaults;
            return p.y0 != q.y0 ? p.y0 < q.y0 : p.x0 < q.x0;
        });
        return rows;
    }

    inline void ToggleArea(Layout& layout, std::span<const Row> rows, Area area) {
        const auto in = [&](const Row& row) { return row.area == area && row.piece->hideable; };
        const bool show = std::ranges::none_of(rows, [&](const Row& row) { return in(row) && layout[row.piece->key].visible; });
        for (const auto& row : rows)
            if (in(row)) layout[row.piece->key].visible = show;
    }

    class History {
    public:
        void Reset(const Layout& layout) { states_ = {layout}; at_ = 0; }
        void Push(const Layout& layout) {
            if (states_[at_] == layout) return;
            states_.resize(at_ + 1);
            states_.push_back(layout);
            at_ = states_.size() - 1;
        }
        const Layout* Undo() { return at_ > 0 ? &states_[--at_] : nullptr; }
        const Layout* Redo() { return at_ + 1 < states_.size() ? &states_[++at_] : nullptr; }
        bool CanUndo() const { return at_ > 0; }
        bool CanRedo() const { return at_ + 1 < states_.size(); }

    private:
        std::vector<Layout> states_{Layout{}};
        std::size_t at_ = 0;
    };
}
