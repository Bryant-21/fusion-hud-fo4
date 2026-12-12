#include "fusionhud/HudLayoutEditor.h"
#include "core/HudLayoutEditorRules.h"
#include "core/HudLayoutSamples.h"
#include "styles/common/MenuParts.h"
#include "fusionhud/HudExtras.h"
#include "fusionhud/HudOverlays.h"
#include "fusionui/Common.h"
#include "fusionui/fo4/Hud.h"
#include "fusionui/fo76/Theme.h"
#include "fusionui/modern/Theme.h"
#include "fusionui/modern/Widgets.h"
#include "fusionframework/Config.h"
#include "hud/UiText.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <utility>

namespace fusionui::screens::hudlayout {
    namespace {
        namespace fo4hud = fo4::hud;
        constexpr float kGrid = 40.0F;       // stage units
        constexpr float kSnapPixels = 8.0F;
        constexpr float kWheelStep = 0.05F;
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

        std::string Name(hl::Id id) {
            if (static_cast<std::size_t>(id) >= hl::kCount) return std::string(parts::Components()[static_cast<std::size_t>(id) - 1].label);
            const auto& info = hl::InfoOf(id);
            return fusionhud::i18n::Text("$FusionHUD_LayoutPart_" + std::string(info.key), info.label);
        }

        std::string AreaName(fusionhud::layouteditor::Area area) {
            using enum fusionhud::layouteditor::Area;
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
        working_ = parts::Read(hl::Load(fo4hud::layout::File()), family_);
        working_.builtin = fo4hud::layout::Saved(family_);
        history_.Reset(working_);
        selected_.clear();
        editorHidden_ = {};
        areaOpen_ = {};
        reveal_ = listHovered_ = hl::Id::None;
        presetsOpen_ = false;
        panelMinimized_ = false;
        panelSize_ = {};
        dragging_ = false;
        status_.clear();
        opened_ = true;
        LoadPresets();
    }

    bool Editor::Selected(hl::Id id) const { return std::ranges::find(selected_, id) != selected_.end(); }

    void Editor::Commit() { history_.Push(working_); }

    bool Editor::Save() {
        const auto family = family_;
        const auto layout = working_;
        if (!hl::Update(fo4hud::layout::File(), [&](hl::cfg::Document& document) { parts::Write(document, family, layout); })) {
            const auto file = fo4hud::layout::File().filename().string();
            status_ = std::vformat(fusionhud::i18n::Text("$FusionHUD_CouldNotSaveFile", "Could not save {}"), std::make_format_args(file));
            return false;
        }
        fo4hud::layout::SetSaved(family_, working_.builtin);
        parts::Invalidate();
        return true;
    }

    void Editor::LoadPresets() { presets_ = hl::PresetNames(hl::Load(fo4hud::layout::File())); }

    void Editor::DrawSamples(const hud::Palette& palette) const {
        using namespace hud;
        const auto s = fusionhud::layoutsamples::Make();
        auto dialogue = s.dialogue;
        dialogue.layout = fusionhud::dialogue::ResolveLayout(fusionhud::dialogue::LayoutSetting::Auto, family_ == hl::Family::Fo4, false, false);
        fusionhud::dialogue::history::Scroll scroll;
        fusionhud::dialogue::DrawHistory(s.history, scroll, std::nullopt);
        fusionhud::dialogue::Draw(dialogue, 0, std::nullopt);
        fusionhud::menuparts::HudHintBar(s.hints);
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
        CrosshairGroup(s.crosshair, palette, 1);
        ExperienceMeter(s.experience, palette, 1);
        TeamRows(s.team, palette, 1);
        // The world-item rollover (s.itemHover) shares the quick-loot place and never shows with it.
        QuickLootPanel(s.quickLoot, palette, 1);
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
        FatigueGain(s.fatigue, palette, 1);
        FlashlightIndicator(s.flashlight, palette, 1);
        PowerArmorWarningPlate(s.powerArmorWarning, palette, 1);
    }

    Editor::Result Editor::Draw(const hud::Palette& palette) {
        if (!opened_ || family_ != fo4hud::layout::CurrentFamily()) Open();
        auto result = Result::Editing;
        const auto& io = ImGui::GetIO();
        const float base = hl::StageScale(io.DisplaySize.x, io.DisplaySize.y, fo4::kFo76Stage.w, fo4::kFo76Stage.h);

        std::erase_if(selected_, [&](hl::Id id) { return editorHidden_[static_cast<std::size_t>(id)]; });
        const auto shown = fusionhud::layouteditor::Shown(working_.builtin, editorHidden_);
        fo4hud::layout::Use(&shown, 0.25F);
        fo4hud::Begin("##hud-layout-editor", fo4::kFo76Stage);
        if (grid_) {
            auto* list = fo4::Canvas();
            const float step = kGrid * base;
            for (float x = 0; x <= io.DisplaySize.x; x += step) list->AddLine({x, 0}, {x, io.DisplaySize.y}, IM_COL32(255, 255, 255, 18));
            for (float y = 0; y <= io.DisplaySize.y; y += step) list->AddLine({0, y}, {io.DisplaySize.x, y}, IM_COL32(255, 255, 255, 18));
            list->AddLine({io.DisplaySize.x / 2, 0}, {io.DisplaySize.x / 2, io.DisplaySize.y}, IM_COL32(255, 255, 255, 40));
            list->AddLine({0, io.DisplaySize.y / 2}, {io.DisplaySize.x, io.DisplaySize.y / 2}, IM_COL32(255, 255, 255, 40));
        }
        DrawSamples(palette);
        std::array<hl::Rect, parts::total> boxes{}, defaults{};
        for (const auto& info : hl::kComponents) {
            if (!hl::Editable(family_, info.id)) continue;
            const auto index = static_cast<std::size_t>(info.id);
            defaults[index] = fo4hud::layout::DefaultBox(info.id);
            if (!editorHidden_[index]) boxes[index] = fo4hud::layout::Box(info.id);
        }
        parts::Preview(working_, editorHidden_, boxes, defaults);
        HandleCanvas(boxes, base);
        DrawOverlay(boxes, base);
        fo4hud::End();
        fo4hud::layout::Use(nullptr);

        DrawPanel(result, base, defaults);
        HandleKeys(result);
        if (result == Result::Saved && !Save()) result = Result::Editing;
        if (result != Result::Editing) opened_ = false;
        return result;
    }

    void Editor::HandleCanvas(const std::array<hl::Rect, parts::total>& boxes, float base) {
        const auto& io = ImGui::GetIO();
        const auto mouse = io.MousePos;
        const bool overPanel = panel_.Contains(mouse.x, mouse.y);
        hovered_ = hl::Id::None;
        if (!overPanel && !dragging_) {
            float smallest = FLT_MAX;
            for (const auto& info : parts::Components()) {
                const auto& box = boxes[static_cast<std::size_t>(info.id)];
                if (!box.Empty() && box.Contains(mouse.x, mouse.y) && box.Area() < smallest) {
                    smallest = box.Area();
                    hovered_ = info.id;
                }
            }
        }

        if (!overPanel && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            if (hovered_ == hl::Id::None) {
                if (!io.KeyCtrl) selected_.clear();
            } else if (io.KeyCtrl) {
                Pick(hovered_, true);
                reveal_ = hovered_;
            } else if (!Selected(hovered_)) {
                selected_ = {hovered_};
                reveal_ = hovered_;
            }
            if (hovered_ != hl::Id::None && Selected(hovered_)) {
                dragging_ = true;
                dragStart_ = mouse;
                dragOrigin_ = working_;
                dragBox_ = {};
                for (const auto id : selected_) dragBox_ = hl::Union(dragBox_, boxes[static_cast<std::size_t>(id)]);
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
                    for (const auto& info : parts::Components()) {
                        const auto& box = boxes[static_cast<std::size_t>(info.id)];
                        if (box.Empty() || Selected(info.id)) continue;
                        xs.insert(xs.end(), {box.x0, (box.x0 + box.x1) / 2, box.x1});
                        ys.insert(ys.end(), {box.y0, (box.y0 + box.y1) / 2, box.y1});
                    }
                    const float grid = grid_ ? kGrid * base : 0;
                    if (!lockX) dx += hl::SnapAxis(dragBox_.x0 + dx, dragBox_.x1 + dx, xs, grid, kSnapPixels, &guideX_);
                    if (!lockY) dy += hl::SnapAxis(dragBox_.y0 + dy, dragBox_.y1 + dy, ys, grid, kSnapPixels, &guideY_);
                }
                for (const auto id : selected_) {
                    working_[id].x = dragOrigin_[id].x + dx / base;
                    working_[id].y = dragOrigin_[id].y + dy / base;
                }
            }
        }

        if (!overPanel && io.MouseWheel != 0) {
            auto targets = selected_;
            if (targets.empty() && hovered_ != hl::Id::None) targets = {hovered_};
            for (const auto id : targets) {
                auto& scale = working_[id].scale;
                scale = std::clamp(std::round((scale + io.MouseWheel * kWheelStep) / kWheelStep) * kWheelStep, hl::kMinScale, hl::kMaxScale);
            }
            if (!targets.empty()) Commit();
        }
    }

    void Editor::HandleKeys(Result& result) {
        const auto& io = ImGui::GetIO();
        if (io.WantTextInput) return;
        if (io.KeyCtrl && Pressed(ImGuiKey_Z)) {
            if (const auto* state = history_.Undo()) working_ = *state;
        } else if (io.KeyCtrl && Pressed(ImGuiKey_Y)) {
            if (const auto* state = history_.Redo()) working_ = *state;
        } else if ((io.KeyCtrl && Pressed(ImGuiKey_S)) || Pressed(ImGuiKey_Enter) || Pressed(ImGuiKey_KeypadEnter)) {
            result = Result::Saved;
        } else if (Pressed(ImGuiKey_Escape)) {
            result = Result::Cancelled;
        } else if (!io.KeyCtrl && Pressed(ImGuiKey_V) && !selected_.empty()) {
            const bool show = std::ranges::any_of(selected_, [&](hl::Id id) { return hl::Hideable(id) && !working_[id].visible; });
            for (const auto id : selected_)
                if (hl::Hideable(id)) working_[id].visible = show;
            Commit();
        } else if (!io.KeyCtrl && Pressed(ImGuiKey_H)) {
            for (const auto id : selected_) editorHidden_[static_cast<std::size_t>(id)] = true;
        } else if (!io.KeyCtrl && Pressed(ImGuiKey_R) && !selected_.empty()) {
            for (const auto id : selected_) working_[id] = {};
            Commit();
        } else if (!io.KeyCtrl && Pressed(ImGuiKey_G)) {
            grid_ = !grid_;
        }
    }

    void Editor::DrawOverlay(const std::array<hl::Rect, parts::total>& boxes, float base) const {
        auto* list = fo4::Canvas();
        const auto& io = ImGui::GetIO();
        const ImU32 accent = fo76::theme::MenuInk() | IM_COL32_A_MASK;
        for (const auto& info : parts::Components()) {
            const auto& box = boxes[static_cast<std::size_t>(info.id)];
            if (box.Empty()) continue;
            const bool selected = Selected(info.id), hovered = info.id == hovered_ || info.id == listHovered_,
                       hidden = !working_[info.id].visible && hl::Hideable(info.id);
            const ImU32 color = selected ? accent : hovered ? IM_COL32(255, 255, 255, 200) : hidden ? IM_COL32(255, 90, 70, 110) : IM_COL32(255, 255, 255, 60);
            list->AddRect({box.x0 - 2, box.y0 - 2}, {box.x1 + 2, box.y1 + 2}, color, 0, 0, selected ? 2.0F : 1.0F);
            if (selected || hovered || hidden) {
                const float percent = working_[info.id].scale * 100;
                const auto name = Name(info.id);
                const auto label = hidden ? std::vformat(fusionhud::i18n::Text("$FusionHUD_LayoutHiddenLabel", "{} (hidden)  {:.0f}%"), std::make_format_args(name, percent))
                                          : std::format("{}  {:.0f}%", name, percent);
                const float size = std::max(13.0F, 15.0F * base);
                list->AddText(modern::theme::CurrentFonts().bold, size, {box.x0, box.y0 - size - 4}, color, label.c_str());
            }
        }
        if (guideX_ >= 0) list->AddLine({guideX_, 0}, {guideX_, io.DisplaySize.y}, IM_COL32(80, 220, 255, 200));
        if (guideY_ >= 0) list->AddLine({0, guideY_}, {io.DisplaySize.x, guideY_}, IM_COL32(80, 220, 255, 200));
    }

    void Editor::Pick(hl::Id id, bool add) {
        if (!add) selected_ = {id};
        else if (Selected(id)) std::erase(selected_, id);
        else selected_.push_back(id);
    }

    void Editor::DrawPanel(Result& result, float base, const std::array<hl::Rect, parts::total>& defaults) {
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
        if (std::ranges::contains(editorHidden_, true)) {
            ImGui::SameLine();
            if (w::Button(fusionhud::i18n::Text("$FusionHUD_LayoutShowAll", "Show all").c_str())) editorHidden_ = {};
        }
        if (!status_.empty()) w::Callout(status_, w::Tone::Error);

        {
            w::FontScope bold(theme::CurrentFonts().bold, theme::BodySize);
            const auto label = std::format("{}  {}##presets", presetsOpen_ ? icon::Down : icon::Right, fusionhud::i18n::Text("$FusionHUD_Presets", "Presets"));
            if (ImGui::Selectable(label.c_str(), false)) presetsOpen_ = !presetsOpen_;
        }
        if (presetsOpen_) {
            if (w::Button(fusionhud::i18n::Text("$Default", "Default").c_str())) {
                working_ = {};
                Commit();
            }
            ImGui::SameLine();
            if (w::Button(fusionhud::i18n::Text("$FusionHUD_Minimal", "Minimal").c_str())) {
                working_ = {};
                working_.builtin = hl::Minimal();
                Commit();
            }
            std::string remove;
            for (const auto& name : presets_) {
                ImGui::PushID(name.c_str());
                if (w::Button(name.c_str())) {
                    working_ = parts::Read(hl::Load(fo4hud::layout::File()), family_, name);
                    Commit();
                }
                ImGui::SameLine(0, theme::Px(2));
                if (w::Icon("delete", icon::Trash, fusionhud::i18n::Text("$FusionHUD_DeletePreset", "Delete preset").c_str())) remove = name;
                ImGui::PopID();
            }
            if (!remove.empty()) {
                hl::Update(fo4hud::layout::File(), [&](hl::cfg::Document& document) { hl::RemovePreset(document, remove); });
                LoadPresets();
            }
            const auto name = hl::PresetName(presetName_);
            const float saveWidth = theme::Px(120);
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - saveWidth - ImGui::GetStyle().ItemSpacing.x);
            ImGui::InputTextWithHint("##preset", fusionhud::i18n::Text("$FusionHUD_PresetName", "Preset name").c_str(), presetName_, sizeof(presetName_));
            ImGui::SameLine();
            if (w::Button(fusionhud::i18n::Text("$FusionHUD_SavePreset", "Save preset").c_str(), !name.empty(), {saveWidth, 0})) {
                const auto family = family_;
                const auto layout = working_;
                if (hl::Update(fo4hud::layout::File(), [&](hl::cfg::Document& document) { parts::Write(document, family, layout, name); })) {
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
        DrawList(fusionhud::layouteditor::Rows(defaults, fo4::kFo76Stage.w, fo4::kFo76Stage.h, parts::Components()));
        ImGui::PopStyleVar(2);
        ImGui::EndChild();
        ImGui::Separator();
        DrawSelection();

        w::Muted(fusionhud::i18n::Text("$FusionHUD_LayoutHelpSelect", "Click select, Ctrl+click add, drag move"));
        ImGui::SameLine();
        const auto keys = std::format("{}\n{}\n{}\n{}", fusionhud::i18n::Text("$FusionHUD_LayoutHelpKeys", "Wheel scale  V hide  R reset  G grid"),
                                      fusionhud::i18n::Text("$FusionHUD_LayoutHelpHideWhileEditing", "H hide while editing, to reach what's under it"),
                                      fusionhud::i18n::Text("$FusionHUD_LayoutHelpModifiers", "Alt no snap while held  Shift one axis"),
                                      fusionhud::i18n::Text("$FusionHUD_LayoutHelpShortcuts", "Ctrl+Z / Y undo, redo  Enter save  Esc cancel"));
        w::Icon("keys", icon::Info, keys.c_str());
        ImGui::End();
        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar();
    }

    void Editor::DrawList(const std::vector<fusionhud::layouteditor::Row>& rows) {
        namespace theme = modern::theme;
        namespace w = modern::w;
        namespace icon = modern::icon;
        namespace le = fusionhud::layouteditor;
        const auto& io = ImGui::GetIO();
        // A piece picked on the screen opens its area and comes into view (once it has drawn: a style may skip a frame).
        auto scrollTo = hl::Id::None;
        if (const auto row = std::ranges::find(rows, reveal_, &le::Row::id); row != rows.end()) {
            areaOpen_[static_cast<std::size_t>(row->area)] = true;
            scrollTo = std::exchange(reveal_, hl::Id::None);
        }
        listHovered_ = hl::Id::None;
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
            const auto in = [&](const le::Row& row) { return row.area == area && hl::Hideable(row.id); };
            if (std::ranges::any_of(rows, in)) {
                const bool anyShown = std::ranges::any_of(rows, [&](const le::Row& row) { return in(row) && working_[row.id].visible; });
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
                    auto& t = working_[row.id];
                    const bool hideable = hl::Hideable(row.id), hidden = hideable && !t.visible;
                    ImGui::PushID(static_cast<int>(row.id));
                    if (w::Icon("eye", hidden ? icon::EyeSlash : icon::Eye, hideable ? showHide.c_str() : alwaysShown.c_str(), !hidden, hideable)) {
                        t.visible = !t.visible;
                        Commit();
                    }
                    ImGui::SameLine();
                    if (hidden) ImGui::PushStyleColor(ImGuiCol_Text, theme::Muted);
                    if (ImGui::Selectable(Name(row.id).c_str(), Selected(row.id), ImGuiSelectableFlags_AllowOverlap, {ImGui::GetContentRegionAvail().x, 0}))
                        Pick(row.id, io.KeyCtrl);
                    if (hidden) ImGui::PopStyleColor();
                    if (ImGui::IsItemHovered()) listHovered_ = row.id;
                    if (scrollTo == row.id) ImGui::SetScrollHereY(0.5F);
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
        const auto first = selected_.front();
        const auto count = selected_.size();
        const auto title = single ? Name(first) : std::vformat(fusionhud::i18n::Text("$FusionHUD_LayoutSelectedCount", "{} selected"),
                                                               std::make_format_args(count));
        w::Heading(title);
        const auto reset = fusionhud::i18n::Text("$FusionHUD_Reset", "Reset");
        const bool changed = std::ranges::any_of(selected_, [&](hl::Id id) { return working_[id] != hl::Transform{}; });
        ImGui::SameLine(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(reset.c_str()).x -
                        2 * ImGui::GetStyle().FramePadding.x);
        if (w::Button(reset.c_str(), changed)) {
            for (const auto id : selected_) working_[id] = {};
            Commit();
        }
        // World markers ride their world point: shown or hidden, never moved or scaled.
        if (std::ranges::all_of(selected_, [](hl::Id id) { return static_cast<std::size_t>(id) < hl::kCount && hl::InfoOf(id).group == hl::Group::World; })) {
            w::Muted(fusionhud::i18n::Text("$FusionHUD_LayoutWorldOnly", "Follows its place in the world: show or hide only"));
            return;
        }
        if (single) {
            auto& t = working_[first];
            const float field = (ImGui::GetContentRegionAvail().x - 2 * ImGui::GetStyle().ItemSpacing.x) / 3;
            ImGui::SetNextItemWidth(field);
            ImGui::DragFloat("##x", &t.x, 1, -960, 960, "X %.0f");
            if (ImGui::IsItemDeactivatedAfterEdit()) Commit();
            ImGui::SameLine();
            ImGui::SetNextItemWidth(field);
            ImGui::DragFloat("##y", &t.y, 1, -540, 540, "Y %.0f");
            if (ImGui::IsItemDeactivatedAfterEdit()) Commit();
            ImGui::SameLine();
            ImGui::SetNextItemWidth(field);
            float percent = t.scale * 100;
            if (ImGui::DragFloat("##scale", &percent, 1, hl::kMinScale * 100, hl::kMaxScale * 100, "%.0f%%", ImGuiSliderFlags_AlwaysClamp))
                t.scale = percent / 100;
            if (ImGui::IsItemDeactivatedAfterEdit()) Commit();
        }
        constexpr std::array<const char*, 4> kScales{"75%", "100%", "125%", "150%"};
        const auto scale = working_[first].scale;
        const bool same = std::ranges::all_of(selected_, [&](hl::Id id) { return working_[id].scale == scale; });
        const auto current = std::ranges::find_if(kScales, [&](const char* s) { return same && std::format("{:.0f}%", scale * 100) == s; });
        if (const int picked = w::Segmented("##scales", kScales, current == kScales.end() ? -1 : static_cast<int>(current - kScales.begin()));
            picked >= 0) {
            for (const auto id : selected_) working_[id].scale = 0.75F + 0.25F * static_cast<float>(picked);
            Commit();
        }
        if (w::Button(fusionhud::i18n::Text("$FusionHUD_LayoutHideWhileEditing", "Hide while editing (not saved)").c_str()))
            for (const auto id : selected_) editorHidden_[static_cast<std::size_t>(id)] = true;
    }
}
