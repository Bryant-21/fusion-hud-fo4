#include "styles/common/PerkChart.h"
#include "styles/common/PerkParts.h"
#include "hud/UiText.h"
#include "client/InputMap.h"
#include "core/HintKeys.h"
#include "fusionui/fo76/Theme.h"

namespace fusionhud::perks {
    namespace {
        using namespace parts;

        void Ask(std::vector<Request>& requests, Request::Kind kind, std::uint32_t id = 0, int rank = 0, std::string sound = {}) {
            requests.push_back({kind, id, rank, std::move(sound)});
        }
        void Sound(std::vector<Request>& requests, const char* sound) { Ask(requests, Request::Kind::Sound, 0, 0, sound); }

        Cell Valid(const Chart& chart, Cell cell) {
            if (chart.At(cell)) return cell;
            for (int d = 1; d < static_cast<int>(chart.rows.size()); ++d)
                for (const int row : {cell.row - d, cell.row + d})
                    if (chart.At({row, cell.col})) return {row, cell.col};
            for (int row = 0; row < static_cast<int>(chart.rows.size()); ++row)
                for (int col = 0; col < kSpecials; ++col)
                    if (chart.At({row, col})) return {row, col};
            return cell;
        }

        void SwitchTab(const Chart& chart, State& state, int direction) {
            const int col = (state.cursor.col + direction + kSpecials) % kSpecials;
            state.cursor = Valid(chart, {state.cursor.row, col});
        }

        void Choose(const View& view, State& state, std::vector<Request>& requests) {
            const auto* entry = view.chart.At(state.cursor);
            switch (Acquire(entry, view.points, state.confirming)) {
            case Press::LowRequirements:
                state.errorUntil = ImGui::GetTime() + 2.0;
                [[fallthrough]];
            case Press::Refused: Sound(requests, "UIMenuCancel"); break;
            case Press::Confirm:
                state.confirming = true;
                Sound(requests, "UIMenuOK");
                break;
            case Press::Select:
                Ask(requests, Request::Kind::Select, entry->id, entry->rank);
                Sound(requests, "UIMenuOK");
                state.confirming = false;
                break;
            case Press::None: break;
            }
        }

        void Browse(const View& view, State& state, std::vector<Request>& requests, int direction) {
            const auto* entry = view.chart.At(state.cursor);
            if (!entry || !state.ranks.Step(entry, direction)) return;
            Ask(requests, Request::Kind::RankInfo, entry->id, state.ranks.RankIndex(*entry));
            Sound(requests, "UIMenuPrevNext");
        }

        bool Pressed(std::initializer_list<ImGuiKey> keys) {
            for (const auto key : keys)
                if (ImGui::IsKeyPressed(key, false)) return true;
            return false;
        }

        // A held pad hint fires on release after `hold`, as the Pip-Boy's do.
        bool HintPressed(const ProviderHint& hint) {
            const auto key = fusionui::client::KeyFromVk(hint.keyboard ? hint.keyboard : hintkeys::KeyOf(hint.key));
            if (key != ImGuiKey_None && ImGui::IsKeyPressed(key, false)) return true;
            ImGuiKey pad = ImGuiKey_None;
            switch (hint.pad) {
            case FUSIONUI_PAD_X: pad = ImGuiKey_GamepadFaceLeft; break;
            case FUSIONUI_PAD_Y: pad = ImGuiKey_GamepadFaceUp; break;
            case FUSIONUI_PAD_LS: pad = ImGuiKey_GamepadL3; break;
            case FUSIONUI_PAD_RS: pad = ImGuiKey_GamepadR3; break;
            case FUSIONUI_PAD_BACK: pad = ImGuiKey_GamepadBack; break;
            default: return false;
            }
            if (hint.hold <= 0) return ImGui::IsKeyPressed(pad, false);
            return ImGui::IsKeyReleased(pad) && ImGui::GetIO().KeysData[pad - ImGuiKey_NamedKey_BEGIN].DownDurationPrev >= hint.hold;
        }
    }

    void Menu(const View& view, State& state, std::vector<Request>& requests, Layer& layer) {
        const auto nav = fusionui::fo4::ReadNav();
        const auto& io = ImGui::GetIO();
        const bool moved = io.MouseDelta.x != 0 || io.MouseDelta.y != 0;
        const auto hovered = [&](const auto& box) { return Hover({box[0], box[1], box[2], box[3]}); };

        bool mousePress = false;
        state.steppedFrom.reset();
        if (!state.confirming) {
            const Cell before = state.cursor;
            const bool tabbed = !state.tabs.empty();
            int dy = nav.dy;
            // FO4's poster zooms with the wheel instead (Fo4Chart).
            const float wheel = FamilyNow() != Family::Fallout4 ? io.MouseWheel : 0;
            if (wheel != 0) dy = wheel > 0 ? -1 : 1;
            const bool sideTabs = tabbed && FamilyNow() == Family::Skyrim;
            if (nav.dx != 0 && sideTabs) SwitchTab(view.chart, state, nav.dx);
            else if (dy != 0 && sideTabs) {
                if (const auto next = NextInColumn(view.chart, state.cursor, -dy)) state.cursor = *next;
            } else if (tabbed && wheel != 0) {
                // Quick notches can share a frame.
                for (float notches = std::abs(wheel); notches > 0; --notches)
                    if (const auto next = NextInColumn(view.chart, state.cursor, dy)) state.cursor = *next;
            } else if (nav.dx != 0 || dy != 0) {
                if (const auto next = Step(state.slots, state.cursor, nav.dx, nav.dx != 0 ? 0 : dy)) state.cursor = *next;
            }
            if (tabbed && Pressed({ImGuiKey_GamepadL2, ImGuiKey_Z, ImGuiKey_PageUp})) SwitchTab(view.chart, state, -1);
            if (tabbed && Pressed({ImGuiKey_GamepadR2, ImGuiKey_C, ImGuiKey_PageDown})) SwitchTab(view.chart, state, 1);
            if (state.cursor != before) state.steppedFrom = before, state.pointerPicked = false;
            for (const auto& [col, box] : state.tabs)
                if (hovered(box) && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && col != state.cursor.col)
                    state.cursor = Valid(view.chart, {state.cursor.row, col}), state.pointerPicked = false;
            // The slots are last frame's: after a tab switch the old tab's cards must not take the selection back.
            const bool switched = tabbed && state.cursor.col != before.col;
            const bool covered = switched || std::ranges::any_of(state.covers, hovered);
            for (const auto& slot : state.slots) {
                if (covered || !Hover({slot.x, slot.y, slot.width, slot.height})) continue;
                if (moved) state.cursor = slot.cell, state.pointerPicked = true;
                if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) state.cursor = slot.cell, state.pointerPicked = mousePress = true;
            }
        }
        state.cursor = Valid(view.chart, state.cursor);
        const auto* entry = view.chart.At(state.cursor);
        const int rank = entry ? entry->rank : -1;
        if (state.cursor != state.shown || rank != state.shownRank) {
            state.ranks.Reset(entry, view.points);
            if (state.cursor != state.shown && entry) {
                if (entry->owned) Ask(requests, Request::Kind::PerkSound, entry->id);
                else Ask(requests, Request::Kind::StopPerkSound);
                Sound(requests, "UIMenuFocus");
            }
            state.shown = state.cursor;
            state.shownRank = rank;
        }

        Frame f{view, state, layer, fusionui::fo76::theme::MenuInk(), entry};
        layer = {};
        layer.screenW = io.DisplaySize.x;
        layer.screenH = io.DisplaySize.y;
        switch (FamilyNow()) {
        case Family::Fallout76: Fo76Cards(f); break;
        case Family::Skyrim: SkyrimTrees(f); break;
        case Family::Starfield: StarfieldSkills(f); break;
        case Family::Fallout3:
        case Family::NewVegas: ClassicList(f); break;
        default: Fo4Chart(f); break;
        }
        state.slots = std::move(f.slots);
        state.tabs = std::move(f.tabs);
        state.covers = std::move(f.covers);
        if (f.sound) Sound(requests, f.sound);

        if (mousePress) Choose(view, state, requests);
        if (nav.accept || f.hint == HintChoose) Choose(view, state, requests);
        if (nav.cancel || f.hint == HintClose) {
            if (state.confirming) {
                state.confirming = false;
                Sound(requests, "UIMenuCancel");
            } else {
                Ask(requests, Request::Kind::Close);
            }
        }
        if (!state.confirming) {
            if (f.hint == HintPrev || Pressed({ImGuiKey_GamepadL1, ImGuiKey_LeftCtrl, ImGuiKey_RightCtrl})) Browse(view, state, requests, -1);
            if (f.hint == HintNext || Pressed({ImGuiKey_GamepadR1, ImGuiKey_LeftAlt, ImGuiKey_RightAlt})) Browse(view, state, requests, 1);
            for (std::size_t i = 0; i < view.hints.size(); ++i)
                if (const auto& hint = view.hints[i]; hint.enabled && (f.hint == HintProvider + static_cast<int>(i) || HintPressed(hint)))
                    requests.push_back({.kind = Request::Kind::Hint, .provider = hint.provider, .hint = hint.id});
        }
    }

    namespace parts {
        void ClassicList(Frame& f) {
            const auto ink = f.ink;
            const auto& view = f.view;
            f.Backdrop(fusionui::modern::theme::SchemeFill(IM_COL32(0, 0, 0, 215)));
            frames::TitledPanel(40, 40, 1200, 600, fusionhud::i18n::Text("$PipboyPerksCategory", "PERKS"), ink);
            Text(1210, TextTop(40, 52, 20, false), 20, std::vformat(fusionhud::i18n::Text("$FusionHUD_PerkListHeader", "{} {}   Perks: {}"), std::make_format_args(view.texts.level, view.level, view.points)), ink, Align::Right, false);
            Line(60, 100, 1220, 100, Fade(ink, 0.6F));

            const auto order = ListOrder(view.chart);
            constexpr float kTop = 112, kRow = 27, kRows = 18;
            const auto at = std::ranges::find(order, f.state.cursor);
            const float index = at == order.end() ? 0 : static_cast<float>(at - order.begin());
            const float maxScroll = std::max(0.0F, static_cast<float>(order.size()) - kRows);
            f.state.scroll = std::clamp(f.state.scroll, std::max(0.0F, index - kRows + 1), std::min(index, maxScroll));
            const int first = static_cast<int>(f.state.scroll);
            for (int i = first; i < std::min<int>(static_cast<int>(order.size()), first + static_cast<int>(kRows)); ++i) {
                const auto cell = order[static_cast<std::size_t>(i)];
                const auto& entry = *view.chart.At(cell);
                const Rect row{60, kTop + kRow * static_cast<float>(i - first), 520, kRow - 2};
                f.Place(cell, row);
                const bool selected = cell == f.state.cursor;
                if (selected) Highlight(row, ink);
                const auto color = Fade(selected ? OnHighlight(ink) : ink, entry.available || entry.owned || cell.row == 0 ? 1.0F : 0.45F);
                const auto label = cell.row == 0 ? std::format("{} {}", entry.name, entry.displayRank)
                                   : entry.displayMaxRank > 1 ? std::format("{} ({}/{})", entry.name, entry.displayRank, entry.displayMaxRank)
                                                              : entry.name;
                Text(row.x + 10, TextTop(row.y, row.height, 18, false), 18, label, color, Align::Left, false, row.width - 20);
            }
            if (first > 0) Text(320, kTop - 12, 12, "\xE2\x96\xB2", ink, Align::Center, false);
            if (first + kRows < static_cast<float>(order.size())) Text(320, kTop + kRow * kRows, 12, "\xE2\x96\xBC", ink, Align::Center, false);

            const auto info = InfoOf(f);
            if (f.selected) {
                f.Art(*f.selected, {760, 112, 300, 220}, ink);
                float y = 350;
                Text(620, y, 24, info.name, ink, Align::Left, true, 580);
                if (info.stars > 0) {
                    Text(1200, y + 4, 18, std::format("{}/{}", info.filled, info.stars), ink, Align::Right, false);
                }
                y = Wrapped(620, y + 38, 17, 580, info.text, ink, false, Align::Left) + 6;
                if (!info.requirements.empty()) Wrapped(620, y, 15, 580, info.requirements, Fade(ink, 0.7F), false, Align::Left);
                if (!info.notice.empty()) Text(910, 586, 20, info.notice, ink, Align::Center, true, 560);
            }
            f.hint = HintBar(f, ink);
        }
    }
}
