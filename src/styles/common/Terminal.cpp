#include "styles/common/Terminal.h"
#include "styles/common/MenuParts.h"
#include "hud/Keybinds.h"
#include "hud/UiText.h"
#include "core/LineBreak.h"

#include <array>
#include <cmath>

namespace fusionhud::terminal {
    namespace {
        using namespace menuparts;
        using lockterm::Board;
        using lockterm::Cell;

        // TerminalMenu.swf's stage is 826 x 700; the CRT looks place their text where its fields sit on it.
        constexpr float kStageW = 826, kStageH = 700;
        constexpr int kBoardRows = 16;  // GetHackingBoardCharHeight
        constexpr int kMaxListRows = 12;  // MenuItemList numListItems

        enum class Look { Fallout4, Fallout76, Classic, Starfield, Skyrim };

        Look LookNow() {
            switch (FamilyNow()) {
            case Family::Fallout76: return Look::Fallout76;
            case Family::Fallout3:
            case Family::NewVegas: return Look::Classic;
            case Family::Starfield: return Look::Starfield;
            case Family::Skyrim: return Look::Skyrim;
            default: return Look::Fallout4;
            }
        }

        bool Crt(Look look) { return look == Look::Fallout4 || look == Look::Fallout76 || look == Look::Classic; }

        struct Rect4 {
            float x{}, y{}, w{}, h{};
        };

        struct Screen {
            Look look{};
            Rect4 glass;
            ImU32 ink{}, back{};
            float size{};
            float pitch{};
            bool mono{};
        };

        ImFont* Mono() {
            auto* font = fusionui::modern::theme::CurrentFonts().mono;
            return font ? font : ImGui::GetFont();
        }

        float RunWidth(float size, std::string_view text) {
            if (text.empty()) return 0;
            return Mono()->CalcTextSizeA(Px(size), FLT_MAX, 0, text.data(), text.data() + text.size()).x / Px(1);
        }

        std::size_t Length(std::string_view text) { return text.size() - static_cast<std::size_t>(std::ranges::count_if(text, lockterm::Continuation)); }

        float Advance(float size) { return RunWidth(size, "0"); }

        // The terminal face's CJK fallback is proportional, about 1.4 cells at the cell size, which breaks the grid; a wide
        // character takes two cells instead, as a CJK terminal draws it. `run` gets each narrow run or wide character.
        template <class Run>
        void MonoRuns(float size, std::string_view text, Run&& run) {
            const float cell = Advance(size);
            float x = 0;
            std::size_t from = 0;
            namespace lb = fusionui::core::linebreak;
            const char* end = text.data() + text.size();
            for (const char *p = text.data(), *next = p; p < end; p = next) {
                next = lb::Next(p, end);
                if (!lb::Wide(lb::Decode(p, end))) continue;
                const auto start = static_cast<std::size_t>(p - text.data()), stop = static_cast<std::size_t>(next - text.data());
                const auto narrow = text.substr(from, start - from);
                run(x, narrow, false);
                x += static_cast<float>(lockterm::Cells(narrow)) * cell;
                run(x, text.substr(start, stop - start), true);
                x += cell * 2;
                from = stop;
            }
            run(x, text.substr(from), false);
        }

        float MonoWidth(float size, std::string_view text) { return static_cast<float>(lockterm::Cells(text)) * Advance(size); }

        // The header and welcome fields have one line before the page starts: a longer one shrinks to fit it.
        float FitSize(float size, std::string_view text, float width) {
            const float natural = MonoWidth(size, text);
            return natural > width ? size * std::max(width / natural, 0.6F) : size;
        }

        void MonoText(const Screen& screen, float x, float y, float size, std::string_view text, ImU32 ink, bool glow = true, float spacing = 0) {
            if (text.empty()) return;
            if (spacing > 0) {
                const char* end = text.data() + text.size();
                for (const char *p = text.data(), *next = p; p < end; p = next) {
                    next = fusionui::core::linebreak::Next(p, end);
                    const std::string_view one{p, next};
                    MonoText(screen, x, y, size, one, ink, glow);
                    x += (fusionui::core::linebreak::Wide(fusionui::core::linebreak::Decode(p, end)) ? Advance(size) * 2 : RunWidth(size, one)) + spacing;
                }
                return;
            }
            auto* canvas = kit::Canvas();
            const float cell = Advance(size);
            MonoRuns(size, text, [&](float dx, std::string_view run, bool wide) {
                if (run.empty()) return;
                float px = size, left = x + dx, top = y;
                if (wide) {
                    // Scaled to two cells and centred on the cell size's line, so it stays inside the row.
                    if (const float natural = RunWidth(size, run); natural > 0) px = size * std::min(cell * 2 / natural, 1.6F);
                    left += (cell * 2 - RunWidth(px, run)) / 2;
                    top += (size - px) / 2;
                }
                if (glow && Crt(screen.look)) {
                    const auto halo = Fade(ink, 0.16F);
                    for (const auto [hx, hy] : {std::pair{-0.9F, 0.0F}, {0.9F, 0.0F}, {0.0F, -0.9F}, {0.0F, 0.9F}})
                        canvas->AddText(Mono(), Px(px), At(left + hx, top + hy), halo, run.data(), run.data() + run.size());
                }
                canvas->AddText(Mono(), Px(px), At(left, top), ink, run.data(), run.data() + run.size());
            });
        }

        float Measure(const Screen& screen, std::string_view text) { return screen.mono ? MonoWidth(screen.size, text) : TextWidth(screen.size, text, false); }

        void Write(const Screen& screen, float x, float y, std::string_view text, ImU32 ink) {
            if (screen.mono) MonoText(screen, x, y, screen.size, text, ink);
            else Text(x, y, screen.size, text, ink, Align::Left, false);
        }

        std::vector<std::string> Wrap(const Screen& screen, std::string_view text, float width) {
            std::vector<std::string> out;
            for (const auto& line : lockterm::SplitLines(text)) {
                if (line.empty()) out.emplace_back();
                for (const auto part : fusionui::core::linebreak::Lines(line, width, [&](const char* a, const char* b) {
                         return Measure(screen, {a, static_cast<std::size_t>(b - a)});
                     }))
                    out.emplace_back(part);
            }
            return out;
        }

        // The Fallout 76 scheme's default HUD colour, used for terminals (the on-monitor Pip-Boy effect gives the same).
        ImU32 ScreenInk(const View& view) {
            if (view.color) return IM_COL32(*view.color >> 16 & 0xFF, *view.color >> 8 & 0xFF, *view.color & 0xFF, 255);
            return fusionui::fo76::theme::MenuInk(fusionui::fo76::theme::kFo76DefaultHud);
        }

        ImU32 Face(ImU32 ink) {
            const auto c = ImGui::ColorConvertU32ToFloat4(ink);
            return ImGui::ColorConvertFloat4ToU32({c.x / 16, c.y / 16, c.z / 16, 246.0F / 255});
        }

        Screen Frame(Look look, ImU32 ink) {
            const float stageWidth = Width();
            Screen screen{.look = look, .ink = ink};
            switch (look) {
            case Look::Fallout4: {
                // The monitor's glass at TerminalMenu's aspect, as the zoomed-in camera frames it.
                const float h = 640, w = h * kStageW / kStageH;
                screen.glass = {(stageWidth - w) / 2, 26, w, h};
                break;
            }
            case Look::Fallout76: {
                // Clear of the fo76 style's hint strip, which sits higher than the other styles' rows.
                const float h = 640, w = h * kStageW / kStageH;
                screen.glass = {(stageWidth - w) / 2, 20, w, h};
                break;
            }
            case Look::Classic: {
                const float h = 610, w = h * 4 / 3;
                screen.glass = {(stageWidth - w) / 2, 34, w, h};
                break;
            }
            case Look::Starfield: screen.glass = {(stageWidth - 1040) / 2, 70, 1040, 560}; break;
            case Look::Skyrim: screen.glass = {(stageWidth - 900) / 2, 64, 900, 580}; break;
            }
            if (Crt(look)) {
                screen.back = Face(screen.ink);
                screen.size = screen.glass.w / kStageW * 25;
                screen.pitch = screen.glass.h / kStageH * 29;
                screen.mono = true;
            } else {
                screen.back = IM_COL32_BLACK;
                screen.size = look == Look::Skyrim ? 19.0F : 17.0F;
                screen.pitch = look == Look::Skyrim ? 28.0F : 25.0F;
            }
            return screen;
        }

        void Glass(const Screen& screen) {
            const auto& g = screen.glass;
            auto* canvas = kit::Canvas();
            if (!Crt(screen.look)) {
                if (screen.look == Look::Starfield) {
                    frames::Panel(g.x, g.y, g.w, g.h, screen.ink);
                    Box(g.x, g.y, g.w, 46, Fade(screen.ink, 0.10F));
                } else {
                    Box(g.x, g.y, g.w, g.h, fusionui::modern::theme::Backdrop(IM_COL32(0, 0, 0, 205)));
                    frames::Panel(g.x, g.y, g.w, g.h, screen.ink);
                }
                return;
            }
            const float rounding = screen.look == Look::Classic ? 34.0F : screen.look == Look::Fallout4 ? 14.0F : 4.0F;
            canvas->AddRectFilled(At(g.x, g.y), At(g.x + g.w, g.y + g.h), screen.back, Px(rounding));
            for (float y = g.y + 2; y < g.y + g.h - 2; y += 3) Box(g.x + 4, y, g.w - 8, 1, Fade(screen.ink, 0.035F));
            for (int ring = 0; ring < 10; ++ring) {
                const float inset = static_cast<float>(ring) * 3;
                canvas->AddRect(At(g.x + inset, g.y + inset), At(g.x + g.w - inset, g.y + g.h - inset), IM_COL32(0, 0, 0, 70 - ring * 7),
                                Px(std::max(rounding - inset, 0.0F)), 0, Px(3));
            }
            if (screen.look == Look::Classic)
                canvas->AddRect(At(g.x - 9, g.y - 9), At(g.x + g.w + 9, g.y + g.h + 9), IM_COL32(26, 27, 24, 255), Px(rounding + 9), 0, Px(18));
            else if (screen.look == Look::Fallout4)
                canvas->AddRect(At(g.x - 5, g.y - 5), At(g.x + g.w + 5, g.y + g.h + 5), IM_COL32(18, 20, 18, 235), Px(rounding + 5), 0, Px(10));
        }

        struct Place {
            const Screen& screen;
            float X(float stage) const { return screen.glass.x + stage * screen.glass.w / kStageW; }
            float Y(float stage) const { return screen.glass.y + stage * screen.glass.h / kStageH; }
        };

        struct Layout {
            float left{}, right{}, header{}, welcome{}, body{}, prompt{};
            float listLeft{}, listRight{}, listTop{};
            bool sideList = false;
            bool centred = false;
        };

        Layout Arrange(const Screen& screen) {
            Layout layout;
            const auto& g = screen.glass;
            if (Crt(screen.look)) {
                const Place place{screen};
                layout = {.left = place.X(51), .right = place.X(51 + 718), .header = place.Y(34), .welcome = place.Y(72.45F), .body = place.Y(119.45F),
                          .prompt = place.Y(634.45F)};
            } else if (screen.look == Look::Starfield) {
                layout = {.left = g.x + 360, .right = g.x + g.w - 28, .header = g.y + 12, .welcome = g.y + 58, .body = g.y + 96,
                          .prompt = g.y + g.h - 40, .listLeft = g.x + 24, .listRight = g.x + 330, .listTop = g.y + 96, .sideList = true};
            } else {
                layout = {.left = g.x + 44, .right = g.x + g.w - 44, .header = g.y + 22, .welcome = g.y + 60, .body = g.y + 112,
                          .prompt = g.y + g.h - 48, .centred = true};
            }
            if (!layout.sideList) {
                layout.listLeft = layout.left;
                layout.listRight = layout.right;
            }
            return layout;
        }

        void Headings(const Screen& screen, const Layout& layout, const View& view) {
            const float cx = (screen.glass.x * 2 + screen.glass.w) / 2;
            if (screen.mono) {
                const float width = layout.right - layout.left;
                MonoText(screen, layout.left, layout.header, FitSize(screen.size, view.header, width), view.header, screen.ink);
                MonoText(screen, layout.left, layout.welcome, FitSize(screen.size, view.welcome, width), view.welcome, screen.ink);
                return;
            }
            if (screen.look == Look::Starfield) {
                Text(layout.listLeft, layout.header + 4, 22, Caption(view.header), screen.ink, Align::Left, true, screen.glass.w - 48, 1);
                Text(layout.listLeft, layout.welcome, 15, view.welcome, Fade(screen.ink, 0.8F), Align::Left, false, screen.glass.w - 48);
                Box(layout.listLeft, layout.welcome + 26, screen.glass.w - 48, 1, Fade(screen.ink, 0.35F));
                Box(layout.listRight + 14, layout.body, 1, layout.prompt - layout.body - 8, Fade(screen.ink, 0.25F));
                return;
            }
            Text(cx, layout.header, 24, view.header, screen.ink, Align::Center, true, screen.glass.w - 80);
            Text(cx, layout.welcome, 17, view.welcome, Fade(screen.ink, 0.85F), Align::Center, false, screen.glass.w - 80);
            Line(screen.glass.x + 60, layout.welcome + 32, cx - 10, layout.welcome + 32, Fade(screen.ink, 0.5F));
            Line(cx + 10, layout.welcome + 32, screen.glass.x + screen.glass.w - 60, layout.welcome + 32, Fade(screen.ink, 0.5F));
            frames::Diamond(cx, layout.welcome + 32, 4, screen.ink);
        }

        ImU32 Select(const Screen& screen, Rect box) {
            if (Crt(screen.look)) {
                Box(box.x, box.y, box.width, box.height, screen.ink);
                return screen.back | IM_COL32_A_MASK;
            }
            menuparts::Highlight(box, screen.ink);
            return OnHighlight(screen.ink);
        }

        bool MouseMoved() { return ImGui::GetIO().MouseDelta.x != 0 || ImGui::GetIO().MouseDelta.y != 0; }

        float Page(const Screen& screen, const Layout& layout, const View& view, ImVec2& caret) {
            float y = layout.body;
            const float limit = layout.prompt - screen.pitch;
            for (const auto& line : Wrap(screen, view.display, layout.right - layout.left)) {
                if (y > limit) break;
                Write(screen, layout.left, y, line, screen.ink);
                if (!line.empty()) caret = {layout.left + Measure(screen, line), y};
                y += screen.pitch;
            }
            return y;
        }

        void List(const Screen& screen, const Layout& layout, const View& view, State& state, float top, bool armed, Outcome& outcome, ImVec2& caret) {
            const int count = static_cast<int>(view.entries.size());
            if (count == 0) return;
            const float pitch = screen.mono ? screen.pitch * 1.15F : screen.look == Look::Starfield ? 38.0F : screen.pitch + 6;
            const float bottom = layout.sideList ? layout.prompt : layout.prompt - screen.pitch;
            const int rows = std::clamp(static_cast<int>((bottom - top) / pitch), 1, kMaxListRows);
            state.first = lockterm::ListFirst(state.first, view.selected, count, rows);
            const float width = layout.listRight - layout.listLeft;
            for (int i = state.first; i < count && i < state.first + rows; ++i) {
                const auto& entry = view.entries[static_cast<std::size_t>(i)];
                const float y = top + static_cast<float>(i - state.first) * pitch;
                const Rect row{layout.listLeft - 4, y - 2, width + 8, pitch - 3};
                if (view.listReady && Hover(row)) {
                    if (MouseMoved() && i != view.selected) outcome.select = i;
                    if (armed && Click(row)) {
                        outcome.select = i;
                        outcome.accept = true;
                    }
                }
                auto color = screen.ink;
                if (view.listReady && i == view.selected) color = Select(screen, row);
                else if (screen.look == Look::Starfield)
                    kit::Canvas()->AddRect(At(row.x, row.y), At(row.x + row.width, row.y + row.height), Fade(screen.ink, 0.3F), 0, 0, Px(1));
                const float textY = screen.mono ? y + (pitch - 3 - screen.size) / 2 - 2 : TextTop(row.y, row.height, screen.size, false);
                if (screen.mono) MonoText(screen, layout.listLeft, textY, screen.size, entry.text, color, color == screen.ink);
                else if (layout.centred) Text(layout.listLeft + width / 2, textY, screen.size, entry.text, color, Align::Center, false, width - 30);
                else Text(layout.listLeft + 10, textY, screen.size, Caption(entry.text), color, Align::Left, false, width - 20);
                if (!entry.done) caret = {layout.listLeft + Measure(screen, entry.text), y};
            }
            const float cx = layout.listLeft + width / 2;
            if (state.first > 0) kit::Canvas()->AddTriangleFilled(At(cx - 7, top - 4), At(cx + 7, top - 4), At(cx, top - 11), screen.ink);
            if (state.first + rows < count) {
                const float end = top + static_cast<float>(rows) * pitch;
                kit::Canvas()->AddTriangleFilled(At(cx - 7, end), At(cx + 7, end), At(cx, end + 7), screen.ink);
            }
            if (!view.listReady || count == 0) return;
            const auto nav = kit::ReadNav();
            const int base = std::max(view.selected, 0);
            if (nav.dy != 0) outcome.select = std::clamp(base + nav.dy, 0, count - 1);
        }

        float Hack(const Screen& screen, const Layout& layout, const View& view, State& state, bool armed, Outcome& outcome, ImVec2& caret) {
            // The board takes the monospace face everywhere, sized so 39 columns and the log fit the content box.
            const Board board = lockterm::ParseBoard(view.display);
            std::size_t columns = 39;
            for (const auto& line : board.lines) columns = std::max(columns, line.size());
            const float width = layout.right - layout.left;
            const float size = std::min(screen.size * (screen.mono ? 1.0F : 1.15F), width / ((static_cast<float>(columns) + 16) * Advance(1)));
            const float adv = Advance(size), pitch = screen.mono ? screen.pitch : std::min(size * 1.3F, (layout.prompt - layout.body) / (kBoardRows + 1.5F));
            const ImU32 ink = screen.ink;

            const float attemptsY = screen.mono ? Place{screen}.Y(115.8F) : layout.body;
            const float boardY = screen.mono ? Place{screen}.Y(158.5F) : layout.body + pitch * 1.5F;
            if (view.attempts) {
                MonoText(screen, layout.left, attemptsY, size, view.attemptsText, ink);
                const float blocks = screen.mono ? std::max(Place{screen}.X(332.7F), layout.left + MonoWidth(size, view.attemptsText) + adv / 2)
                                                 : layout.left + MonoWidth(size, view.attemptsText) + adv;
                const float step = screen.mono ? screen.glass.w / kStageW * 25 : adv * 1.8F;
                for (int i = 0; i < view.guesses; ++i) {
                    const float x = blocks + static_cast<float>(i) * step;
                    if (screen.look == Look::Skyrim) frames::Diamond(x + adv / 2, attemptsY + size * 0.55F, adv * 0.45F, ink);
                    else Box(x, attemptsY + 1, adv, size * 1.05F, ink);
                }
            }

            const int rows = std::max(kBoardRows, static_cast<int>(board.lines.size()));
            for (std::size_t line = 0; line < board.lines.size(); ++line)
                MonoText(screen, layout.left, boardY + static_cast<float>(line) * pitch, size, board.text[line], ink);
            for (const auto& highlight : view.highlights) {
                if (highlight.index < 0 || highlight.text.empty()) continue;
                const Cell cell = lockterm::CellAt(board, highlight.index);
                if (!cell.Valid()) continue;
                const auto& text = board.lines[static_cast<std::size_t>(cell.line)];
                const auto length = std::min(Length(highlight.text), text.size() - static_cast<std::size_t>(cell.col));
                const float x = layout.left + static_cast<float>(cell.col) * adv, y = boardY + static_cast<float>(cell.line) * pitch;
                Box(x - 1, y - 1, static_cast<float>(length) * adv + 2, pitch - 1, ink);
                MonoText(screen, x, y, size, lockterm::Characters(board.text[static_cast<std::size_t>(cell.line)], static_cast<std::size_t>(cell.col), length), screen.back | IM_COL32_A_MASK, false);
            }

            const float logX = layout.left + static_cast<float>(columns) * adv + adv;
            const float promptY = boardY + static_cast<float>(rows - 1) * pitch;
            const int logRows = static_cast<int>(view.log.size());
            for (int i = 0; i < logRows && i < rows - 1; ++i)
                MonoText(screen, logX, promptY - static_cast<float>(i + 1) * pitch, size, view.log[static_cast<std::size_t>(logRows - 1 - i)], ink);
            if (view.prompt) {
                const std::string line = ">" + view.response;
                MonoText(screen, logX, promptY, size, line, ink);
                caret = {logX + MonoWidth(size, line), promptY};
            }

            if (board.lines.empty()) return size;
            // Keys and pad step over the board; the mouse picks the character under it, as the stock movie's onTextOver did.
            const auto pick = [&](Cell cell) {
                state.cell = cell;
                outcome.hoverIndex = lockterm::CharIndex(board, cell);
                outcome.hoverLine = cell.line;
            };
            if (!lockterm::Selectable(board, state.cell.line, state.cell.col)) pick(lockterm::FirstCell(board));
            const auto nav = kit::ReadNav();
            if (nav.dx != 0 || nav.dy != 0) pick(lockterm::Step(board, state.cell, nav.dx, nav.dy));
            const auto mouse = ImGui::GetIO().MousePos;
            const auto origin = At(layout.left, boardY), unit = At(layout.left + adv, boardY + pitch);
            if (unit.x > origin.x && unit.y > origin.y) {
                const Cell under{static_cast<int>(std::floor((mouse.y - origin.y) / (unit.y - origin.y))),
                                 static_cast<int>(std::floor((mouse.x - origin.x) / (unit.x - origin.x)))};
                if (lockterm::Selectable(board, under.line, under.col)) {
                    if (MouseMoved() && under != state.cell) pick(under);
                    if (armed && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                        if (under != state.cell) pick(under);
                        outcome.accept = true;
                    }
                }
            }
            return size;
        }

        void Prompt(const Screen& screen, const Layout& layout, const View& view, ImVec2& caret) {
            if (!view.prompt) return;
            const std::string line = ">" + view.response;
            Write(screen, layout.left, layout.prompt, line, screen.ink);
            caret = {layout.left + Measure(screen, line), layout.prompt};
        }

        void Caret(const Screen& screen, ImVec2 caret, float size) {
            if (caret.x < 0 || std::fmod(ImGui::GetTime(), 1.0) > 0.5) return;
            const float width = screen.mono ? Advance(size) : size * 0.5F;
            Box(caret.x + 1, caret.y + 1, width, size * 1.05F, screen.ink);
        }

        int ButtonHints(const View& view) {
            const std::string back = Caption(view.backLabel), tape = Caption(view.holotapeLabel), tapeKey = fusionhud::keybinds::KeyName("terminalHolotapeKey");
            std::vector<fusionui::fo4::Hint> hints{{FUSIONUI_PAD_B, view.backKey.c_str(), back.c_str()}};
            if (view.holotape && !view.holotapeLabel.empty())
                hints.push_back({fusionhud::keybinds::Pad("terminalHolotapeKey"), tapeKey.c_str(), tape.c_str(), view.holotapeEnabled});
            return ScreenHints(hints, ScreenInk(view));
        }

        // The canvas is the movie's stage (BeginMenu with an 826 x 700 stage); hudDraw counts 720 lines.
        float Unit(float stage) { return stage / Scale(); }

        // Flash insets a text field's first line by its 2-unit gutter.
        constexpr float kGutter = 2;

        void MonitorText(const Screen& screen, Spot at, float dy, std::string_view text, ImU32 ink, bool glow = true, float spacing = 0) {
            MonoText(screen, Unit(at.x + kGutter), Unit(at.y + kGutter + dy), screen.size, text, ink, glow, Unit(spacing));
        }

        void MonitorBoard(const Screen& screen, const View& view, const Geometry& g) {
            const Board board = lockterm::ParseBoard(view.display);
            for (std::size_t line = 0; line < board.lines.size(); ++line)
                MonitorText(screen, g.display, static_cast<float>(line) * g.lineHeight, board.text[line], screen.ink);
            for (const auto& highlight : view.highlights) {
                if (highlight.index < 0 || highlight.text.empty()) continue;
                const Cell cell = lockterm::CellAt(board, highlight.index);
                if (!cell.Valid()) continue;
                const auto& text = board.lines[static_cast<std::size_t>(cell.line)];
                const auto length = std::min(Length(highlight.text), text.size() - static_cast<std::size_t>(cell.col));
                const Spot at{g.display.x + static_cast<float>(cell.col) * g.charWidth, g.display.y + static_cast<float>(cell.line) * g.lineHeight};
                Box(Unit(at.x + kGutter - 1), Unit(at.y + kGutter), Unit(static_cast<float>(length) * g.charWidth + 2), Unit(g.lineHeight), screen.ink);
                MonitorText(screen, at, 0, lockterm::Characters(board.text[static_cast<std::size_t>(cell.line)], static_cast<std::size_t>(cell.col), length), screen.back | IM_COL32_A_MASK, false);
            }
            if (view.attempts) MonitorText(screen, g.attempts, 0, view.attemptsText, screen.ink);
            for (int i = 0; i < view.guesses && i < static_cast<int>(g.guesses.size()); ++i) {
                const auto& at = g.guesses[static_cast<std::size_t>(i)];
                Box(Unit(at.x), Unit(at.y), Unit(g.guessWidth), Unit(g.guessHeight), screen.ink);
            }
            for (std::size_t i = 0; i < view.log.size(); ++i) MonitorText(screen, g.log, static_cast<float>(i) * g.lineHeight, view.log[i], screen.ink);
        }

        // The stage's right margin mirrors its left one; nothing the stage shows runs past it.
        float MonitorRight(float left) { return kStageW - left; }

        float MonitorWidth(Spot at) { return Unit(MonitorRight(at.x) - at.x - kGutter * 2); }

        // DisplayText_tf holds its lines unwrapped: each wraps at the right margin, one stock line height apart.
        void MonitorLines(const Screen& screen, Spot at, float lineHeight, std::string_view text) {
            const auto lines = Wrap(screen, text, MonitorWidth(at));
            for (std::size_t i = 0; i < lines.size(); ++i) MonitorText(screen, at, static_cast<float>(i) * lineHeight, lines[i], screen.ink);
        }

        void MonitorHeading(const Screen& screen, Spot at, std::string_view text) {
            MonoText(screen, Unit(at.x + kGutter), Unit(at.y + kGutter), FitSize(screen.size, text, MonitorWidth(at)), text, screen.ink);
        }

        void MonitorList(const Screen& screen, const View& view, const Geometry& g) {
            for (const auto& row : g.rows) {
                if (row.entry < 0 || row.entry >= static_cast<int>(view.entries.size())) continue;
                auto color = screen.ink;
                if (view.listReady && row.entry == view.selected)
                    color = Select(screen, {Unit(g.rowX), Unit(row.y), Unit(std::min(g.rowWidth, MonitorRight(g.rowX) - g.rowX)), Unit(g.rowHeight)});
                MonitorText(screen, {g.rowTextX, row.textY}, 0, view.entries[static_cast<std::size_t>(row.entry)].text, color, color == screen.ink, g.rowSpacing);
            }
            // The arrow clips' registration point is their top-left; ours point away from the list, 7 units tall.
            if (g.scrollShown[0])
                kit::Canvas()->AddTriangleFilled(At(Unit(g.scroll[0].x - 7), Unit(g.scroll[0].y + 7)), At(Unit(g.scroll[0].x + 7), Unit(g.scroll[0].y + 7)),
                                                 At(Unit(g.scroll[0].x), Unit(g.scroll[0].y)), screen.ink);
            if (g.scrollShown[1])
                kit::Canvas()->AddTriangleFilled(At(Unit(g.scroll[1].x - 7), Unit(g.scroll[1].y)), At(Unit(g.scroll[1].x + 7), Unit(g.scroll[1].y)),
                                                 At(Unit(g.scroll[1].x), Unit(g.scroll[1].y + 7)), screen.ink);
        }
    }

    void DrawMonitor(const View& view) {
        const auto& g = view.geometry;
        Screen screen{.look = LookNow(), .ink = view.screenEffect ? IM_COL32_WHITE : ScreenInk(view), .back = IM_COL32_BLACK, .mono = true};
        screen.size = g.charWidth > 0 ? Unit(g.charWidth) / Advance(1) : Unit(25);
        Box(0, 0, Unit(kStageW), Unit(kStageH), screen.back | IM_COL32_A_MASK);
        MonitorHeading(screen, g.header, view.header);
        MonitorHeading(screen, g.welcome, view.welcome);
        if (view.mode == Mode::Hack) {
            MonitorBoard(screen, view, g);
        } else {
            MonitorLines(screen, g.display, g.lineHeight, view.display);
            MonitorList(screen, view, g);
        }
        if (view.prompt) {
            MonitorText(screen, g.prompt, 0, ">", screen.ink);
            MonitorText(screen, g.response, 0, view.response, screen.ink);
        }
        // BlinkingCursor_mc, which the movie moves after whatever it types.
        if (g.cursorShown && std::fmod(ImGui::GetTime(), 1.0) < 0.5)
            Box(Unit(g.cursor.x), Unit(g.cursor.y), Unit(g.cursorWidth), Unit(g.cursorHeight), screen.ink);
    }

    Outcome Draw(const View& view, State& state) {
        if (state.session != view.session) state = {.session = view.session};
        // The press that opened the terminal is still down on its first frames; nothing accepts until it is released.
        if (!state.armed)
            state.armed = !ImGui::IsKeyDown(ImGuiKey_Enter) && !ImGui::IsKeyDown(fusionui::fo4::AcceptKey()) && !ImGui::IsKeyDown(ImGuiKey_GamepadFaceDown) &&
                          !ImGui::IsMouseDown(ImGuiMouseButton_Left);
        const bool armed = state.armed;

        const auto screen = Frame(LookNow(), ScreenInk(view));
        const auto layout = Arrange(screen);
        Outcome outcome;
        ImVec2 caret{-1, -1};
        float caretSize = screen.size;
        Glass(screen);
        Headings(screen, layout, view);
        if (view.mode == Mode::Hack) {
            caretSize = Hack(screen, layout, view, state, armed, outcome, caret);
        } else {
            const float end = Page(screen, layout, view, caret);
            List(screen, layout, view, state, layout.sideList ? layout.listTop : end + (view.display.empty() ? 0 : 10), armed, outcome, caret);
            Prompt(screen, layout, view, caret);
        }
        Caret(screen, caret, caretSize);

        const int clicked = ButtonHints(view);
        frames::MenuPlate(Caption(fusionhud::i18n::Text("$FusionHUD_Terminal", "Terminal")));
        const auto nav = kit::ReadNav();
        if (clicked == 0 || nav.cancel) outcome.back = true;
        const bool holotape = view.holotape && view.holotapeEnabled;
        if (holotape && (clicked == 1 || fusionhud::keybinds::ImPressed("terminalHolotapeKey")))
            outcome.holotape = true;
        if (armed && nav.accept) outcome.accept = true;
        // The pointer the framework draws over a screen is in the menu color.
        if (auto& io = ImGui::GetIO(); view.color && io.MouseDrawCursor && ImGui::IsMousePosValid()) {
            io.MouseDrawCursor = false;
            fusionui::common::DrawGameCursor(ImGui::GetForegroundDrawList(), io.MousePos, ScreenInk(view), ImGui::GetStyle().MouseCursorScale);
        }
        // A click on the page skips its typing, as the stock stage's MOUSE_UP did.
        if (armed && view.animating && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && clicked < 0) outcome.accept = true;
        return outcome;
    }
}
