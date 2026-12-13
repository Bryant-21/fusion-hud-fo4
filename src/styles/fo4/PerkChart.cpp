// Ports levelupmenu.swf (LevelUpMenu.as, PerkGrid.as). The poster zooms between the whole width (0.625) and full size (1).
#include "styles/common/PerkParts.h"
#include "fusionui/FusionUI.h"
#include "hud/UiText.h"

namespace fusionhud::perks::parts {
    namespace {
        constexpr ImU32 kYellow = IM_COL32(254, 234, 48, 255), kHeaderYellow = IM_COL32(255, 247, 151, 255);
        constexpr ImU32 kLineArt = IM_COL32(34, 34, 34, 255);        // a mod's white line-art SWF, inked dark on the poster
        constexpr float kWheelStep = 0.05F, kZoomPerSecond = 0.75F;

        // SelectionRect / BSBracketClip "horizontal".
        void Brackets(Rect box, ImU32 ink) {
            for (const float y : {box.y, box.y + box.height}) {
                const float tick = y == box.y ? 6.0F : -6.0F;
                Line(box.x, y, box.x + box.width, y, ink, 1.5F);
                Line(box.x, y, box.x, y + tick, ink, 1.5F);
                Line(box.x + box.width, y, box.x + box.width, y + tick, ink, 1.5F);
            }
        }

        // PerkRankStar / SPECIALStar; on offer it blinks white.
        void PosterStar(float cx, float cy, float radius, Star star) {
            StarGlyph(cx, cy, radius * 1.18F, Star::Full, IM_COL32_BLACK);
            StarGlyph(cx, cy, radius, Star::Full, star == Star::Available ? IM_COL32_WHITE : kYellow);
            if (star == Star::Available) StarGlyph(cx, cy, radius, Star::Available, kYellow);
        }

        std::string Upper(std::string text) {
            // ASCII only: std::toupper follows the C locale, which another plugin can set to a code page that rewrites UTF-8.
            for (auto& c : text)
                if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
            return text;
        }

        Rect ToRect(const std::array<float, 4>& box) { return {box[0], box[1], box[2], box[3]}; }

        // The view in stage units: the whole display, so an ultrawide one shows more of a zoomed poster.
        GridView::Bounds PosterView() {
            const auto origin = At(0, 0);
            const float unit = Px(1);
            const auto& display = ImGui::GetIO().DisplaySize;
            return {-origin.x / unit, -origin.y / unit, (display.x - origin.x) / unit, (display.y - origin.y) / unit};
        }

        void PosterStandIn(const GridView& grid, int rows, float contentH) {
            const auto whole = grid.Place({0, 0, poster::kWidth, contentH});
            Box(whole[0], whole[1], whole[2], whole[3], IM_COL32(66, 74, 78, 255));
            const auto sky = grid.Place({0, 0, poster::kWidth, 230});
            Box(sky[0], sky[1], sky[2], sky[3], IM_COL32(96, 72, 46, 255));
            for (int row = 0; row < rows; ++row) {
                const auto band = grid.Place({poster::kColumnX[0] - 20, poster::CellBox({row, 0})[1] - 14, 1700, poster::kCellH + 26});
                Box(band[0], band[1], band[2], band[3], IM_COL32(176, 182, 180, 255));
                Box(band[0], band[1] + band[3] - 6 * grid.scale, band[2], 6 * grid.scale, IM_COL32(222, 214, 180, 255));
            }
        }

        // PerkGrid.ZoomGrid / MoveGrid: the mouse zooms about its pointer, the pad and keys about the selection.
        bool Camera(Frame& f, const GridView::Bounds& view, float contentH, float selectionX, float selectionY) {
            auto& grid = f.state.grid;
            const auto& io = ImGui::GetIO();
            const auto origin = At(0, 0);
            const float unit = Px(1), dt = io.DeltaTime;
            const float mouseX = (io.MousePos.x - origin.x) / unit, mouseY = (io.MousePos.y - origin.y) / unit;
            bool zoomed = false;
            if (io.MouseWheel != 0) zoomed |= grid.Zoom(io.MouseWheel * kWheelStep, mouseX, mouseY, view, contentH);
            const auto analog = [](ImGuiKey key) { return ImGui::GetIO().KeysData[key - ImGuiKey_NamedKey_BEGIN].AnalogValue; };
            float held = analog(ImGuiKey_GamepadRStickUp) - analog(ImGuiKey_GamepadRStickDown) + analog(ImGuiKey_GamepadR2) -
                         analog(ImGuiKey_GamepadL2);
            if (ImGui::IsKeyDown(ImGuiKey_PageUp)) held += 1;
            if (ImGui::IsKeyDown(ImGuiKey_PageDown)) held -= 1;
            if (held != 0) zoomed |= grid.Zoom(std::clamp(held, -1.0F, 1.0F) * kZoomPerSecond * dt, selectionX, selectionY, view, contentH);
            if (ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
                if (io.MouseDelta.x != 0 || io.MouseDelta.y != 0) grid.Pan(io.MouseDelta.x / unit, io.MouseDelta.y / unit, view, contentH);
            } else if (ImGui::IsMousePosValid() && fusionui::ActiveDevice() != fusionui::Device::Gamepad) {
                const auto [dx, dy] = GridView::EdgeScroll(mouseX, mouseY, view);
                if (dx != 0 || dy != 0) grid.Pan(dx * dt * 60, dy * dt * 60, view, contentH);
            }
            return zoomed;
        }

        // PerkInfo_mc (LevelUpMenu.UpdateSelectionText).
        struct Card {
            float width{}, height{}, starsY{};
        };
        constexpr float kCardX = 636, kTextWidth = 748;
        Card Measure(const Info& info) {
            Card card;
            const float first = std::min(TextWidth(20, info.text, false), kTextWidth);
            card.width = std::max({first, TextWidth(26, info.name, false), static_cast<float>(info.stars) * 22.5F}) + 100;
            card.starsY = 36 + WrappedHeight(20, kTextWidth, info.text) + 4;
            card.height = card.starsY + 68.75F;
            return card;
        }
        void InfoCard(const Info& info, const Card& card, float top, ImU32 ink) {
            const float x = kCardX - card.width / 2;
            frames::Panel(x, top, card.width, card.height, ink, true);
            Text(kCardX, top + 4.25F, 26, Upper(info.name), ink, Align::Center, false, card.width - 20);
            Wrapped(kCardX, top + 36, 20, kTextWidth, info.text, ink, false, Align::Center);
            const float stars = top + card.starsY;
            for (int i = 0; i < info.stars; ++i)
                StarGlyph(kCardX + (static_cast<float>(i) - (info.stars - 1) / 2.0F) * 22.5F, stars + 9.5F, 9, StarAt(i, info.filled, info.starOnOffer, 1), ink);
            if (!info.notice.empty()) Text(kCardX, stars + 35, 22, info.notice, ink, Align::Center, false, kTextWidth);
            else Text(kCardX, stars + 43, 16, info.requirements, ink, Align::Center, false, 300);
        }

    }

    void Fo4Chart(Frame& f) {
        const auto ink = f.ink;
        const auto& chart = f.view.chart;
        const int rows = static_cast<int>(chart.rows.size());
        const float contentH = poster::ContentHeight(std::max(rows, 1));
        const auto view = PosterView();
        auto& grid = f.state.grid;
        f.Backdrop(IM_COL32(0, 0, 0, 255));

        // onTexturesFinishedLoading.
        if (!f.state.gridPlaced) {
            grid = {};
            grid.y = grid.goalY = 1e9F;
            grid.Clamp(view, contentH);
            f.state.gridPlaced = true;
        }
        const auto selectionBox = poster::CellBox(f.state.cursor);
        if (!f.state.confirming) {
            const auto anchor = grid.Place(selectionBox);
            if (Camera(f, view, contentH, anchor[0] + anchor[2] / 2, anchor[1] + anchor[3] / 2) && ImGui::GetTime() >= f.state.zoomSoundAt) {
                f.sound = "UIPipBoyMapZoom";
                f.state.zoomSoundAt = ImGui::GetTime() + 0.25;
            }
            if (const auto from = f.state.steppedFrom) grid.Follow(f.state.cursor, rows, from->row != f.state.cursor.row, view, contentH);
        }
        grid.Ease(ImGui::GetIO().DeltaTime);
        grid.Clamp(view, contentH);
        const float s = grid.scale;
        const auto selected = grid.Place(selectionBox);

        f.Poster(ToRect(grid.Place({0, 0, poster::kWidth, poster::kHeight})));
        if (f.view.preview) PosterStandIn(grid, rows, contentH);
        // SelectionRect: 230 x 160.
        const auto shade = ToRect(grid.Place({selectionBox[0], selectionBox[1], 230, 160}));
        if (f.selected) f.Shade(shade, IM_COL32(0x33, 0x33, 0x33, 89));

        for (int row = 0; row < rows; ++row) {
            for (int col = 0; col < kSpecials; ++col) {
                const auto* entry = chart.At({row, col});
                if (!entry) continue;
                const auto box = poster::CellBox({row, col});
                const auto cell = ToRect(grid.Place(box));
                f.Place({row, col}, cell);
                if (cell.x + cell.width < view[0] || cell.x > view[2] || cell.y + cell.height < view[1] || cell.y > view[3]) continue;
                f.Art(*entry, cell, kLineArt);
                const ShadowScope plain(TextShadow::None);
                if (row == 0) {
                    // Header_mc.
                    const float hx = grid.x + poster::kHeaderX[static_cast<std::size_t>(col)] * s, hy = grid.y + poster::kHeaderNameY * s;
                    const auto name = Upper(entry->name);
                    Text(hx - 2.35F * s, hy - 2.15F * s, 26 * s, name, IM_COL32_BLACK, Align::Center, false, 220 * s);
                    Text(hx, hy, 26 * s, name, kHeaderYellow, Align::Center, false, 220 * s);
                    const int value = std::min(entry->displayRank, 10);
                    for (int i = 0; i < value; ++i)
                        PosterStar(hx + (static_cast<float>(i) - (value - 1) / 2.0F) * 17.5F * s, grid.y + (poster::kHeaderStarsY + 8) * s, 7.5F * s,
                                   Star::Full);
                } else if (GridStars(*entry)) {
                    // StarHolder_r_c: PerkRankStar at 0.55, 40 apart.
                    for (int i = 0; i < entry->displayMaxRank; ++i)
                        if (const auto star = GridStarAt(*entry, i, f.view.points); star != Star::Empty)
                            PosterStar(grid.x + (box[0] + 6.5F + 11 + 22 * static_cast<float>(i)) * s, grid.y + (box[1] + 2 + 10.4F) * s, 10 * s, star);
                }
            }
        }
        if (f.selected) Brackets(shade, ink);

        const auto info = InfoOf(f);
        if (f.selected) {
            const auto card = Measure(info);
            const float top = InfoOnTop(selected[1] + 78 * s) ? 45.0F : 612.0F - card.height;
            InfoCard(info, card, top, ink);
            f.Cover({kCardX - card.width / 2, top, card.width, card.height});
        }

        // XPMeterHolder_mc, lifted above the screen's hint bar, which can run as wide as the stage once providers add hints.
        constexpr float kBoxY = 619;
        frames::Panel(50, kBoxY, 240, 46, ink, true);
        Text(57, TextTop(kBoxY, 26, 20, false), 20, std::format("{} {}", Upper(f.view.texts.level), f.view.level), ink, Align::Left, false);
        frames::Bar(58.5F, kBoxY + 26.4F, 218, 11, f.view.xp, ink);
        // Not in the stock movie, which shows the points only in CHOOSE (N).
        frames::Panel(990, kBoxY, 240, 46, ink, true);
        Text(1110, TextTop(kBoxY, 46, 20, false), 20, std::format("{}  {}", Upper(fusionhud::i18n::Text("$FusionHUD_PerkPoints", "Perk Points")), f.view.points), ink, Align::Center, false);
        f.Cover({50, kBoxY, 240, 46});
        f.Cover({990, kBoxY, 240, 46});
        f.Cover({0, 668, 1280, 52});
        f.hint = HintBar(f, ink);
    }
}
