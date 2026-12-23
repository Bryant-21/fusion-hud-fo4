#include "styles/common/Looks.h"
#include "styles/common/LooksLayout.h"
#include "styles/common/MenuParts.h"
#include "fusionui/FusionUI.h"
#include "fusionui/screens/ColorPicker.h"
#include "hud/Keybinds.h"
#include "hud/UiText.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <optional>
#include <utility>

namespace fusionhud::looks {
    namespace {
        using namespace menuparts;
        namespace L = layout;
        namespace keybinds = fusionhud::keybinds;

        std::string Tr(std::string_view key, std::string_view english) { return fusionhud::i18n::Text(key, english); }

        std::string TabName(Tab tab) {
            switch (tab) {
            case Tab::Presets: return Tr("$FusionHUD_LooksPresets", "Presets");
            case Tab::Face: return Tr("$FusionHUD_LooksFace", "Face");
            case Tab::Hair: return Tr("$FusionHUD_LooksHair", "Hair");
            case Tab::Body: return Tr("$FusionHUD_LooksBody", "Body");
            case Tab::Extras: return Tr("$FusionHUD_LooksExtras", "Extras");
            }
            return {};
        }

        std::string SectionName(const L::Section& section) { return section.text.empty() ? Tr(section.key, section.english) : section.text; }

        std::string PartName(int bit) {
            static constexpr std::pair<std::string_view, std::string_view> kNames[L::kPartCount]{
                {"$FusionHUD_LooksPartPreset", "Character preset"}, {"$FusionHUD_LooksHair", "Hair"},
                {"$FusionHUD_LooksBeard", "Beard"},                 {"$FusionHUD_LooksEyes", "Eyes"},
                {"$FusionHUD_LooksHairColor", "Hair color"},        {"$FusionHUD_LooksSkinTone", "Skin tone"},
                {"$FusionHUD_LooksPartMorphs", "Face presets"},     {"$FusionHUD_LooksPartCustom", "Face parts"},
                {"$FusionHUD_LooksPartSculpt", "Sculpt"},           {"$FusionHUD_LooksExtras", "Extras"},
                {"$FusionHUD_LooksWeight", "Weight"},
            };
            return Tr(kNames[bit].first, kNames[bit].second);
        }

        std::string AxisName(const Axis& axis) {
            if (axis.slider) return Tr("$FusionHUD_LooksShape", "Shape");
            switch (axis.button) {
            case 0: return Tr("$FusionHUD_LooksMoveX", "Move sideways");
            case 1: return Tr("$FusionHUD_LooksMoveY", "Move up / down");
            case 2: return Tr("$FusionHUD_LooksDepth", "Depth");
            case 3: return Tr("$FusionHUD_LooksRotate", "Rotate");
            case 6: return Tr("$FusionHUD_LooksScale", "Scale");
            default: return Tr("$FusionHUD_LooksAxis", "Axis");
            }
        }

        std::string SliderName(int slider, bool female) {
            static constexpr std::pair<std::string_view, std::string_view> kNames[body::kSliders]{
                {"$FusionHUD_LooksShapeHead", "Head"},
                {"$FusionHUD_LooksShapeUpperTorso", "Upper torso"},
                {"$FusionHUD_LooksShapeArms", "Arms"},
                {"$FusionHUD_LooksShapeLowerTorso", "Lower torso"},
                {"$FusionHUD_LooksShapeLegs", "Legs"},
                {"$FusionHUD_LooksShapeBreasts", "Breasts"},
                {"$FusionHUD_LooksShapeWaist", "Waist"},
                {"$FusionHUD_LooksShapeBelly", "Belly"},
                {"$FusionHUD_LooksShapeHips", "Hips"},
                {"$FusionHUD_LooksShapeButt", "Butt"},
                {"$FusionHUD_LooksShapeThighs", "Thighs"},
                {"$FusionHUD_LooksShapeCalves", "Calves"},
                {"$FusionHUD_LooksShapeUpperArms", "Upper arms"},
                {"$FusionHUD_LooksShapeForearms", "Forearms"},
                {"$FusionHUD_LooksShapeNeck", "Neck"},
            };
            if (slider == static_cast<int>(body::kRegions) && !female) return Tr("$FusionHUD_LooksShapeChest", "Chest");
            return Tr(kNames[slider].first, kNames[slider].second);
        }

        bool Pressed(std::initializer_list<ImGuiKey> keys) {
            return std::ranges::any_of(keys, [](ImGuiKey key) { return ImGui::IsKeyPressed(key, false); });
        }

        ImVec2 Mouse() {
            const auto origin = At(0, 0), unit = At(1, 1);
            const auto& pos = ImGui::GetIO().MousePos;
            return {(pos.x - origin.x) / (unit.x - origin.x), (pos.y - origin.y) / (unit.y - origin.y)};
        }

        float Analog(ImGuiKey negative, ImGuiKey positive) {
            return ImGui::GetKeyData(positive)->AnalogValue - ImGui::GetKeyData(negative)->AnalogValue;
        }

        bool Field(const char* id, Rect r, std::string& text, const std::string& hint, ImU32 ink, bool& focus) {
            Box(r.x, r.y, r.width, r.height, fusionui::modern::theme::SchemeFill(IM_COL32(0, 0, 0, 120)));
            kit::Canvas()->AddRect(At(r.x, r.y), At(r.x + r.width, r.y + r.height), Fade(ink, 0.7F), 0, 0, Px(1));
            char buffer[128]{};
            text.copy(buffer, sizeof(buffer) - 1);
            ImGui::PushID(id);
            ImGui::PushFont(Font(false), Px(15));
            ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 0));
            ImGui::PushStyleColor(ImGuiCol_Text, ink);
            ImGui::PushStyleColor(ImGuiCol_TextDisabled, Fade(ink, 0.45F));
            ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0F);
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {Px(6), std::max(0.0F, (Px(r.height) - ImGui::GetFontSize()) / 2)});
            ImGui::SetCursorScreenPos(At(r.x, r.y));
            ImGui::SetNextItemWidth(Px(r.width));
            if (std::exchange(focus, false)) ImGui::SetKeyboardFocusHere();
            const bool enter = ImGui::InputTextWithHint("##field", hint.c_str(), buffer, sizeof(buffer), ImGuiInputTextFlags_EnterReturnsTrue);
            if (ImGui::IsItemEdited() || enter) text = buffer;
            ImGui::PopStyleVar(2);
            ImGui::PopStyleColor(3);
            ImGui::PopFont();
            ImGui::PopID();
            return enter;
        }

        bool Button(Rect r, const std::string& label, ImU32 ink, bool enabled = true) {
            const bool hover = enabled && Hover(r);
            frames::Panel(r.x, r.y, r.width, r.height, Fade(ink, enabled ? 1.0F : 0.4F));
            if (hover) Highlight(r, Fade(ink, 0.5F));
            Text(r.x + r.width / 2, TextTop(r.y, r.height, 15), 15, Caption(label), Fade(hover ? OnHighlight(ink) : ink, enabled ? 1.0F : 0.4F),
                 Align::Center, true, r.width - 8);
            return hover && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
        }

        std::optional<float> Slider(Rect r, float value, float lo, float hi, ImU32 ink, int id, int& dragging) {
            const float fill = (std::clamp(value, lo, hi) - lo) / (hi - lo);
            const float barY = r.y + r.height / 2 - 3;
            frames::Bar(r.x, barY, r.width, 6, fill, ink);
            if (lo < 0) Line(r.x + r.width / 2, barY - 3, r.x + r.width / 2, barY + 9, Fade(ink, 0.8F));
            Box(r.x + fill * r.width - 2, barY - 4, 4, 14, ink);
            if (Click(r)) dragging = id;
            if (dragging != id || !ImGui::IsMouseDown(ImGuiMouseButton_Left)) return std::nullopt;
            const float t = std::clamp((Mouse().x - r.x) / r.width, 0.0F, 1.0F);
            const float next = lo + t * (hi - lo);
            return std::abs(next - value) > 1e-4F ? std::optional(next) : std::nullopt;
        }

        std::optional<std::uint32_t> PaletteStrip(Rect r, const Extra& extra, ImU32 ink) {
            const int count = static_cast<int>(extra.palette.size());
            const float w = r.width / static_cast<float>(count);
            for (int i = 0; i < count; ++i) {
                const auto color = extra.palette[static_cast<std::size_t>(i)];
                const float x = r.x + w * static_cast<float>(i);
                Box(x + 1, r.y, w - 2, r.height, color >> 24 ? color : Fade(ink, 0.25F));
                if (static_cast<std::uint32_t>(i) == extra.color) kit::Canvas()->AddRect(At(x, r.y - 1), At(x + w, r.y + r.height + 1), ink, 0, 0, Px(1.5F));
            }
            if (!Click(r)) return std::nullopt;
            return static_cast<std::uint32_t>(std::clamp(static_cast<int>((Mouse().x - r.x) / w), 0, count - 1));
        }

        std::uint32_t StepColor(const Extra& extra, int step) {
            const int count = std::max(1, extra.colorCount);
            return static_cast<std::uint32_t>(((static_cast<int>(extra.color) + step) % count + count) % count);
        }

        void Arrow(float x, float y, bool up, ImU32 ink) {
            const float s = up ? -1.0F : 1.0F;
            kit::Canvas()->AddTriangleFilled(At(x, y + 4), At(x + 12, y + 4), At(x + 6, y + 4 + s * 7), ink);
        }

        constexpr float kPanelX = 32, kPanelY = frames::kScreenBoxTop, kPanelW = 350, kPanelH = 598;
        constexpr float kContentX = kPanelX + 12, kContentW = kPanelW - 24;
    }

    std::vector<Action> Menu(const View& view, Page& page) {
        std::vector<Action> out;
        const auto family = FamilyNow();
        Anchor(Edge::Left);
        const auto ink = fusionui::fo76::theme::MenuInk();
        const auto& io = ImGui::GetIO();
        const bool live = view.enableControls;
        const bool typing = io.WantTextInput;
        auto nav = live && !typing ? kit::ReadNav() : fusionui::fo4::Nav{};
        const bool keys = live && !typing;
        const bool prevTab = keys && keybinds::ImPressed("looksPrevTabKey"), nextTab = keys && keybinds::ImPressed("looksNextTabKey");
        nav.accept = nav.accept && !prevTab && !nextTab;  // the activate key (E) is the next tab here
        // Esc and Tab always back out on the keyboard; the controller's button is only the binding, so a pad whose B never
        // arrives (a remapped controller) can be given another.
        nav.cancel = keys && (keybinds::ImPressed("looksBackKey") || Pressed({ImGuiKey_Escape, ImGuiKey_Tab}));
        const bool pad = fusionui::ActiveDevice() == fusionui::Device::Gamepad;
        const bool padPrompts = fusionui::common::ActiveDevice() == FUSIONUI_DEVICE_GAMEPAD;
        constexpr float panelH = kPanelH;
        const float bodyBottom = kPanelY + panelH - 30;
        const float pitch = family == Family::Skyrim ? 24.0F : 22.0F, font = family == Family::Skyrim ? 16.0F : 15.0F;

        const Tab tab = L::ShownTab(view.editMode, view.tab, view.fixedHead);
        const auto tabs = L::TabsFor(view.editMode, view.fixedHead);
        const auto sections = L::Sections(view, tab);
        int& sec = page.section[static_cast<std::size_t>(tab)];
        sec = std::clamp(sec, 0, std::max(0, static_cast<int>(sections.size()) - 1));
        const auto setSection = [&](int index) {
            if (index == sec) return;
            sec = index;
            page.row = page.first = 0;
            page.filter.clear();
            page.askedRegion = kNoRegion;
            page.deleteAsked = -1;
            page.color.index = page.adjusting = -1;
        };
        if (view.selectedRegion != page.seenRegion) {
            page.seenRegion = view.selectedRegion;
            if (const int at = L::SectionOfRegion(sections, view.selectedRegion); at >= 0 && view.selectedRegion != page.askedRegion) setSection(at);
        }
        const L::Section* section = sections.empty() ? nullptr : &sections[static_cast<std::size_t>(sec)];
        if (section && section->kind == L::SectionKind::Region && live && view.selectedRegion != section->region && page.askedRegion != section->region)
            out.push_back(action::SelectRegion{section->region}), page.askedRegion = section->region;
        const auto rows = section ? L::Rows(view, *section, page.filter, page.adjusting) : std::vector<L::Row>{};
        page.row = std::clamp(page.row, 0, std::max(0, static_cast<int>(rows.size()) - 1));
        const Region* region = section && section->kind == L::SectionKind::Region ? L::FindRegion(view, section->region) : nullptr;
        if (region && view.selectedRegion != region->id) region = nullptr;

        const auto setTab = [&](Tab next) {
            if (next != tab) out.push_back(action::SetTab{next});
            page.inRows = false;
            page.discardAsked = false;
        };
        const bool skinTone = section && section->kind == L::SectionKind::Feature;
        const bool overlays = section && section->kind == L::SectionKind::Overlays;
        const auto overlayOf = [&](const L::Row& row) -> const OverlayEntry& { return view.overlays[static_cast<std::size_t>(row.index)]; };
        const auto tintOf = [&](int index) {
            if (overlays) return L::OverlayColor(view.overlays[static_cast<std::size_t>(index)].placed);
            return skinTone ? view.skinTint : view.extras[static_cast<std::size_t>(section->group)].entries[static_cast<std::size_t>(index)].tint;
        };
        const auto setColor = [&](const L::Row& row, std::uint32_t color) {
            if (overlays) out.push_back(action::SetOverlay{overlayOf(row).placed, L::Colored(overlayOf(row).placed, color)});
            else out.push_back(action::SetCustomColor{skinTone ? action::kSkinTone : section->group, row.index, color});
        };
        const auto picked = std::ranges::find_if(rows, [&](const L::Row& row) { return row.kind == L::RowKind::CustomColor && row.index == page.color.index; });
        const bool picking = page.inRows && picked != rows.end();
        if (picking) L::Sync(page.color, tintOf(picked->index));
        else page.color.index = -1;
        const auto colorTitle = [&] {
            if (overlays) return overlayOf(*picked).text;
            return skinTone ? SectionName(*section) : view.extras[static_cast<std::size_t>(section->group)].entries[static_cast<std::size_t>(picked->index)].name;
        };
        const auto swatches = [&] {
            std::vector<std::uint32_t> colors;
            const auto add = [&](std::uint32_t color) {
                if (color >> 24 && std::ranges::find(colors, color & 0xFFFFFF) == colors.end()) colors.push_back(color & 0xFFFFFF);
            };
            if (overlays) {
                for (const auto& overlay : view.overlays)
                    if (overlay.applied && overlay.tintable) add(L::OverlayColor(overlay.placed) | 0xFF000000);
            } else if (skinTone) {
                for (const auto& tone : view.skinTone.entries) add(tone.color);
            } else {
                for (const auto color : view.extras[static_cast<std::size_t>(section->group)].entries[static_cast<std::size_t>(picked->index)].palette) add(color);
            }
            return colors;
        };
        const auto setShape = [&](std::size_t slider, float value) {
            value = body::ClampSlider(slider, value);
            if (value != (*view.shape)[slider]) out.push_back(action::SetShape{slider, value});
        };
        const auto setMorph = [&](int index, float value) {
            const auto& morph = view.morphs[static_cast<std::size_t>(index)];
            // A preset's or a script's can lie outside the slider.
            value = std::clamp(value, morph.low, morph.high);
            if (value != morph.value) out.push_back(action::SetMorph{index, value});
        };
        const auto setOverlay = [&](const L::Row& row, float value) {
            auto placed = L::Adjusted(overlayOf(row).placed, row.kind, value);
            if (placed != overlayOf(row).placed) out.push_back(action::SetOverlay{overlayOf(row).placed, std::move(placed)});
        };
        const auto choices = [&]() -> const Choices& {
            return section->kind == L::SectionKind::Region ? view.regionPresets : *L::FeatureChoices(view, section->feature);
        };
        const auto feature = [&] { return section->kind == L::SectionKind::Region ? Feature::Morphs : section->feature; };
        const auto activate = [&](const L::Row& row) {
            switch (row.kind) {
            case L::RowKind::Entry: out.push_back(action::Choose{feature(), row.index}); break;
            case L::RowKind::CharacterPreset: out.push_back(action::SelectCharacterPreset{row.index}); break;
            case L::RowKind::SaveNew: page.focusPresetName = true; break;
            case L::RowKind::Saved: out.push_back(action::LoadPreset{view.savedPresets[static_cast<std::size_t>(row.index)]}); break;
            case L::RowKind::LooksMenuPreset: out.push_back(action::LoadPreset{view.looksMenuPresets[static_cast<std::size_t>(row.index)]}); break;
            case L::RowKind::Part: page.parts ^= 1u << row.index; break;
            case L::RowKind::RandomizeGo:
            case L::RowKind::RandomizeWild:
                if (page.parts) out.push_back(action::Randomize{page.parts, row.kind == L::RowKind::RandomizeWild});
                break;
            case L::RowKind::ClearExtras: out.push_back(action::ClearExtras{}); break;
            case L::RowKind::Extra: {
                const auto& extra = view.extras[static_cast<std::size_t>(section->group)].entries[static_cast<std::size_t>(row.index)];
                out.push_back(action::SetExtra{section->group, row.index, extra.intensity > 0 ? 0.0F : 1.0F});
                break;
            }
            case L::RowKind::Axis: {
                const auto& axis = region->axes[static_cast<std::size_t>(row.index)];
                out.push_back(action::Sculpting{true});
                out.push_back(action::SculptAxis{region->id, axis.axis, axis.slider, 0.0F});
                out.push_back(action::Sculpting{false});
                break;
            }
            case L::RowKind::Intensity: out.push_back(action::SetIntensity{1.0F}); break;
            case L::RowKind::CustomColor: page.color = L::OpenColor(row.index, tintOf(row.index)); break;
            case L::RowKind::Adjust: page.adjusting = page.adjusting == row.index ? -1 : row.index; break;
            case L::RowKind::Opacity: break;
            case L::RowKind::MoveX:
            case L::RowKind::MoveY: setOverlay(row, 0); break;
            case L::RowKind::Width:
            case L::RowKind::Height: setOverlay(row, 1); break;
            case L::RowKind::Raise:
            case L::RowKind::Lower: out.push_back(action::OrderOverlay{overlayOf(row).placed.id, row.kind == L::RowKind::Raise ? 1 : -1}); break;
            case L::RowKind::ResetOverlay: out.push_back(action::ResetOverlay{overlayOf(row).placed.id}); break;
            case L::RowKind::BodySlider: out.push_back(action::SetShape{static_cast<std::size_t>(row.index), 0.0F}); break;
            case L::RowKind::ResetShape: out.push_back(action::ResetShape{}); break;
            case L::RowKind::Morph: out.push_back(action::SetMorph{row.index, 0.0F}); break;
            case L::RowKind::ResetMorphs: out.push_back(action::ResetMorphs{section->group}); break;
            case L::RowKind::Overlay: out.push_back(action::ToggleOverlay{row.index}); break;
            }
        };
        const auto adjust = [&](const L::Row& row, float step) {
            if (row.kind == L::RowKind::Axis) {
                const auto& axis = region->axes[static_cast<std::size_t>(row.index)];
                out.push_back(action::Sculpting{true});
                out.push_back(action::SculptAxis{region->id, axis.axis, axis.slider, std::clamp(axis.value + step, -1.0F, 1.0F)});
                out.push_back(action::Sculpting{false});
            } else if (row.kind == L::RowKind::Intensity) {
                out.push_back(action::SetIntensity{std::clamp(region->presetIntensity + step, 0.01F, 1.0F)});
            } else if (row.kind == L::RowKind::Extra) {
                const auto& extra = view.extras[static_cast<std::size_t>(section->group)].entries[static_cast<std::size_t>(row.index)];
                out.push_back(action::SetExtra{section->group, row.index, std::clamp(extra.intensity + step, 0.0F, 1.0F)});
            } else if (L::OverlaySlider(row.kind)) {
                // Placing a tattoo takes smaller steps.
                setOverlay(row, L::OverlayValue(overlayOf(row).placed, row.kind) + step * (row.kind == L::RowKind::Opacity ? 1.0F : 0.2F));
            } else if (row.kind == L::RowKind::BodySlider) {
                const auto slider = static_cast<std::size_t>(row.index);
                setShape(slider, (*view.shape)[slider] + step);
            } else if (row.kind == L::RowKind::Morph) {
                const auto& morph = view.morphs[static_cast<std::size_t>(row.index)];
                setMorph(row.index, morph.value + (step < 0 ? -morph.step : morph.step));
            }
        };

        const bool canChangeSex = view.canChangeSex && view.editMode == EditMode::Chargen;
        const auto sexLabel = view.spouseSwap ? Tr("$FusionHUD_LooksSwapActor", "Switch person") : Tr("$FusionHUD_LooksChangeSex", "Change sex");
        const auto title = view.wantsName                ? Tr("$FusionHUD_LooksTitle", "Appearance")
                           : !view.name.empty() ? view.name
                           : !view.race.empty() ? view.race
                                                : Tr("$FusionHUD_LooksTitle", "Appearance");
        // Under the panel: its corner shade would darken the colors to pick from.
        frames::MenuPlate(Caption(Tr("$FusionHUD_LooksTitle", "Appearance")));
        const Rect panel{kPanelX, kPanelY, kPanelW, panelH};
        const float contentTop = frames::TitledPanel(panel.x, panel.y, panel.width, panel.height, title, ink, true);
        const bool overUi = Hover(panel) || Mouse().y > 664;

        const bool headerRow = view.wantsName || canChangeSex;
        const float headerY = contentTop + 2;
        const float nameW = canChangeSex ? kPanelW - 170 : kPanelW - 24;
        if (!page.nameSeeded) page.name = view.name, page.nameSeeded = true;
        if (view.wantsName && Field("looks-name", {kPanelX + 12, headerY, nameW, 26}, page.name, Tr("$FusionHUD_LooksName", "Name"), ink, page.focusName) &&
            !page.name.empty())
            out.push_back(action::CommitName{page.name});
        if (canChangeSex && (Button({kPanelX + kPanelW - 152, headerY, 140, 26}, sexLabel, ink, live) ||
                             (keys && (keybinds::PadPressed("looksChangeSexKey") || (!io.KeyCtrl && keybinds::KeyPressed("looksChangeSexKey"))))))
            out.push_back(action::ChangeSex{});

        const float tabY = contentTop + 4 + (headerRow ? 34.0F : 0.0F), tabX = kPanelX + 34, tabW = (kPanelW - 68) / static_cast<float>(tabs.size());
        const float bodyTop = tabY + 40;
        for (std::size_t i = 0; i < tabs.size(); ++i) {
            const Rect r{tabX + tabW * static_cast<float>(i) + 2, tabY, tabW - 4, 28};
            const bool current = tabs[i] == tab;
            if (current) Highlight(r, ink);
            else if (Hover(r)) Highlight(r, Fade(ink, 0.3F));
            Text(r.x + r.width / 2, TextTop(r.y, r.height, 14), 14, Caption(TabName(tabs[i])), current ? OnHighlight(ink) : Fade(ink, 0.8F), Align::Center, true, r.width - 6);
            if (live && Click(r)) setTab(tabs[i]);
        }
        if (tabs.size() > 1) {
            const auto tabKey = [&](const char* id, float x) {
                if (const auto button = keybinds::Pad(id); padPrompts && button != keybinds::kNoPad)
                    fusionui::common::PadGlyph(kit::Canvas(), At(x, tabY + 14), Px(9), button, ink);
                else if (!padPrompts)
                    Text(x, TextTop(tabY, 28, 14, false), 14, keybinds::KeyName(id), Fade(ink, 0.7F), Align::Center, false);
            };
            tabKey("looksPrevTabKey", kPanelX + 17);
            tabKey("looksNextTabKey", kPanelX + kPanelW - 17);
            if (prevTab || (keys && Pressed({ImGuiKey_PageUp}))) setTab(L::CycleTab(view.editMode, tab, -1, view.fixedHead));
            if (nextTab || (keys && Pressed({ImGuiKey_PageDown}))) setTab(L::CycleTab(view.editMode, tab, 1, view.fixedHead));
            for (std::size_t i = 0; keys && i < tabs.size(); ++i)
                if (Pressed({static_cast<ImGuiKey>(ImGuiKey_1 + i)})) setTab(tabs[i]);
        }
        Line(kPanelX + 12, bodyTop - 8, kPanelX + kPanelW - 12, bodyTop - 8, Fade(ink, 0.4F));

        const auto openSection = [&](int index) {
            setSection(index);
            if (sections[static_cast<std::size_t>(index)].kind == L::SectionKind::Clothes) out.push_back(action::ToggleClothes{});
            else page.inRows = true, page.row = 0;
        };
        bool openedNow = false;  // the opening click also lands on the back title drawn at the same spot this frame
        if (!page.inRows) {
            const int count = static_cast<int>(sections.size());
            const int visible = static_cast<int>((bodyBottom - bodyTop) / 26);
            const Rect list{kContentX, bodyTop, kContentW, (bodyBottom - bodyTop)};
            if (Hover(list) && io.MouseWheel != 0) page.sectionFirst -= static_cast<int>(io.MouseWheel) * 3;
            page.sectionFirst = L::Follow(page.sectionFirst, Hover(list) ? -1 : sec, count, visible);
            for (int i = page.sectionFirst; i < count && i < page.sectionFirst + visible; ++i) {
                const Rect r{list.x, list.y + static_cast<float>(i - page.sectionFirst) * 26, list.width, 24};
                const bool current = i == sec;
                if (current) Highlight(r, page.inRows ? Fade(ink, 0.45F) : ink);
                else if (Hover(r)) Highlight(r, Fade(ink, 0.25F));
                const auto color = current && !page.inRows ? OnHighlight(ink) : ink;
                Text(r.x + 8, TextTop(r.y, r.height, 16, current), 16, Caption(SectionName(sections[static_cast<std::size_t>(i)])), color, Align::Left, current, r.width - 14);
                if (live && Click(r)) openSection(i), openedNow = true;
            }
            if (page.sectionFirst > 0) Arrow(list.x + list.width / 2 - 6, list.y - 8, true, ink);
            if (page.sectionFirst + visible < count) Arrow(list.x + list.width / 2 - 6, bodyBottom - 4, false, ink);
        }

        float rowsTop = bodyTop;
        std::optional<std::pair<int, int>> previewTarget;
        if (section && page.inRows) {
            const Rect title{kContentX, rowsTop, kContentW, 24};
            if (Hover(title)) Highlight(title, Fade(ink, 0.25F));
            Text(kContentX + 4, rowsTop, 18, Caption("< " + (picking ? colorTitle() : SectionName(*section))), ink, Align::Left, true, kContentW - 8);
            if (live && !openedNow && Click(title)) (picking ? page.color.index = -1 : page.inRows = false);
            rowsTop += 26;
            if (!picking && L::Filterable(*section)) {
                const auto before = page.filter;
                const auto filterKey = padPrompts ? keybinds::PadText("looksFilterKey") : keybinds::KeyName("looksFilterKey");
                Field("looks-filter", {kContentX, rowsTop, kContentW, 24}, page.filter,
                      Tr("$FusionHUD_LooksFilter", "Filter") + (filterKey.empty() ? std::string{} : "  ( " + filterKey + " )"), ink, page.focusFilter);
                if (page.filter != before) page.row = page.first = 0;
                if (keys && (keybinds::ImPressed("looksFilterKey") || keybinds::KeyPressed("listSearchKey"))) page.focusFilter = true;
                rowsTop += 32;
            }
        }
        page.weightOpen = section && page.inRows && section->kind == L::SectionKind::Weight;
        if (picking) {
            rowsTop += 4;
            if (fusionui::screens::ColorPicker(page.color.picker, {kContentX, rowsTop, kContentW, bodyBottom - rowsTop}, swatches(), nav, live) && page.color.index >= 0)
                setColor(*picked, page.color.picker.Color());
        } else if (page.weightOpen) {
            const float size = std::min(kContentW - 40, 260.0F), ox = kContentX + (kContentW - size) / 2, oy = rowsTop + 30;
            const auto corner = [&](float u, float v) { return At(ox + u * size, oy + v * size); };
            constexpr float h = L::kTriangleHeight;
            kit::Canvas()->AddTriangleFilled(corner(0.5F, 0), corner(1, h), corner(0, h), Fade(ink, 0.12F));
            for (const auto [a, b] : {std::pair{ImVec2{0.5F, 0}, ImVec2{1, h}}, {{1, h}, {0, h}}, {{0, h}, {0.5F, 0}}})
                kit::Canvas()->AddLine(corner(a.x, a.y), corner(b.x, b.y), ink, Px(1.5F));
            const auto cornerLabel = [&](WeightPoint at, std::string_view key, std::string_view english) {
                Text(ox + at.x * size, at.y > 0 ? oy + size * at.y + 6 : oy - 22, 14, Caption(Tr(key, english)), ink, Align::Center);
            };
            cornerLabel(L::kThinCorner, "$FusionHUD_LooksThin", "Thin");
            cornerLabel(L::kMuscularCorner, "$FusionHUD_LooksMuscular", "Muscular");
            cornerLabel(L::kLargeCorner, "$FusionHUD_LooksLarge", "Large");
            const auto at = corner(view.weight.x, view.weight.y);
            kit::Canvas()->AddCircleFilled(at, Px(6), ink);
            kit::Canvas()->AddCircle(at, Px(10), Fade(ink, 0.6F), 0, Px(1));
            const Rect hit{ox, oy, size, size * h};
            if (live && Click(hit)) page.weightDrag = true, page.inRows = true;
            if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) page.weightDrag = false;
            if (page.weightDrag && (io.MouseDelta.x != 0 || io.MouseDelta.y != 0 || ImGui::IsMouseClicked(ImGuiMouseButton_Left))) {
                const auto m = Mouse();
                out.push_back(action::SetWeight{L::ClampToTriangle({(m.x - ox) / size, (m.y - oy) / size})});
            }
            // The hidden movie sits in BODY mode here, where the stock thumbstick handler moves the weight on the left stick.
            const bool stick = std::abs(Analog(ImGuiKey_GamepadLStickLeft, ImGuiKey_GamepadLStickRight)) > 0.1F ||
                               std::abs(Analog(ImGuiKey_GamepadLStickUp, ImGuiKey_GamepadLStickDown)) > 0.1F;
            if (page.inRows && !stick && (nav.dx != 0 || nav.dy != 0))
                out.push_back(action::SetWeight{L::ClampToTriangle({view.weight.x + 0.04F * nav.dx, view.weight.y + 0.04F * nav.dy})});
        } else if (section && page.inRows) {
            const int count = static_cast<int>(rows.size());
            const int visible = std::max(1, static_cast<int>((bodyBottom - rowsTop) / pitch));
            const Rect list{kContentX, rowsTop, kContentW, bodyBottom - rowsTop};
            if (Hover(list) && io.MouseWheel != 0) page.first -= static_cast<int>(io.MouseWheel) * 3;
            page.first = L::Follow(page.first, Hover(list) || !page.inRows ? -1 : page.row, count, visible);
            if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                if (std::exchange(page.sculpting, false)) out.push_back(action::Sculpting{false});
                page.dragging = -1;
            }
            std::optional<int> hoveredExtra;
            if (count == 0)
                Text(kContentX + 8, rowsTop + 4, font, Caption(section->kind == L::SectionKind::Region && !region ? Tr("$FusionHUD_LooksLoading", "Loading...")
                                                                                                                   : Tr("$FusionHUD_LooksNone", "Nothing to show")),
                     Fade(ink, 0.6F), Align::Left, false, kContentW - 16);
            kit::Canvas()->PushClipRect(At(list.x - 4, list.y), At(list.x + list.width + 4, list.y + list.height), true);
            for (int i = page.first; i < count && i < page.first + visible; ++i) {
                const auto& row = rows[static_cast<std::size_t>(i)];
                const Rect r{list.x, list.y + static_cast<float>(i - page.first) * pitch, list.width, pitch - 2};
                const bool cursor = page.inRows && i == page.row;
                const bool hover = Hover(r) && page.dragging < 0;
                const bool slider = L::Adjustable(row.kind);
                if (cursor) Highlight(r, slider ? Fade(ink, 0.45F) : ink);
                else if (hover) Highlight(r, Fade(ink, 0.25F));
                const auto color = cursor && !slider ? OnHighlight(ink) : ink;
                const float ty = TextTop(r.y, r.height, font, cursor);
                const auto label = [&](const std::string& text, float width, float alpha = 1.0F, float indent = 0.0F) {
                    Text(r.x + 8 + indent, ty, font, text, Fade(color, alpha), Align::Left, cursor, width);
                };
                const auto mark = [&](bool on) {
                    if (on) frames::Diamond(r.x + r.width - 12, r.y + r.height / 2, 4, color);
                };
                bool clickedRow = live && hover && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
                switch (row.kind) {
                case L::RowKind::Entry: {
                    const auto& options = choices();
                    const auto& entry = options.entries[static_cast<std::size_t>(row.index)];
                    float indent = 0;
                    if (entry.color >> 24) {
                        const float side = r.height - 8;
                        Box(r.x + 8, r.y + 4, side, side, entry.color);
                        indent = side + 6;
                    }
                    label(entry.text, r.width - 30 - indent, 1.0F, indent);
                    mark(entry.applied || row.index == options.selected);
                    break;
                }
                case L::RowKind::Overlay: {
                    const auto& overlay = view.overlays[static_cast<std::size_t>(row.index)];
                    label(overlay.text, r.width - 30);
                    mark(overlay.applied);
                    break;
                }
                case L::RowKind::CharacterPreset:
                    label(view.characterPresets[static_cast<std::size_t>(row.index)], r.width - 30);
                    mark(row.index == view.characterPreset);
                    break;
                case L::RowKind::SaveNew: {
                    const float buttonW = 70;
                    if (Field("looks-preset-name", {r.x + 4, r.y + 1, r.width - buttonW - 12, r.height - 2}, page.presetName,
                              Tr("$FusionHUD_LooksPresetName", "New look name"), ink, page.focusPresetName) &&
                        !page.presetName.empty())
                        out.push_back(action::SavePreset{page.presetName}), page.presetName.clear();
                    if (Button({r.x + r.width - buttonW - 4, r.y + 1, buttonW, r.height - 2}, Tr("$FusionHUD_LooksSave", "Save"), ink, !page.presetName.empty()) &&
                        live)
                        out.push_back(action::SavePreset{page.presetName}), page.presetName.clear();
                    clickedRow = false;
                    break;
                }
                case L::RowKind::Saved: {
                    const float buttonW = 70;
                    const bool asked = page.deleteAsked == row.index;
                    const auto& saved = view.savedPresets[static_cast<std::size_t>(row.index)];
                    label(saved.name, r.width - buttonW - 16);
                    const Rect del{r.x + r.width - buttonW - 4, r.y + 1, buttonW, r.height - 2};
                    const bool deleting = Button(del, asked ? Tr("$FusionHUD_LooksDeleteSure", "Sure?") : Tr("$FusionHUD_LooksDelete", "Delete"), ink, live) ||
                                          (cursor && keys && keybinds::ImPressed("looksDeletePresetKey"));
                    if (Hover(del)) clickedRow = false;
                    if (deleting && asked) out.push_back(action::DeletePreset{saved}), page.deleteAsked = -1;
                    else if (deleting) page.deleteAsked = row.index;
                    break;
                }
                case L::RowKind::LooksMenuPreset: label(view.looksMenuPresets[static_cast<std::size_t>(row.index)].name, r.width - 30); break;
                case L::RowKind::Part: {
                    const bool on = (page.parts >> row.index) & 1u;
                    const float bx = r.x + 8, by = r.y + (r.height - 12) / 2;
                    kit::Canvas()->AddRect(At(bx, by), At(bx + 12, by + 12), color, 0, 0, Px(1));
                    if (on) Box(bx + 3, by + 3, 6, 6, color);
                    Text(bx + 20, ty, font, PartName(row.index), color, Align::Left, cursor, r.width - 36);
                    break;
                }
                case L::RowKind::RandomizeGo:
                case L::RowKind::RandomizeWild:
                case L::RowKind::ResetShape:
                case L::RowKind::ResetMorphs:
                case L::RowKind::ClearExtras: {
                    const bool rolls = row.kind == L::RowKind::RandomizeGo || row.kind == L::RowKind::RandomizeWild;
                    const auto text = row.kind == L::RowKind::RandomizeGo     ? Tr("$FusionHUD_LooksRandomizeNow", "Randomize selected")
                                      : row.kind == L::RowKind::RandomizeWild ? Tr("$FusionHUD_LooksRandomizeWild", "Wild randomize")
                                      : row.kind == L::RowKind::ResetShape    ? Tr("$FusionHUD_LooksResetShape", "Reset body shape")
                                      : row.kind == L::RowKind::ResetMorphs   ? Tr("$FusionHUD_LooksResetMorphs", "Reset these sliders")
                                                                              : Tr("$FusionHUD_LooksClearExtras", "Clear all");
                    Text(r.x + r.width / 2, ty, font, Caption(text), Fade(color, rolls && !page.parts ? 0.4F : 1.0F),
                         Align::Center, true, r.width - 16);
                    break;
                }
                case L::RowKind::Axis: {
                    const auto& axis = region->axes[static_cast<std::size_t>(row.index)];
                    label(AxisName(axis), r.width * 0.42F);
                    const Rect s{r.x + r.width * 0.46F, r.y, r.width * 0.5F, r.height};
                    const bool was = page.dragging == i;
                    const auto value = Slider(s, axis.value, -1, 1, ink, i, page.dragging);
                    if (live && !was && page.dragging == i) out.push_back(action::Sculpting{true}), page.sculpting = true;
                    if (live && value) out.push_back(action::SculptAxis{region->id, axis.axis, axis.slider, *value});
                    clickedRow = false;
                    if (Hover(r) && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) page.row = i, page.inRows = true;
                    break;
                }
                case L::RowKind::Intensity: {
                    label(Tr("$FusionHUD_LooksIntensity", "Intensity"), r.width * 0.42F);
                    if (const auto value = Slider({r.x + r.width * 0.46F, r.y, r.width * 0.5F, r.height}, region->presetIntensity, 0.01F, 1, ink, i, page.dragging);
                        value && live)
                        out.push_back(action::SetIntensity{*value});
                    clickedRow = false;
                    break;
                }
                case L::RowKind::BodySlider: {
                    const auto slider = static_cast<std::size_t>(row.index);
                    label(SliderName(row.index, view.female), r.width * 0.42F);
                    if (const auto value = Slider({r.x + r.width * 0.46F, r.y, r.width * 0.5F, r.height}, (*view.shape)[slider], -1, 1, ink, i, page.dragging); value && live)
                        setShape(slider, *value);
                    if (clickedRow) page.row = i;
                    clickedRow = false;
                    break;
                }
                case L::RowKind::Morph: {
                    const auto& morph = view.morphs[static_cast<std::size_t>(row.index)];
                    label(morph.name, r.width * 0.42F);
                    if (const auto value = Slider({r.x + r.width * 0.46F, r.y, r.width * 0.5F, r.height}, std::clamp(morph.value, morph.low, morph.high), morph.low, morph.high, ink, i, page.dragging);
                        value && live)
                        setMorph(row.index, *value);
                    if (clickedRow) page.row = i;
                    clickedRow = false;
                    break;
                }
                case L::RowKind::Opacity:
                case L::RowKind::MoveX:
                case L::RowKind::MoveY:
                case L::RowKind::Width:
                case L::RowKind::Height: {
                    label(row.kind == L::RowKind::Opacity  ? Tr("$FusionHUD_LooksOpacity", "Opacity")
                          : row.kind == L::RowKind::MoveX  ? Tr("$FusionHUD_LooksMoveX", "Move sideways")
                          : row.kind == L::RowKind::MoveY  ? Tr("$FusionHUD_LooksMoveY", "Move up / down")
                          : row.kind == L::RowKind::Width  ? Tr("$FusionHUD_LooksOverlayWidth", "Width")
                                                           : Tr("$FusionHUD_LooksOverlayHeight", "Height"),
                          r.width * 0.42F, 1.0F, 16.0F);
                    const auto range = L::RangeOf(row.kind);
                    if (const auto value = Slider({r.x + r.width * 0.46F, r.y, r.width * 0.5F, r.height}, L::OverlayValue(overlayOf(row).placed, row.kind), range.low, range.high,
                                                  ink, i, page.dragging);
                        value && live)
                        setOverlay(row, *value);
                    if (clickedRow) page.row = i;
                    clickedRow = false;
                    break;
                }
                case L::RowKind::Raise:
                case L::RowKind::Lower:
                case L::RowKind::ResetOverlay:
                    label(row.kind == L::RowKind::Raise   ? Tr("$FusionHUD_LooksOverlayRaise", "Bring forward")
                          : row.kind == L::RowKind::Lower ? Tr("$FusionHUD_LooksOverlayLower", "Send back")
                                                          : Tr("$FusionHUD_Reset", "Reset"),
                          r.width - 30, 1.0F, 16.0F);
                    break;
                case L::RowKind::Adjust:
                    label(Tr("$FusionHUD_LooksOverlayAdjust", "Adjust"), r.width - 56, 1.0F, 16.0F);
                    Arrow(r.x + r.width - 20, r.y + r.height / 2 - 4, page.adjusting == row.index, color);
                    break;
                case L::RowKind::CustomColor: {
                    const float side = r.height - 8;
                    label(Tr("$FusionHUD_LooksCustomColor", "Custom color"), r.width - 56, 1.0F, skinTone ? 0.0F : 16.0F);
                    Box(r.x + r.width - side - 8, r.y + 4, side, side, tintOf(row.index) | 0xFF000000);
                    break;
                }
                case L::RowKind::Extra: {
                    const auto& extra = view.extras[static_cast<std::size_t>(section->group)].entries[static_cast<std::size_t>(row.index)];
                    if (Hover(r)) hoveredExtra = row.index;
                    const bool colours = extra.colorCount > 1 && !extra.palette.empty();
                    const float sliderW = r.width * 0.30F, chipW = colours ? std::min(120.0F, 10.0F * static_cast<float>(extra.palette.size())) : 0.0F;
                    label(extra.name, r.width - sliderW - chipW - 24, extra.intensity > 0 ? 1.0F : 0.6F);
                    if (colours) {
                        if (const auto pick = PaletteStrip({r.x + r.width - sliderW - chipW - 10, r.y + 4, chipW, r.height - 8}, extra, ink); pick && live)
                            out.push_back(action::SetExtraColor{section->group, row.index, *pick});
                    }
                    if (const auto value = Slider({r.x + r.width - sliderW - 4, r.y, sliderW, r.height}, extra.intensity, 0, 1, ink, i, page.dragging); value && live)
                        out.push_back(action::SetExtra{section->group, row.index, *value});
                    if (Hover(r) && Mouse().x > r.x + r.width - sliderW - chipW - 14) clickedRow = false;
                    if (cursor && keys && Pressed({ImGuiKey_GamepadL2, ImGuiKey_GamepadR2}) && colours)
                        out.push_back(action::SetExtraColor{section->group, row.index, StepColor(extra, ImGui::IsKeyPressed(ImGuiKey_GamepadL2, false) ? -1 : 1)});
                    break;
                }
                }
                if (clickedRow) {
                    page.row = i;
                    page.inRows = true;
                    activate(row);
                }
            }
            kit::Canvas()->PopClipRect();
            if (page.first > 0) Arrow(list.x + list.width / 2 - 6, list.y - 8, true, ink);
            if (page.first + visible < count) Arrow(list.x + list.width / 2 - 6, bodyBottom - 4, false, ink);

            if (page.inRows && count > 0) {
                const auto& row = rows[static_cast<std::size_t>(page.row)];
                if (nav.dy != 0) {
                    const int before = page.row;
                    page.row = std::clamp(page.row + nav.dy, 0, count - 1), page.discardAsked = false, page.deleteAsked = -1;
                    // Moving through a pick list shows each entry on the character; the engine keeps only the newest queued pick.
                    const auto& now = rows[static_cast<std::size_t>(page.row)];
                    if (page.row != before && (now.kind == L::RowKind::Entry || now.kind == L::RowKind::CharacterPreset)) activate(now);
                }
                if (nav.dx != 0) {
                    if (L::Adjustable(row.kind)) adjust(row, 0.05F * static_cast<float>(nav.dx));
                    else if (nav.dx < 0) page.inRows = false;
                }
                if (nav.accept) activate(row);
            }
            if (section->kind == L::SectionKind::Extras) {
                if (!hoveredExtra && pad && page.inRows && count > 0 && rows[static_cast<std::size_t>(page.row)].kind == L::RowKind::Extra)
                    hoveredExtra = rows[static_cast<std::size_t>(page.row)].index;
                if (hoveredExtra) previewTarget = std::pair{section->group, *hoveredExtra};
            }
        }

        if (!page.inRows && !sections.empty()) {
            const int count = static_cast<int>(sections.size());
            if (nav.dy != 0) setSection(((sec + nav.dy) % count + count) % count), page.discardAsked = false;
            const bool clothes = sections[static_cast<std::size_t>(sec)].kind == L::SectionKind::Clothes;
            if (nav.accept || (nav.dx > 0 && !clothes)) openSection(sec), page.discardAsked = false;
        }

        // The pad has no pointer: the hidden cursor would keep picking whatever it rests on.
        if (live && !overUi && !typing && !pad) {
            // Every frame: the engine drops its pick when Hover stops for a few frames (there is no "leave").
            out.push_back(action::Hover{io.MousePos.x, io.MousePos.y});
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && view.hoveredRegion != kNoRegion) {
                if (tab != Tab::Face) setTab(Tab::Face);
                out.push_back(action::SelectRegion{view.hoveredRegion});
                if (const int at = L::SectionOfRegion(L::Sections(view, Tab::Face), view.hoveredRegion); at >= 0)
                    page.section[static_cast<std::size_t>(Tab::Face)] = at, page.row = page.first = 0, page.filter.clear(), page.inRows = true;
                page.askedRegion = view.hoveredRegion;
            } else if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) || (view.gamepadConnected && ImGui::IsMouseClicked(ImGuiMouseButton_Right))) {
                page.turning = true;  // the stock handler turns on its own on a right drag while no gamepad is connected
            }
            if (const auto* hovered = L::FindRegion(view, view.hoveredRegion); hovered && !page.turning) {
                const auto m = Mouse();
                Text(m.x + 34, m.y + 20, 15, Caption(hovered->name), ink, Align::Left, true);
            }
        }
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) && !ImGui::IsMouseDown(ImGuiMouseButton_Right)) page.turning = false;
        // The right stick turns through the stock thumbstick handler, which still gets it under the modal.
        if (live && page.turning && (io.MouseDelta.x != 0 || io.MouseDelta.y != 0)) out.push_back(action::Turn{io.MouseDelta.x, io.MouseDelta.y});

        if (view.loading) Text(kPanelX + 14, kPanelY + panelH - 24, 14, Caption(Tr("$FusionHUD_LooksUpdating", "Updating face...")), Fade(ink, 0.8F));
        else if (page.discardAsked)
            Text(kPanelX + 14, kPanelY + panelH - 24, 14, Caption(Tr("$FusionHUD_LooksDiscard", "Discard every change? Press again.")), ink);

        const auto select = Tr("$FusionHUD_Select", "Select"), back = page.inRows ? Tr("$Back", "Back") : Tr("$Cancel", "Cancel");
        const auto randomize = Tr("$FusionHUD_LooksRandomize", "Randomize"), undo = Tr("$FusionHUD_LooksUndo", "Undo");
        const auto confirm = Tr("$FusionHUD_LooksConfirm", "Done");
        const auto randomizeKey = keybinds::KeyName("looksRandomizeKey"), undoKey = keybinds::KeyName("looksUndoKey"),
                   doneKey = keybinds::KeyName("looksDoneKey"), sexKey = keybinds::KeyName("looksChangeSexKey"),
                   backKey = keybinds::KeyName("looksBackKey");
        std::vector<fusionui::fo4::Hint> hints{
            {FUSIONUI_PAD_A, "Enter", select.c_str(), live},
            {keybinds::Pad("looksBackKey"), backKey.empty() ? "Esc" : backKey.c_str(), back.c_str(), live},
            {keybinds::Pad("looksRandomizeKey"), randomizeKey.c_str(), randomize.c_str(), live && page.parts != 0 && view.editMode != EditMode::Haircut},
            {keybinds::Pad("looksUndoKey"), undoKey.c_str(), undo.c_str(), live && view.dirty},
            {keybinds::Pad("looksDoneKey"), doneKey.c_str(), confirm.c_str(), view.confirmReady()},
        };
        if (canChangeSex) hints.insert(hints.end() - 1, fusionui::fo4::Hint{keybinds::Pad("looksChangeSexKey"), sexKey.c_str(), sexLabel.c_str(), live});
        const int clicked = ScreenHints(hints, ink);
        enum Slot { kSelect, kBack, kRandomize, kUndo, kSex, kDone };
        const auto hint = [&](Slot slot) {
            const int at = slot == kDone ? static_cast<int>(hints.size()) - 1 : slot == kSex ? (canChangeSex ? 4 : -1) : slot;
            return clicked >= 0 && clicked == at;
        };

        if (hint(kSex)) out.push_back(action::ChangeSex{});
        if ((hint(kRandomize) || (keys && keybinds::ImPressed("looksRandomizeKey"))) && hints[kRandomize].enabled)
            out.push_back(action::Randomize{page.parts, io.KeyShift || ImGui::IsKeyDown(ImGuiKey_GamepadL2)});
        if ((hint(kUndo) || (keys && keybinds::ImPressed("looksUndoKey"))) && live) out.push_back(action::Undo{});
        if (hint(kSelect) && !rows.empty() && page.inRows && !picking) activate(rows[static_cast<std::size_t>(page.row)]);
        if ((hint(kDone) || (keys && keybinds::ImPressed("looksDoneKey"))) && view.confirmReady()) {
            if (view.wantsName && !page.name.empty() && page.name != view.name) out.push_back(action::CommitName{page.name});
            out.push_back(action::Confirm{});
        }
        if (hint(kBack) || nav.cancel) {
            if (picking) page.color.index = -1;
            else if (page.inRows) page.inRows = false;
            else if (!view.dirty || page.discardAsked) out.push_back(action::Cancel{});
            else page.discardAsked = true;
        }

        // Any other edit drops the hover preview first (clearing it later would remove whatever extra then holds the
        // engine's one temporary detail slot); the row under the pointer is not previewed again until it leaves, since the
        // View may show it off for a frame after the edit.
        const bool quiet = std::ranges::all_of(out, [](const Action& a) { return std::holds_alternative<action::Hover>(a) || std::holds_alternative<action::Turn>(a); });
        if (previewTarget != page.previewHeld) page.previewHeld.reset();
        if (!quiet) {
            if (page.preview) out.insert(out.begin(), action::SetExtra{page.preview->first, page.preview->second, 0.0F, true});
            page.preview.reset();
            page.previewHeld = previewTarget;
        } else {
            auto want = live && !page.previewHeld ? previewTarget : std::nullopt;
            if (want && view.extras[static_cast<std::size_t>(want->first)].entries[static_cast<std::size_t>(want->second)].intensity != 0.0F) want.reset();
            if (want != page.preview) {
                if (page.preview) out.push_back(action::SetExtra{page.preview->first, page.preview->second, 0.0F, true});
                if (want) out.push_back(action::SetExtra{want->first, want->second, 1.0F, true});
                page.preview = want;
            }
        }
        return out;
    }
}
