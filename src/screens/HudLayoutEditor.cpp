#include "styles/WeaponPart.h"
#include "hud/StatusHud.h"
#include "fusionhud/HudLayoutEditor.h"
#include "core/HudLayoutEditorRules.h"
#include "core/HudLayoutSamples.h"
#include "styles/common/MenuParts.h"
#include "fusionhud/HudExtras.h"
#include "fusionhud/HudOverlays.h"
#include "fusionui/Common.h"
#include "core/HudElements.h"
#include "fusionui/fo4/Hud.h"
#include "fusionui/fo76/Theme.h"
#include "fusionui/modern/Theme.h"
#include "fusionui/modern/Widgets.h"
#include "fusionframework/Config.h"
#include "hud/Keybinds.h"
#include "hud/UiText.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <utility>

namespace fusionui::screens::hudlayout {
    namespace {
        namespace fo4hud = fo4::hud;
        namespace wl = fusionhud::weaponlayout;
        constexpr float kGrid = 40.0F;       // stage units
        constexpr float kSnapPixels = 8.0F;
        constexpr float kWheelStep = 0.05F;
        constexpr float kHiddenAlpha = 0.25F;
        constexpr std::array kTwins{le::Twins{"FusionHUD.activate_prompt", "hold"}, le::Twins{"loot", "FusionHUD.item_card"}};
        constexpr const char* kMoveGlyph = "\xEF\x82\xB2";      // f0b2 up-down-left-right
        constexpr const char* kMinimizeGlyph = "\xEF\x81\xA8";  // f068 minus

        std::string FamilyLabel(hl::Family family) {
            switch (family) {
            case hl::Family::Fo4: return fusionhud::i18n::Text("$FusionHUD_OptFallout4", "Fallout 4");
            case hl::Family::Pipboy3000: return fusionhud::i18n::Text("$FusionHUD_OptFallout3NewVegas", "Fallout 3 / New Vegas");
            case hl::Family::Skyrim: return fusionhud::i18n::Text("$FusionHUD_OptSkyrim", "Skyrim");
            case hl::Family::Starfield: return fusionhud::i18n::Text("$FusionHUD_OptStarfield", "Starfield");
            case hl::Family::Fo76Minimal: return fusionhud::i18n::Text("$FusionHUD_OptFallout76Minimal", "Fallout 76 Minimal");
            default: return fusionhud::i18n::Text("$FusionHUD_OptFallout76", "Fallout 76");
            }
        }

        bool Pressed(ImGuiKey key) { return ImGui::IsKeyPressed(key, false); }

        std::string Name(const hl::Info& info) {
            return fusionhud::i18n::Text("$FusionHUD_LayoutPart_" + std::string(info.key), info.label);
        }

        std::string AreaName(le::Area area) {
            using enum le::Area;
            switch (area) {
            case TopLeft: return fusionhud::i18n::Text("$FusionHUD_LayoutArea_TopLeft", "Top left");
            case Top: return fusionhud::i18n::Text("$FusionHUD_LayoutArea_Top", "Top");
            case TopRight: return fusionhud::i18n::Text("$FusionHUD_LayoutArea_TopRight", "Top right");
            case Left: return fusionhud::i18n::Text("$FusionHUD_LayoutArea_Left", "Left");
            case Centre: return fusionhud::i18n::Text("$FusionHUD_LayoutArea_Centre", "Centre");
            case Right: return fusionhud::i18n::Text("$FusionHUD_LayoutArea_Right", "Right");
            case BottomLeft: return fusionhud::i18n::Text("$FusionHUD_LayoutArea_BottomLeft", "Bottom left");
            case Bottom: return fusionhud::i18n::Text("$FusionHUD_LayoutArea_Bottom", "Bottom");
            case BottomRight: return fusionhud::i18n::Text("$FusionHUD_LayoutArea_BottomRight", "Bottom right");
            default: return fusionhud::i18n::Text("$FusionHUD_LayoutArea_World", "World markers");
            }
        }
    }

    void Editor::Open() {
        family_ = fo4hud::layout::CurrentFamily();
        wl::Prepare(family_);
        working_ = le::Joined(fo4hud::layout::Saved(family_), fo4hud::layout::SavedElements(family_));
        AddMissing();
        history_.Reset(working_);
        selected_.clear();
        editorHidden_.clear();
        areaOpen_ = {};
        reveal_.clear();
        listHovered_.clear();
        presetsOpen_ = false;
        panelMinimized_ = false;
        panelSize_ = {};
        dragging_ = false;
        status_.clear();
        opened_ = true;
        LoadPresets();
    }

    bool Editor::Selected(const std::string& key) const { return std::ranges::contains(selected_, key); }

    const le::Piece* Editor::Find(const std::string& key) const {
        const auto found = std::ranges::find(pieces_, key, &le::Piece::key);
        return found == pieces_.end() ? nullptr : &*found;
    }

    bool Editor::Hideable(const std::string& key) const {
        const auto* piece = Find(key);
        return piece && piece->hideable;
    }

    // Elements added since: at their default place, and not a step to undo.
    void Editor::AddMissing() {
        for (const auto& entry : wl::entries) working_.try_emplace(entry.key);
        for (const auto& element : core::hudelements::List()) working_.try_emplace(element.key);
    }

    void Editor::Commit() { history_.Push(working_); }

    bool Editor::Save() {
        const auto family = family_;
        const auto own = le::Own(working_);
        const auto elements = le::Elements(working_);
        if (!hl::Update(fo4hud::layout::File(), [&](hl::cfg::Document& document) {
                hl::Write(document, family, own);
                hl::WriteExt(document, family, elements);
            })) {
            const auto file = fo4hud::layout::File().filename().string();
            status_ = std::vformat(fusionhud::i18n::Text("$FusionHUD_CouldNotSaveFile", "Could not save {}"), std::make_format_args(file));
            return false;
        }
        fo4hud::layout::SetSaved(family_, own);
        fo4hud::layout::SetSavedElements(family_, elements);
        return true;
    }

    // A preset keeps one table per style family; this editor lists and deletes only its own family's.
    void Editor::LoadPresets() {
        const auto document = hl::Load(fo4hud::layout::File());
        presets_ = hl::PresetNames(document);
        std::erase_if(presets_, [&](const std::string& name) { return !document.Table("presets." + name + "." + std::string(hl::FamilyKey(family_))); });
    }

    void Editor::DrawSamples(const hud::Palette& palette) const {
        using namespace hud;
        auto s = fusionhud::layoutsamples::Make();
        fusionhud::statushud::PreviewEquipment(s.right);
        auto dialogue = s.dialogue;
        dialogue.layout = fusionhud::dialogue::ResolveLayout(fusionhud::dialogue::LayoutSetting::Auto, family_ == hl::Family::Fo4, false, false);
        fusionhud::dialogue::history::Scroll scroll;
        fusionhud::dialogue::DrawHistory(s.history, scroll, std::nullopt);
        fusionhud::dialogue::Draw(dialogue, 0, std::nullopt);
        const auto talk = fusionhud::i18n::Text("$FusionHUD_PreviewTalk", "Talk");
        const auto transfer = fusionhud::i18n::Text("$FusionHUD_PreviewTransfer", "Transfer");
        const auto inventory = fusionhud::i18n::Text("$FusionHUD_PreviewInventory", "Inventory");
        const std::vector<fusionui::fo4::Hint> hints{{FUSIONUI_PAD_A, "E", talk.c_str()}, {FUSIONUI_PAD_X, "R", transfer.c_str()},
                                                    {FUSIONUI_PAD_Y, "Q", inventory.c_str()}};
        fusionhud::menuparts::HudHintBar(hints);
        MagickaBar(s.magicka, palette, 1);
        HealthGroup(s.health, palette, 1);
        RightGroup(s.right, palette, 1);
        FusionCoreGauge(s.fusionCore, palette, 1);
        CompassGroup(s.compass, palette, 1);
        QuestTracker(s.quests, palette, 1);
        EnemyGroup(s.enemy, palette, 1);
        StealthBrackets(s.stealth, palette, 1);
        CritMeter(s.crit, palette, 1);
        EncounterBar(s.encounter, palette, 1);
        HoldPrompt(s.hold, palette, 1);
        HoldPrompt(s.activate, palette, 1);
        CrosshairGroup(s.crosshair, palette, 1);
        ExperienceMeter(s.experience, palette, 1);
        TeamRows(s.team, palette, 1);
        QuickLootPanel(s.quickLoot, palette, 1);
        ItemHoverDetails(s.itemHover, palette, 1);
        auto currency = s.currency;
        currency.age = 1.5F;
        CurrencyFlyout(currency, 1);
        auto challenge = s.challenge;
        challenge.age = 1.0F;
        ChallengeUpdate(challenge, 1);
        VaultBoyFrame({.preview = true}, palette, 1);
        TutorialPopup(s.tutorial, palette, 1);
        MessageList(s.messages, palette, 1);
        auto reward = s.reward;
        reward.age = std::min(1.5F, RewardLife(reward) / 2);
        RewardBanner(reward, palette, 1);
        LocationText(s.location, palette, 1);
        SubtitleText(s.subtitle, palette, 1);
        RevivePrompt(s.revive, 1);
        PromptPanelOverlay(s.modePrompts, palette, 1);
        FatigueGain(s.fatigue, palette, 1);
        FlashlightIndicator(s.flashlight, palette, 1);
        PowerArmorWarningPlate(s.powerArmorWarning, palette, 1);
    }

    void Editor::CollectPieces() {
        pieces_.clear();
        for (const auto& info : hl::kComponents) {
            if (!hl::Editable(family_, info.id)) continue;
            le::Piece piece{.key = std::string(info.key), .name = Name(info), .world = info.group == hl::Group::World, .hideable = hl::Hideable(info.id),
                            .defaults = fo4hud::layout::DefaultBox(info.id)};
            if (!undrawn_.contains(piece.key)) piece.box = fo4hud::layout::Box(info.id);
            pieces_.push_back(std::move(piece));
        }
        for (const auto& entry : wl::entries) {
            const auto& part = wl::Current().parts[static_cast<size_t>(entry.slot)];
            le::Piece piece{.key = entry.key, .name = fusionhud::i18n::Text("$FusionHUD_LayoutPart_" + std::string(entry.id), entry.label),
                            .defaults = part.defaults};
            if (!undrawn_.contains(piece.key)) piece.box = part.box;
            pieces_.push_back(std::move(piece));
        }
        for (const auto& element : core::hudelements::List()) {
            le::Piece piece{.key = element.key, .name = element.label, .world = !element.movable,
                            .defaults = core::hudelements::DefaultBox(element.id, family_), .element = element.id};
            const auto& transform = working_[piece.key];
            if (!editorHidden_.contains(piece.key)) piece.box = core::hudelements::Preview(element.id, family_, transform, transform.visible ? 1 : kHiddenAlpha);
            pieces_.push_back(std::move(piece));
        }
    }

    Editor::Result Editor::Draw(const hud::Palette& palette) {
        if (!opened_ || family_ != fo4hud::layout::CurrentFamily()) Open();
        auto result = Result::Editing;
        const auto& io = ImGui::GetIO();
        const float base = hl::StageScale(io.DisplaySize.x, io.DisplaySize.y, fo4::kFo76Stage.w, fo4::kFo76Stage.h);

        AddMissing();
        const auto before = std::exchange(undrawn_, editorHidden_);
        for (const auto& twins : kTwins) {
            if (editorHidden_.contains(twins.first) || editorHidden_.contains(twins.second)) continue;
            const auto picked = [&](std::string_view key) { return Selected(std::string(key)) || listHovered_ == key; };
            const auto covered = le::Covered(working_, twins, picked);
            // One a drag uncovered stays until the release, or snapping back onto it would hide and show it every frame.
            if (!covered.empty() && (!dragging_ || before.contains(covered))) undrawn_.emplace(covered);
        }
        const auto shown = le::Shown(working_, undrawn_);
        fo4hud::layout::Use(&shown, kHiddenAlpha);
        core::hudelements::SetLook(family_, palette.hud);
        fo4hud::Begin("##hud-layout-editor", fo4::kFo76Stage);
        if (grid_) {
            auto* list = fo4::Canvas();
            const float step = kGrid * base;
            for (float x = 0; x <= io.DisplaySize.x; x += step) list->AddLine({x, 0}, {x, io.DisplaySize.y}, IM_COL32(255, 255, 255, 18));
            for (float y = 0; y <= io.DisplaySize.y; y += step) list->AddLine({0, y}, {io.DisplaySize.x, y}, IM_COL32(255, 255, 255, 18));
            list->AddLine({io.DisplaySize.x / 2, 0}, {io.DisplaySize.x / 2, io.DisplaySize.y}, IM_COL32(255, 255, 255, 40));
            list->AddLine({0, io.DisplaySize.y / 2}, {io.DisplaySize.x, io.DisplaySize.y / 2}, IM_COL32(255, 255, 255, 40));
        }
        auto& preview = wl::Current();
        preview.editing = true;
        for (const auto& entry : wl::entries) {
            const auto t = working_.at(entry.key);
            preview.parts[static_cast<size_t>(entry.slot)] = {.transform = t,
                .alpha = undrawn_.contains(entry.key) ? 0.F : t.visible ? 1.F : kHiddenAlpha};
        }
        DrawSamples(palette);
        preview.editing = false;
        CollectPieces();
        std::erase_if(selected_, [&](const std::string& key) { return editorHidden_.contains(key) || !Find(key); });
        HandleCanvas(base);
        DrawOverlay(base);
        fo4hud::End();
        fo4hud::layout::Use(nullptr);

        DrawPanel(result, base);
        HandleKeys(result);
        if (result == Result::Saved && !Save()) result = Result::Editing;
        if (result != Result::Editing) opened_ = false;
        return result;
    }

    void Editor::HandleCanvas(float base) {
        const auto& io = ImGui::GetIO();
        const auto mouse = io.MousePos;
        const bool overPanel = panel_.Contains(mouse.x, mouse.y);
        hovered_.clear();
        if (!overPanel && !dragging_) {
            float smallest = FLT_MAX;
            for (const auto& piece : pieces_) {
                if (!piece.box.Empty() && piece.box.Contains(mouse.x, mouse.y) && piece.box.Area() < smallest) {
                    smallest = piece.box.Area();
                    hovered_ = piece.key;
                }
            }
        }

        if (!overPanel && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            if (hovered_.empty()) {
                if (!io.KeyCtrl) selected_.clear();
            } else if (io.KeyCtrl) {
                Pick(hovered_, true);
                reveal_ = hovered_;
            } else if (!Selected(hovered_)) {
                selected_ = {hovered_};
                reveal_ = hovered_;
            }
            if (Selected(hovered_)) {
                dragging_ = true;
                dragStart_ = mouse;
                dragOrigin_ = working_;
                dragBox_ = {};
                for (const auto& piece : pieces_)
                    if (Selected(piece.key)) dragBox_ = hl::Union(dragBox_, piece.box);
            }
        }

        guideX_ = guideY_ = -1;
        if (dragging_) {
            if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                dragging_ = false;
                Commit();
            } else {
                float dx = mouse.x - dragStart_.x, dy = mouse.y - dragStart_.y;
                const bool lockX = io.KeyShift && std::abs(dx) < std::abs(dy), lockY = io.KeyShift && !lockX;
                if (io.KeyShift) {
                    const auto locked = hl::LockAxis(dx, dy);
                    dx = locked[0];
                    dy = locked[1];
                }
                if (snap_ && !io.KeyAlt) {
                    std::vector<float> xs{0, io.DisplaySize.x / 2, io.DisplaySize.x}, ys{0, io.DisplaySize.y / 2, io.DisplaySize.y};
                    for (const auto& piece : pieces_) {
                        const auto& box = piece.box;
                        if (box.Empty() || Selected(piece.key)) continue;
                        xs.insert(xs.end(), {box.x0, (box.x0 + box.x1) / 2, box.x1});
                        ys.insert(ys.end(), {box.y0, (box.y0 + box.y1) / 2, box.y1});
                    }
                    const float grid = grid_ ? kGrid * base : 0;
                    if (!lockX) dx += hl::SnapAxis(dragBox_.x0 + dx, dragBox_.x1 + dx, xs, grid, kSnapPixels, &guideX_);
                    if (!lockY) dy += hl::SnapAxis(dragBox_.y0 + dy, dragBox_.y1 + dy, ys, grid, kSnapPixels, &guideY_);
                }
                for (const auto& key : selected_) {
                    working_[key].x = dragOrigin_[key].x + dx / base;
                    working_[key].y = dragOrigin_[key].y + dy / base;
                }
            }
        }

        if (!overPanel && io.MouseWheel != 0) {
            auto targets = selected_;
            if (targets.empty() && !hovered_.empty()) targets = {hovered_};
            for (const auto& key : targets) {
                auto& scale = working_[key].scale;
                scale = std::clamp(std::round((scale + io.MouseWheel * kWheelStep) / kWheelStep) * kWheelStep, hl::kMinScale, hl::kMaxScale);
            }
            if (!targets.empty()) Commit();
        }
    }

    void Editor::HandleKeys(Result& result) {
        const auto& io = ImGui::GetIO();
        if (io.WantTextInput) return;
        namespace keybinds = fusionhud::keybinds;
        if (keybinds::ImPressed("layoutUndoKey")) {
            if (const auto* state = history_.Undo()) working_ = *state;
        } else if (keybinds::ImPressed("layoutRedoKey")) {
            if (const auto* state = history_.Redo()) working_ = *state;
        } else if (keybinds::ImPressed("layoutSaveKey") || Pressed(ImGuiKey_Enter) || Pressed(ImGuiKey_KeypadEnter)) {
            result = Result::Saved;
        } else if (Pressed(ImGuiKey_Escape)) {
            result = Result::Cancelled;
        } else if (!io.KeyCtrl && keybinds::ImPressed("layoutHideKey") && !selected_.empty()) {
            const bool show = std::ranges::any_of(selected_, [&](const std::string& key) { return Hideable(key) && !working_[key].visible; });
            for (const auto& key : selected_)
                if (Hideable(key)) working_[key].visible = show;
            Commit();
        } else if (!io.KeyCtrl && keybinds::ImPressed("layoutHideWhileEditingKey")) {
            editorHidden_.insert(selected_.begin(), selected_.end());
        } else if (!io.KeyCtrl && keybinds::ImPressed("layoutResetKey") && !selected_.empty()) {
            for (const auto& key : selected_) working_[key] = {};
            Commit();
        } else if (!io.KeyCtrl && keybinds::ImPressed("layoutGridKey")) {
            grid_ = !grid_;
        }
    }

    void Editor::DrawOverlay(float base) const {
        auto* list = fo4::Canvas();
        const auto& io = ImGui::GetIO();
        const ImU32 accent = fo76::theme::MenuInk() | IM_COL32_A_MASK;
        for (const auto& piece : pieces_) {
            const auto& box = piece.box;
            if (box.Empty()) continue;
            const auto& transform = working_.at(piece.key);
            const bool selected = Selected(piece.key), hovered = piece.key == hovered_ || piece.key == listHovered_,
                       hidden = !transform.visible && piece.hideable;
            const ImU32 color = selected ? accent : hovered ? IM_COL32(255, 255, 255, 200) : hidden ? IM_COL32(255, 90, 70, 110) : IM_COL32(255, 255, 255, 60);
            list->AddRect({box.x0 - 2, box.y0 - 2}, {box.x1 + 2, box.y1 + 2}, color, 0, 0, selected ? 2.0F : 1.0F);
            if (selected || hovered || hidden) {
                const float percent = transform.scale * 100;
                const auto label = hidden ? std::vformat(fusionhud::i18n::Text("$FusionHUD_LayoutHiddenLabel", "{} (hidden)  {:.0f}%"), std::make_format_args(piece.name, percent))
                                          : std::format("{}  {:.0f}%", piece.name, percent);
                const float size = std::max(13.0F, 15.0F * base);
                list->AddText(modern::theme::CurrentFonts().bold, size, {box.x0, box.y0 - size - 4}, color, label.c_str());
            }
        }
        if (guideX_ >= 0) list->AddLine({guideX_, 0}, {guideX_, io.DisplaySize.y}, IM_COL32(80, 220, 255, 200));
        if (guideY_ >= 0) list->AddLine({0, guideY_}, {io.DisplaySize.x, guideY_}, IM_COL32(80, 220, 255, 200));
    }

    void Editor::Pick(const std::string& key, bool add) {
        if (!add) selected_ = {key};
        else if (Selected(key)) std::erase(selected_, key);
        else selected_.push_back(key);
    }

    void Editor::DrawPanel(Result& result, float base) {
        namespace theme = modern::theme;
        namespace w = modern::w;
        namespace icon = modern::icon;
        const auto& io = ImGui::GetIO();
        theme::Apply(std::max(1.0F, io.DisplaySize.y / 1080.0F));
        w::FontScope font(theme::CurrentFonts().body, theme::BodySize);
        const float width = theme::Px(420);
        ImGui::SetNextWindowPos({io.DisplaySize.x - width - 40 * base, 200 * base}, ImGuiCond_Appearing);
        ImGui::SetNextWindowSize({width, std::min(io.DisplaySize.y - 240 * base, theme::Px(680))}, ImGuiCond_Appearing);
        if (!panelMinimized_ && panelSize_.x > 0) {
            ImGui::SetNextWindowSize(panelSize_);
            panelSize_ = {};
        }
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {theme::Px(18), theme::Px(14)});
        ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::Vec(theme::Translucent(theme::Background)));
        ImGui::PushStyleColor(ImGuiCol_Border, theme::Vec(theme::Border));
        const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
                                       (panelMinimized_ ? ImGuiWindowFlags_AlwaysAutoResize : 0);
        ImGui::Begin("##hud-layout-panel", nullptr, flags);
        const auto pos = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
        panel_ = {pos.x, pos.y, pos.x + size.x, pos.y + size.y};

        w::Title(fusionhud::i18n::Text("$FusionHUD_HudLayout", "HUD Layout"));
        const float side = ImGui::GetFrameHeight();
        const float iconsX = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - 2 * side - ImGui::GetStyle().ItemSpacing.x;
        ImGui::SameLine(panelMinimized_ ? 0.0F : iconsX);
        w::Icon("move", kMoveGlyph, fusionhud::i18n::Text("$FusionHUD_LayoutMovePanel", "Drag to move the panel").c_str());
        if (ImGui::IsItemActive()) ImGui::SetWindowPos({pos.x + io.MouseDelta.x, pos.y + io.MouseDelta.y});
        ImGui::SameLine();
        const bool minimized = panelMinimized_;
        if (w::Icon("minimize", minimized ? icon::Plus : kMinimizeGlyph,
                    minimized ? fusionhud::i18n::Text("$FusionHUD_LayoutRestorePanel", "Restore the panel").c_str()
                              : fusionhud::i18n::Text("$FusionHUD_LayoutMinimizePanel", "Minimize the panel").c_str())) {
            if (!minimized) panelSize_ = size;
            panelMinimized_ = !minimized;
        }
        if (minimized) {
            ImGui::End();
            ImGui::PopStyleColor(2);
            ImGui::PopStyleVar();
            return;
        }
        w::Muted(FamilyLabel(family_));
        if (w::Primary(fusionhud::i18n::Text("$FusionHUD_Save", "Save").c_str())) result = Result::Saved;
        ImGui::SameLine();
        if (w::Button(fusionhud::i18n::Text("$Cancel", "Cancel").c_str())) result = Result::Cancelled;
        ImGui::SameLine();
        if (w::Button(fusionhud::i18n::Text("$FusionHUD_Undo", "Undo").c_str(), history_.CanUndo())) working_ = *history_.Undo();
        ImGui::SameLine();
        if (w::Button(fusionhud::i18n::Text("$FusionHUD_Redo", "Redo").c_str(), history_.CanRedo())) working_ = *history_.Redo();
        if (w::Switch(fusionhud::i18n::Text("$FusionHUD_Grid", "Grid").c_str(), grid_)) grid_ = !grid_;
        ImGui::SameLine();
        if (w::Switch(fusionhud::i18n::Text("$FusionHUD_Snap", "Snap").c_str(), snap_)) snap_ = !snap_;
        if (!editorHidden_.empty()) {
            ImGui::SameLine();
            if (w::Button(fusionhud::i18n::Text("$FusionHUD_LayoutShowAll", "Show all").c_str())) editorHidden_.clear();
        }
        if (!status_.empty()) w::Callout(status_, w::Tone::Error);

        {
            w::FontScope bold(theme::CurrentFonts().bold, theme::BodySize);
            const auto label = std::format("{}  {}##presets", presetsOpen_ ? icon::Down : icon::Right, fusionhud::i18n::Text("$FusionHUD_Presets", "Presets"));
            if (ImGui::Selectable(label.c_str(), false)) presetsOpen_ = !presetsOpen_;
        }
        if (presetsOpen_) {
            if (w::Button(fusionhud::i18n::Text("$Default", "Default").c_str())) {
                le::Take(working_, pieces_, {}, {}, {});
                Commit();
            }
            ImGui::SameLine();
            if (w::Button(fusionhud::i18n::Text("$FusionHUD_Minimal", "Minimal").c_str())) {
                le::Take(working_, pieces_, hl::Minimal(), {}, {.visible = false});
                Commit();
            }
            std::string remove;
            for (const auto& name : presets_) {
                ImGui::PushID(name.c_str());
                if (w::Button(name.c_str())) {
                    const auto document = hl::Load(fo4hud::layout::File());
                    const auto own = hl::Read(document, family_, name);
                    le::Take(working_, pieces_, own, wl::Preset(document, family_, name, own), {});
                    Commit();
                }
                ImGui::SameLine(0, theme::Px(2));
                if (w::Icon("delete", icon::Trash, fusionhud::i18n::Text("$FusionHUD_DeletePreset", "Delete preset").c_str())) remove = name;
                ImGui::PopID();
            }
            if (!remove.empty()) {
                hl::Update(fo4hud::layout::File(), [&](hl::cfg::Document& document) {
                    const auto table = "presets." + remove;
                    document.Remove(table, hl::FamilyKey(family_));
                    if (const auto* rest = document.Table(table); !rest || rest->as_table().empty()) hl::RemovePreset(document, remove);
                });
                LoadPresets();
            }
            const auto name = hl::PresetName(presetName_);
            const float saveWidth = theme::Px(120);
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - saveWidth - ImGui::GetStyle().ItemSpacing.x);
            ImGui::InputTextWithHint("##preset", fusionhud::i18n::Text("$FusionHUD_PresetName", "Preset name").c_str(), presetName_, sizeof(presetName_));
            ImGui::SameLine();
            if (w::Button(fusionhud::i18n::Text("$FusionHUD_SavePreset", "Save preset").c_str(), !name.empty(), {saveWidth, 0})) {
                const auto family = family_;
                if (hl::Update(fo4hud::layout::File(), [&](hl::cfg::Document& document) {
                        hl::Write(document, family, le::Own(working_), name);
                        hl::WriteExt(document, family, le::Elements(working_), name);
                    })) {
                    presetName_[0] = '\0';
                    LoadPresets();
                } else {
                    status_ = fusionhud::i18n::Text("$FusionHUD_CouldNotSavePreset", "Could not save the preset");
                }
            }
        }
        ImGui::Separator();

        const auto& style = ImGui::GetStyle();
        const float footer = (selected_.empty() ? ImGui::GetTextLineHeightWithSpacing() : 4 * ImGui::GetFrameHeightWithSpacing()) +
                             ImGui::GetFrameHeightWithSpacing() + 2 * style.ItemSpacing.y;
        ImGui::BeginChild("##components", {0, -footer});
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {style.FramePadding.x, theme::Px(2)});
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {style.ItemSpacing.x, theme::Px(3)});
        DrawList(le::Rows(pieces_, fo4::kFo76Stage.w, fo4::kFo76Stage.h));
        ImGui::PopStyleVar(2);
        ImGui::EndChild();
        ImGui::Separator();
        DrawSelection();

        w::Muted(fusionhud::i18n::Text("$FusionHUD_LayoutHelpSelect", "Click select, Ctrl+click add, drag move"));
        ImGui::SameLine();
        using fusionhud::keybinds::KeyName;
        const auto hide = KeyName("layoutHideKey"), reset = KeyName("layoutResetKey"), grid = KeyName("layoutGridKey");
        const auto hideWhileEditing = KeyName("layoutHideWhileEditingKey"), undo = KeyName("layoutUndoKey"), redo = KeyName("layoutRedoKey");
        const auto keys = std::format("{}\n{}\n{}\n{}",
                                      std::vformat(fusionhud::i18n::Text("$FusionHUD_LayoutHelpKeysBound", "Wheel scale  {} hide  {} reset  {} grid"), std::make_format_args(hide, reset, grid)),
                                      std::vformat(fusionhud::i18n::Text("$FusionHUD_LayoutHelpHideWhileEditingBound", "{} hide while editing, to reach what's under it"), std::make_format_args(hideWhileEditing)),
                                      fusionhud::i18n::Text("$FusionHUD_LayoutHelpModifiers", "Alt no snap while held  Shift one axis"),
                                      std::vformat(fusionhud::i18n::Text("$FusionHUD_LayoutHelpShortcutsBound", "{} / {} undo, redo  Enter save  Esc cancel"), std::make_format_args(undo, redo)));
        w::Icon("keys", icon::Info, keys.c_str());
        ImGui::End();
        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar();
    }

    void Editor::DrawList(const std::vector<le::Row>& rows) {
        namespace theme = modern::theme;
        namespace w = modern::w;
        namespace icon = modern::icon;
        const auto& io = ImGui::GetIO();
        // A piece picked on the screen opens its area and comes into view (once it has drawn: a style may skip a frame).
        std::string scrollTo;
        if (const auto row = std::ranges::find(rows, reveal_, [](const le::Row& r) { return r.piece->key; }); row != rows.end()) {
            areaOpen_[static_cast<std::size_t>(row->area)] = true;
            scrollTo = std::exchange(reveal_, {});
        }
        listHovered_.clear();
        const auto showHide = fusionhud::i18n::Text("$FusionHUD_LayoutShowHide", "Show or hide (saved)");
        const auto alwaysShown = fusionhud::i18n::Text("$FusionHUD_LayoutAlwaysShown", "Always shown: its choices stay clickable");
        const float eye = ImGui::GetFrameHeight();
        for (std::size_t a = 0; a < le::kAreaCount; ++a) {
            const auto area = static_cast<le::Area>(a);
            const auto count = std::ranges::count(rows, area, &le::Row::area);
            if (count == 0) continue;
            ImGui::PushID(static_cast<int>(a));
            bool& open = areaOpen_[a];
            const float width = ImGui::GetContentRegionAvail().x;
            {
                w::FontScope bold(theme::CurrentFonts().bold, theme::BodySize);
                const auto label = std::format("{}  {}  ({})##area", open ? icon::Down : icon::Right, AreaName(area), count);
                if (ImGui::Selectable(label.c_str(), false, ImGuiSelectableFlags_AllowOverlap, {width - eye - ImGui::GetStyle().ItemSpacing.x, 0}))
                    open = !open;
            }
            const auto in = [&](const le::Row& row) { return row.area == area && row.piece->hideable; };
            if (std::ranges::any_of(rows, in)) {
                const bool anyShown = std::ranges::any_of(rows, [&](const le::Row& row) { return in(row) && working_[row.piece->key].visible; });
                ImGui::SameLine(width - eye);
                if (w::Icon("area-eye", anyShown ? icon::Eye : icon::EyeSlash,
                            fusionhud::i18n::Text("$FusionHUD_LayoutAreaShowHide", "Show or hide this group").c_str(), anyShown)) {
                    le::ToggleArea(working_, rows, area);
                    Commit();
                }
            }
            if (open) {
                ImGui::Indent(theme::Px(12));
                for (const auto& row : rows) {
                    if (row.area != area) continue;
                    const auto& [key, name, world, hideable, defaults, box, element] = *row.piece;
                    auto& t = working_[key];
                    const bool hidden = hideable && !t.visible;
                    ImGui::PushID(key.c_str());
                    if (w::Icon("eye", hidden ? icon::EyeSlash : icon::Eye, hideable ? showHide.c_str() : alwaysShown.c_str(), !hidden, hideable)) {
                        t.visible = !t.visible;
                        Commit();
                    }
                    ImGui::SameLine();
                    if (hidden) ImGui::PushStyleColor(ImGuiCol_Text, theme::Muted);
                    if (ImGui::Selectable(name.c_str(), Selected(key), ImGuiSelectableFlags_AllowOverlap, {ImGui::GetContentRegionAvail().x, 0}))
                        Pick(key, io.KeyCtrl);
                    if (hidden) ImGui::PopStyleColor();
                    if (ImGui::IsItemHovered()) listHovered_ = key;
                    if (scrollTo == key) ImGui::SetScrollHereY(0.5F);
                    std::string changed = t.scale != 1 ? std::format("{:.0f}%", t.scale * 100) : "";
                    if (t.x != 0 || t.y != 0) changed += changed.empty() ? kMoveGlyph : std::string(" ") + kMoveGlyph;
                    if (!changed.empty()) {
                        const auto min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
                        const auto extent = ImGui::CalcTextSize(changed.c_str());
                        ImGui::GetWindowDrawList()->AddText({max.x - extent.x - theme::Px(6), (min.y + max.y - extent.y) / 2}, theme::Muted, changed.c_str());
                    }
                    ImGui::PopID();
                }
                ImGui::Unindent(theme::Px(12));
            }
            ImGui::PopID();
        }
    }

    void Editor::DrawSelection() {
        namespace w = modern::w;
        if (selected_.empty()) {
            w::Muted(fusionhud::i18n::Text("$FusionHUD_LayoutPickHint", "Click a piece on the screen or in the list"));
            return;
        }
        const bool single = selected_.size() == 1;
        const auto& first = selected_.front();
        const auto* piece = Find(first);
        const auto count = selected_.size();
        const auto title = single && piece ? piece->name : std::vformat(fusionhud::i18n::Text("$FusionHUD_LayoutSelectedCount", "{} selected"),
                                                                       std::make_format_args(count));
        w::Heading(title);
        const auto reset = fusionhud::i18n::Text("$FusionHUD_Reset", "Reset");
        const bool changed = std::ranges::any_of(selected_, [&](const std::string& key) { return working_[key] != hl::Transform{}; });
        ImGui::SameLine(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(reset.c_str()).x -
                        2 * ImGui::GetStyle().FramePadding.x);
        if (w::Button(reset.c_str(), changed)) {
            for (const auto& key : selected_) working_[key] = {};
            Commit();
        }
        // World markers ride their world point: shown or hidden, never moved or scaled.
        if (std::ranges::all_of(selected_, [&](const std::string& key) { const auto* each = Find(key); return each && each->world; })) {
            w::Muted(fusionhud::i18n::Text("$FusionHUD_LayoutWorldOnly", "Follows its place in the world: show or hide only"));
            return;
        }
        if (single) {
            auto& t = working_[first];
            const float field = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) / 2;
            ImGui::SetNextItemWidth(field);
            ImGui::DragFloat("##x", &t.x, 1, -960, 960, "X %.0f");
            if (ImGui::IsItemDeactivatedAfterEdit()) Commit();
            ImGui::SameLine();
            ImGui::SetNextItemWidth(field);
            ImGui::DragFloat("##y", &t.y, 1, -540, 540, "Y %.0f");
            if (ImGui::IsItemDeactivatedAfterEdit()) Commit();
        }
        int percent = static_cast<int>(std::lround(working_[first].scale * 100));
        if (w::SliderInt("##scale", percent, static_cast<int>(std::lround(hl::kMinScale * 100)), static_cast<int>(std::lround(hl::kMaxScale * 100)), "%d%%"))
            for (const auto& key : selected_) working_[key].scale = static_cast<float>(percent) / 100;
        if (ImGui::IsItemDeactivatedAfterEdit()) Commit();
        if (w::Button(fusionhud::i18n::Text("$FusionHUD_LayoutHideWhileEditing", "Hide while editing (not saved)").c_str()))
            editorHidden_.insert(selected_.begin(), selected_.end());
    }
}
