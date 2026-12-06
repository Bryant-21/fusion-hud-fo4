#pragma once
// In-game HUD layout editor. Draws every movable HUD component of the current style family with sample content,
// a side panel (components by group, visibility, X / Y / scale, presets) and edits with the mouse: click selects,
// Ctrl+click adds, drag moves (snapping to the grid, screen edges, centre and other components; Alt off, Shift one
// axis), wheel scales, V hides, R resets, Ctrl+Z / Ctrl+Y undo and redo, Ctrl+S or Enter saves, Esc cancels.
// H (or a row's eye) hides a piece while editing only, never saved, so the player can reach what it covers. The
// panel moves by its grip and minimizes to its title row.
// Saves to fusionui::fo4::hud::layout::File(). Draw it every frame from a modal client.
#include "fusionhud/Hud.h"
#include "core/HudLayout.h"

#include <array>
#include <string>
#include <vector>

namespace fusionui::screens::hudlayout {
    namespace hl = core::hudlayout;

    class Editor {
    public:
        enum class Result { Editing, Saved, Cancelled };

        // Starts from the saved layout of the current style family.
        void Open();
        Result Draw(const hud::Palette& palette = {});

        // For previews and tests: select a component as a click would.
        void Select(hl::Id id) { selected_ = {id}; }
        void HideWhileEditing(hl::Id id) { editorHidden_[static_cast<std::size_t>(id)] = true; }

    private:
        void Commit();
        bool Save();
        void LoadPresets();
        void DrawSamples(const hud::Palette& palette) const;
        void HandleCanvas(const std::array<hl::Rect, hl::kCount>& boxes, float base);
        void HandleKeys(Result& result);
        void DrawOverlay(const std::array<hl::Rect, hl::kCount>& boxes, float base) const;
        void DrawPanel(Result& result, float base);
        bool Selected(hl::Id id) const;

        hl::Family family_{};
        hl::Layout working_, dragOrigin_;
        hl::History history_;
        std::vector<hl::Id> selected_;
        std::array<bool, hl::kCount> editorHidden_{};
        bool grid_ = true, snap_ = true, dragging_ = false, opened_ = false, panelMinimized_ = false;
        ImVec2 dragStart_{}, panelSize_{};  // panelSize_: the full panel's size, put back on restore
        hl::Rect dragBox_{}, panel_{};
        float guideX_ = -1, guideY_ = -1;
        hl::Id hovered_ = hl::Id::None;
        std::vector<std::string> presets_;
        char presetName_[48]{};
        std::string status_;
    };
}
