#pragma once
// Read from levelupmenu.swf (LevelUpMenu.as, PerkGrid.as) and the engine's PerkAccumulatorFunc.
#include "fusionui/Abi.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fusionhud::perks {
    inline constexpr int kSpecials = 7;

    // One gridEntries cell. Row 0 holds the SPECIAL stats themselves (displayRank is the stat, displayMaxRank 10);
    // row N the perks needing N in that column's SPECIAL. `id` is clipName, the first perk of the chain.
    struct Entry {
        std::uint32_t id{};
        std::string name;
        std::string description;  // BGSPerk::BuildDescriptionString of the rank on offer: "requirements\ntext"
        int rank{}, maxRank{}, displayRank{}, displayMaxRank{}, level{};
        bool available{}, owned{};
        explicit operator bool() const { return id != 0; }
    };

    struct Cell {
        int row{}, col{};
        bool operator==(const Cell&) const = default;
    };

    struct Chart {
        std::vector<std::array<Entry, kSpecials>> rows;
        // The stats' own names: row 0 names its perk records, which perk overhauls rename and translations miss.
        std::array<std::string, kSpecials> specials;

        const Entry* At(Cell cell) const {
            if (cell.row < 0 || cell.col < 0 || cell.col >= kSpecials || cell.row >= static_cast<int>(rows.size())) return nullptr;
            const auto& entry = rows[static_cast<std::size_t>(cell.row)][static_cast<std::size_t>(cell.col)];
            return entry ? &entry : nullptr;
        }
        std::string_view Special(int col) const {
            const auto* entry = At({0, col});
            if (entry && !specials[static_cast<std::size_t>(col)].empty()) return specials[static_cast<std::size_t>(col)];
            return entry ? std::string_view{entry->name} : std::string_view{};
        }
    };

    // The first character of UTF-8 text, whole: a byte cut from a Cyrillic letter draws as the font's "?" glyph.
    inline std::string_view Initial(std::string_view text) {
        if (text.empty()) return {};
        const auto lead = static_cast<unsigned char>(text[0]);
        return text.substr(0, lead < 0xC0 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4);
    }

    struct Description {
        std::string requirements, text;
    };
    inline Description Split(std::string_view description) {
        const auto newline = description.find('\n');
        if (newline == std::string_view::npos) return {{}, std::string{description}};
        return {std::string{description.substr(0, newline)}, std::string{description.substr(newline + 1)}};
    }

    // PerkRankStar frames: the info card draws every star; grid cells only the full ones and the one on offer.
    enum class Star { Empty, Full, Available };
    inline Star StarAt(int index, int filled, bool available, int points) {
        if (available && index == filled && points > 0) return Star::Available;
        return index < filled ? Star::Full : Star::Empty;
    }
    inline bool GridStars(const Entry& entry) { return entry.displayMaxRank > 1 || entry.displayRank == 1; }
    inline Star GridStarAt(const Entry& entry, int index, int points) {
        if (entry.available && index == entry.displayRank && entry.displayRank != 0 && points > 0) return Star::Available;
        return index < entry.displayRank ? Star::Full : Star::Empty;
    }

    // The Vault Boy's state (PerkGrid.SetVaultBoyAnimating): frame 1 still, frame 2 still and washed out, or playing.
    enum class Art { Unavailable, Available, Owned };
    inline Art ArtOf(const Entry& entry) { return entry.owned ? Art::Owned : entry.available ? Art::Available : Art::Unavailable; }

    // PREV / NEXT RANK browsing of the selected perk (LevelUpMenu.as _ViewingRankOffset / _ViewingRanks).
    struct RankView {
        int offset{};
        bool viewing{};

        void Reset(const Entry* entry, int points) {
            viewing = false;
            offset = !entry || entry->rank == entry->maxRank ? 0 : entry->rank == 0 || points != 0 ? 1 : 0;
        }
        bool CanPrev(const Entry* entry) const { return entry && entry->displayMaxRank > 1 && entry->rank + offset - 1 != 0; }
        bool CanNext(const Entry* entry) const {
            return entry && entry->displayMaxRank > 1 && entry->rank + offset + 1 <= entry->maxRank &&
                   entry->displayRank + offset + 1 <= entry->displayMaxRank;
        }
        // The rank GetPerkInfoByRank describes, 0-based.
        int RankIndex(const Entry& entry) const { return entry.rank + offset - 1; }
        int Filled(const Entry& entry) const { return viewing ? entry.displayRank + offset : entry.displayRank; }
        bool Step(const Entry* entry, int direction) {
            if (direction < 0 ? !CanPrev(entry) : !CanNext(entry)) return false;
            offset += direction;
            viewing = true;
            return true;
        }
    };

    inline bool ChooseEnabled(const Entry* entry, int points, const RankView& ranks) {
        return points > 0 && entry && entry->available && !(ranks.viewing && ranks.offset != 1);
    }

    // What pressing a perk does (LevelUpMenu.TryToAcquirePerk / OnSelectPerk).
    enum class Press { None, LowRequirements, Refused, Confirm, Select };
    inline Press Acquire(const Entry* entry, int points, bool confirming) {
        if (!entry) return Press::None;
        if (confirming) return entry->available && points > 0 ? Press::Select : Press::None;
        if (!entry->available && points > 0) return entry->displayRank != entry->displayMaxRank ? Press::LowRequirements : Press::Refused;
        return points > 0 ? Press::Confirm : Press::None;
    }

    // The perk card in its background's units: the card face is 229.5 x 319.
    namespace card {
        inline constexpr float kWidth = 229.5F, kHeight = 319;
        // Rank_mc: the ribbon keeps its right edge and grows one star pitch to the left per rank; the stars sit centred
        // in it, nudged right of centre by its swallowtail.
        inline constexpr float kRibbonRight = 228.7F, kRibbonOne = 30.3F, kStarPitch = 16.8F, kStarShift = 1.7F;
        inline float RibbonWidth(int stars) { return kRibbonOne + kStarPitch * static_cast<float>(std::max(1, stars) - 1); }
        inline float StarX(int index, int stars) {
            const int count = std::max(1, stars);
            return kRibbonRight - RibbonWidth(count) / 2 + kStarShift + (static_cast<float>(index) - static_cast<float>(count - 1) / 2) * kStarPitch;
        }
        // PerkLevel_mc shows only while the player is below the perk's level; a maxed perk requires nothing more.
        inline bool LevelRestricted(const Entry& entry, int playerLevel) {
            return entry.displayRank < entry.displayMaxRank && entry.level > playerLevel;
        }
        // TextFieldEx shrink-to-fit: the largest size, in half steps down from `size` to `minSize`, whose text is at most
        // `height` tall.
        template <class HeightAt>
        float ShrinkToFit(float size, float minSize, float height, HeightAt&& heightAt) {
            while (size > minSize && heightAt(size) > height) size = std::max(minSize, size - 0.5F);
            return size;
        }
        using Point = std::array<float, 2>;
        inline std::vector<Point> ClipToRect(std::vector<Point> polygon, float x0, float y0, float x1, float y1) {
            const auto clip = [&](std::size_t axis, float limit, bool keepAbove) {
                const auto inside = [&](const Point& p) { return keepAbove ? p[axis] >= limit : p[axis] <= limit; };
                std::vector<Point> out;
                for (std::size_t i = 0; i < polygon.size(); ++i) {
                    const auto& a = polygon[i];
                    const auto& b = polygon[(i + 1) % polygon.size()];
                    if (inside(a)) out.push_back(a);
                    if (inside(a) != inside(b)) {
                        const float t = (limit - a[axis]) / (b[axis] - a[axis]);
                        out.push_back({a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t});
                    }
                }
                polygon = std::move(out);
            };
            clip(0, x0, true);
            clip(0, x1, false);
            clip(1, y0, true);
            clip(1, y1, false);
            return polygon;
        }
    }

    inline int Tier(int row) { return row <= 3 ? 0 : row <= 6 ? 1 : row <= 8 ? 2 : 3; }

    inline std::string Lower(std::string_view text) {
        std::string out{text};
        std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return out;
    }

    inline std::vector<Cell> ListOrder(const Chart& chart) {
        std::vector<Cell> stats, offered, rest;
        for (int row = 0; row < static_cast<int>(chart.rows.size()); ++row)
            for (int col = 0; col < kSpecials; ++col)
                if (const auto* entry = chart.At({row, col})) (row == 0 ? stats : entry->available ? offered : rest).push_back({row, col});
        const auto byName = [&](Cell a, Cell b) { return Lower(chart.At(a)->name) < Lower(chart.At(b)->name); };
        std::ranges::stable_sort(offered, byName);
        std::ranges::stable_sort(rest, byName);
        stats.insert(stats.end(), offered.begin(), offered.end());
        stats.insert(stats.end(), rest.begin(), rest.end());
        return stats;
    }

    // A laid-out cell for navigation and the mouse (stage units).
    struct Slot {
        Cell cell;
        float x{}, y{}, width{}, height{};
    };

    // The nearest slot in a direction from `from`, within 60 degrees either side of it: the straight-on distance plus
    // twice the sideways one, so a step keeps to its row / column when it can. nullopt at an edge.
    inline std::optional<Cell> Step(std::span<const Slot> slots, Cell from, int dx, int dy) {
        const auto self = std::ranges::find_if(slots, [&](const Slot& slot) { return slot.cell == from; });
        if (self == slots.end() || (dx == 0 && dy == 0)) return std::nullopt;
        const float cx = self->x + self->width / 2, cy = self->y + self->height / 2;
        std::optional<Cell> best;
        float bestScore = 0;
        for (const auto& slot : slots) {
            const float ox = slot.x + slot.width / 2 - cx, oy = slot.y + slot.height / 2 - cy;
            const float along = dx != 0 ? ox * static_cast<float>(dx) : oy * static_cast<float>(dy);
            const float across = std::abs(dx != 0 ? oy : ox);
            if (along <= 0.5F || across > along * 1.75F) continue;
            const float score = along + 2 * across;
            if (!best || score < bestScore) best = slot.cell, bestScore = score;
        }
        return best;
    }

    inline std::optional<Cell> NextInColumn(const Chart& chart, Cell from, int direction) {
        for (int row = from.row + direction; row >= 0 && row < static_cast<int>(chart.rows.size()); row += direction)
            if (chart.At({row, from.col})) return Cell{row, from.col};
        return std::nullopt;
    }

    // Whether a Vault Boy takes the style's tint. The chart's own clips (no url) and "_color" SWFs are colour art, shown
    // as they are except in the monochrome Pip-Boy looks; a perk's plain SWF is white line art drawn for a tint.
    inline bool TintsArt(std::string_view url, bool monochrome) { return monochrome || (!url.empty() && !Lower(url).ends_with("_color.swf")); }

    // FO4's chart is the Vault-Tec poster (PerkGrid.as): GridTop over GridBottom, 2048 x (1321.5 + 1726) texture units,
    // its rooms the Vault Boys' frames (PerkAnim_r_c.border in levelupmenu.swf), shown at 0.625 to 1 of that size.
    namespace poster {
        inline constexpr float kWidth = 2048, kTop = 1321.5F, kHeight = kTop + 1726, kMinScale = 0.625F, kMaxScale = 1;
        inline constexpr std::array<float, kSpecials> kColumnX{281.5F, 521.2F, 759.6F, 998.4F, 1237.2F, 1475.4F, 1714.4F};
        inline constexpr std::array<float, 11> kRowY{297, 514, 729, 943.5F, 1157.5F, 1373, 1587, 1801, 2015, 2230, 2444.3F};
        inline constexpr float kCellW = 216, kCellH = 157;
        // Header_mc: each SPECIAL's name and value stars are centred here, a little right of its column.
        inline constexpr std::array<float, kSpecials> kHeaderX{402.5F, 636, 880, 1115.5F, 1370.5F, 1610, 1845};
        inline constexpr float kHeaderNameY = 229.5F, kHeaderStarsY = 257.5F;

        // A room in poster units (x y w h); a mod's rows past the eleventh carry on down at the same pitch.
        inline std::array<float, 4> CellBox(Cell cell) {
            const int row = std::max(0, cell.row), col = std::clamp(cell.col, 0, kSpecials - 1);
            const float y = row < 11 ? kRowY[static_cast<std::size_t>(row)] : kRowY[10] + (kRowY[10] - kRowY[9]) * static_cast<float>(row - 10);
            return {kColumnX[static_cast<std::size_t>(col)], y, kCellW, kCellH};
        }
        inline float ContentHeight(int rows) { return std::max(kHeight, CellBox({rows - 1, 0})[1] + kCellH + 60); }
    }

    // The poster's zoom and position in the view (stage units): PerkGrid.gridScale, x and y.
    struct GridView {
        float scale = poster::kMinScale, x{}, y{}, goalY{};  // y eases toward goalY after a keyboard / pad step (MoveGridTween)

        // The view: left, top, right, bottom in stage units (wider than 1280 on an ultrawide display).
        using Bounds = std::array<float, 4>;

        // MoveGrid's clamp: the poster covers the view where it can, and centres where it is smaller.
        static float ClampAxis(float at, float size, float lo, float hi) {
            if (size <= hi - lo) return lo + (hi - lo - size) / 2;
            return std::clamp(at, hi - size, lo);
        }
        void Clamp(const Bounds& view, float contentH) {
            x = ClampAxis(x, poster::kWidth * scale, view[0], view[2]);
            y = ClampAxis(y, contentH * scale, view[1], view[3]);
            goalY = ClampAxis(goalY, contentH * scale, view[1], view[3]);
        }
        // ZoomGrid: changes the scale by `delta` (within 0.625-1), keeping the poster point under (px, py) in place.
        bool Zoom(float delta, float px, float py, const Bounds& view, float contentH) {
            const float next = std::clamp(scale + delta, poster::kMinScale, poster::kMaxScale);
            if (std::abs(next - scale) < 1e-4F) return false;
            x = px - (px - x) * next / scale;
            y = goalY = py - (py - y) * next / scale;
            scale = next;
            Clamp(view, contentH);
            return true;
        }
        void Pan(float dx, float dy, const Bounds& view, float contentH) {
            x += dx;
            y = goalY = y + dy;
            Clamp(view, contentH);
        }
        // PerkGrid.onKeyDown after a step: shift so the selection's centre stays inside (150, 62)-(1130, 400); a step
        // onto the first row shows the poster's top, onto the last its bottom. x moves at once, y eases.
        void Follow(Cell cell, int rows, bool rowChanged, const Bounds& view, float contentH) {
            const auto box = poster::CellBox(cell);
            const float cx = x + (box[0] + box[2] / 2) * scale, cy = goalY + (box[1] + box[3] / 2) * scale;
            x += cx < 150 ? 150 - cx : cx > 1130 ? 1130 - cx : 0;
            goalY += cy < 62 ? 62 - cy : cy > 400 ? 400 - cy : 0;
            if (rowChanged && cell.row == 0) goalY = 1e9F;
            if (rowChanged && cell.row == rows - 1) goalY = -1e9F;
            Clamp(view, contentH);
        }
        // PerkGrid.onUpdate's hover scroll: the pointer at the view's edge pans the poster, in stage units per 60 fps frame.
        static std::array<float, 2> EdgeScroll(float mouseX, float mouseY, const Bounds& view) {
            const float dx = mouseX < view[0] + 20 ? 22.5F : mouseX > view[2] - 70 ? -22.5F : 0.0F;
            const float dy = mouseY < view[1] + 10 ? 15.0F : mouseY > view[3] - 15 ? -15.0F : 0.0F;
            return {dx, dy};
        }
        // The tween's Strong.easeOut over 10 frames, as an exponential ease.
        void Ease(float dt) { y += (goalY - y) * std::min(1.0F, dt * 12); }
        // A poster box (CellBox units) in the view.
        std::array<float, 4> Place(const std::array<float, 4>& box) const { return {x + box[0] * scale, y + box[1] * scale, box[2] * scale, box[3] * scale}; }
    };

    // The FO76 card strip's scroll (stage units). It eases to centre a card picked by key, pad, wheel or tab; a card the
    // pointer picks must not move it, or the next card slides under the pointer, is picked in turn and the strip runs to
    // its end. `pointerX` over the strip near a side pans that way.
    namespace strip {
        inline constexpr float kEdge = 60, kPanPerSecond = 600;
        inline float Scroll(float scroll, float centred, float maxScroll, bool pointerPicked, std::optional<float> pointerX, float dt) {
            if (!pointerPicked) scroll += (std::clamp(centred, 0.0F, maxScroll) - scroll) * std::min(1.0F, dt * 12);
            else if (pointerX) scroll += (*pointerX < kEdge ? -1.0F : *pointerX > 1280 - kEdge ? 1.0F : 0.0F) * kPanPerSecond * dt;
            return std::clamp(scroll, 0.0F, maxScroll);
        }
    }

    // LevelUpMenu.SetInfoClipLocation: the card sits above the meter unless the selection is low on screen.
    inline bool InfoOnTop(float selectionY) { return selectionY > 460; }

    // A screen box (x0 y0 x1 y1 pixels on a screenW x screenH display) as x y w h in a clip's parent, given the movie's
    // visible stage rect and the parent's concatenated matrix (a, d, tx, ty; no rotation).
    inline std::optional<std::array<double, 4>> ToLocal(const std::array<float, 4>& box, const std::array<float, 4>& visible, float screenW,
                                                        float screenH, const std::array<double, 4>& parent) {
        if (box[2] <= box[0] || box[3] <= box[1] || screenW <= 0 || screenH <= 0 || parent[0] == 0 || parent[1] == 0) return std::nullopt;
        const double toX = (visible[2] - visible[0]) / screenW, toY = (visible[3] - visible[1]) / screenH;
        return std::array<double, 4>{(visible[0] + box[0] * toX - parent[2]) / parent[0], (visible[1] + box[1] * toY - parent[3]) / parent[1],
                                     (box[2] - box[0]) * toX / parent[0], (box[3] - box[1]) * toY / parent[1]};
    }

    // Where a Vault Boy clip goes in its parent so its art (`bounds`, x y w h in the clip's own units) fills the
    // parent-space box `local` (ToLocal), centred.
    struct ClipPlace {
        double x{}, y{}, scale{};
    };
    inline std::optional<ClipPlace> FitArt(const std::array<double, 4>& local, const std::array<double, 4>& bounds) {
        if (local[2] <= 0 || local[3] <= 0 || bounds[2] <= 0 || bounds[3] <= 0) return std::nullopt;
        const double scale = std::min(local[2] / bounds[2], local[3] / bounds[3]);
        return ClipPlace{local[0] + (local[2] - bounds[2] * scale) / 2 - bounds[0] * scale,
                         local[1] + (local[3] - bounds[3] * scale) / 2 - bounds[1] * scale, scale};
    }

    // Provider hints' pad buttons on the chart (FUSIONUI_PAD_*; FUSIONUI_PAD_COUNT: none), from what each asks for. The
    // chart leaves X, Y, the stick clicks and View; a hint keeps its own when no earlier hint has it, else takes the next
    // of those no hint has, so one press never fires two providers' hints.
    inline std::vector<std::uint32_t> HintPads(const std::vector<std::uint32_t>& requested) {
        static constexpr std::array<std::uint32_t, 5> kFree{FUSIONUI_PAD_X, FUSIONUI_PAD_Y, FUSIONUI_PAD_RS, FUSIONUI_PAD_LS, FUSIONUI_PAD_BACK};
        std::vector<std::uint32_t> out(requested.size(), FUSIONUI_PAD_COUNT);
        const auto open = [&](std::uint32_t pad) { return std::ranges::find(kFree, pad) != kFree.end() && std::ranges::find(out, pad) == out.end(); };
        for (std::size_t i = 0; i < requested.size(); ++i)
            if (open(requested[i])) out[i] = requested[i];
        for (auto& pad : out)
            for (const auto candidate : kFree)
                if (pad == FUSIONUI_PAD_COUNT && open(candidate)) pad = candidate;
        return out;
    }
}
