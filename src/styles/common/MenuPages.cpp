#include "styles/common/MenuPages.h"
#include "styles/common/MenuParts.h"
#include "hud/UiText.h"
#include "lockterm/core/LockTerm.h"

#include <algorithm>

namespace fusionhud::menupages {
    using namespace menuparts;

    namespace {
        int g_first{};  // render thread

        struct Look {
            Rect list, detail;
            float pitch, font, title, body;
        };

        // FO4's MainMenu.swf: HelpPanel_mc / InstalledContentPanel_mc (292, 204) stack twelve 26-tall entries from y 228
        // (HelpList at 304, 130.2 wide; InstalledContentList at 144.95, 289.3 wide) in a bracket box down to y 597.7; the
        // topic box is (456.35, 204) 531.4 x 394, its bold 19 title at (24.25, 28) and its bold 19 text at (24, 75), 485 wide.
        Rect Fo4ListBox(bool wide) { return wide ? Rect{132.95F, 204, 318, 393.7F} : Rect{292, 204, 159, 393.7F}; }

        Look LookNow(bool wide) {
            const float w = Width();
            switch (FamilyNow()) {
            case Family::Fallout4:
                return {wide ? Rect{144.95F, 228, 289.3F, 12 * 26} : Rect{304, 228, 130.2F, 12 * 26}, {456.35F, 204, 531.4F, 394}, 26, 19, 19, 19};
            case Family::Skyrim: return {{167, 159, 330, 460}, {540, 159, w - 700, 460}, 40, 22, 28, 20};
            case Family::Starfield: return {{93, 97, 330, 520}, {450, 97, w - 543, 520}, 30, 18, 24, 16};
            case Family::Fallout3:
            case Family::NewVegas: return {{60, 100, 330, 520}, {410, 100, w - 470, 520}, 40, 19, 22, 17};
            default: return {{120, 160, 310, 460}, {450, 160, w - 570, 460}, 32, 19, 24, 17};
            }
        }

        void Arrow(float x, float y, bool up, ImU32 ink) {
            const float s = up ? -1.0F : 1.0F;
            kit::Canvas()->AddTriangleFilled(At(x - 6, y), At(x + 6, y), At(x, y + s * 8), ink);
        }
    }

    TopicsResult DrawTopics(const Topics& topics) {
        const bool fo4 = FamilyNow() == Family::Fallout4;
        Anchor(fo4 ? Edge::Center : Edge::Left);
        const auto ink = fusionui::fo76::theme::MenuInk();
        const auto look = LookNow(topics.wideList);
        const auto frame = fo4 ? Fo4ListBox(topics.wideList) : Rect{look.list.x - 10, look.list.y - 10, look.list.width + 20, look.list.height + 20};
        // The engine shades the Help list's background; the installed-content (add-ons) list it leaves bare.
        frames::Panel(frame.x, frame.y, frame.width, frame.height, ink, fo4 && !topics.wideList);
        const auto& list = look.list;
        const auto& box = look.detail;
        TopicsResult result;

        const int count = static_cast<int>(topics.rows.size());
        const int visible = std::max(1, static_cast<int>(list.height / look.pitch));
        // Scrolls only when the selection leaves the list, so the row under the mouse stays put once the pointer selects it.
        const int first = g_first = lockterm::ListFirst(g_first, topics.selected, count, visible);
        const bool mouseMoved = ImGui::GetIO().MouseDelta.x != 0 || ImGui::GetIO().MouseDelta.y != 0;
        kit::Canvas()->PushClipRect(At(list.x, list.y), At(list.x + list.width, list.y + list.height), true);
        for (int i = first; i < count && i < first + visible; ++i) {
            const auto& row = topics.rows[static_cast<std::size_t>(i)];
            const Rect rect{list.x, list.y + static_cast<float>(i - first) * look.pitch, list.width, look.pitch - (fo4 ? 0.0F : 2.0F)};
            if (mouseMoved && Hover(rect)) result.hovered = i;
            const bool selected = i == topics.selected;
            if (selected) Highlight(rect, row.dim ? Fade(ink, 0.5F) : ink);
            const auto color = selected ? OnHighlight(ink) : Fade(ink, row.dim ? 0.45F : 1.0F);
            const bool bold = FamilyNow() == Family::Skyrim && selected;
            Text(rect.x + 12, TextTop(rect.y, rect.height, look.font, bold), look.font, Caption(row.label), color, Align::Left, bold, rect.width - 24);
        }
        kit::Canvas()->PopClipRect();
        if (count == 0 && !topics.empty.empty())
            Text(list.x + 12, list.y + 8, look.font, Caption(topics.empty), Fade(ink, 0.6F), Align::Left, false, list.width - 24);
        if (first > 0) Arrow(list.x + list.width / 2, list.y - 6, true, ink);
        if (first + visible < count) Arrow(list.x + list.width / 2, list.y + list.height + 4, false, ink);

        const float titleHeight = Classic() ? 26.0F : 52.0F;
        const float header = titleHeight + (topics.note.empty() ? 0.0F : look.body + 10) + 16;
        float y = frames::TitledPanel(box.x, box.y, box.width, topics.body.empty() ? header : box.height, topics.title, ink, fo4 && !topics.wideList);
        if (!topics.note.empty()) {
            Text(box.x + 24, TextTop(y, look.body + 4, look.body, false), look.body, Caption(topics.note), Fade(ink, topics.noteDim ? 0.6F : 1.0F), Align::Left, false, box.width - 48);
            y += look.body + 10;
        }
        if (fo4) {
            y = box.y + 77;
        } else {
            Line(box.x + 16, y, box.x + box.width - 16, y, Fade(ink, 0.5F));
            y += 10;
        }
        const float viewHeight = fo4 ? 258.0F : box.y + box.height - 12 - y, textWidth = fo4 ? 481.0F : box.width - 52;
        const float bodyHeight = WrappedHeight(look.body, textWidth, topics.body);
        const float range = std::max(0.0F, bodyHeight - viewHeight);
        const float offset = std::clamp(topics.scroll, 0.0F, 1.0F) * range;
        kit::Canvas()->PushClipRect(At(box.x, y), At(box.x + box.width, y + viewHeight), true);
        Wrapped(box.x + (fo4 ? 26.0F : 20.0F), y - offset, look.body, textWidth, topics.body, ink, fo4, Align::Left);
        kit::Canvas()->PopClipRect();
        if (offset > 1) Arrow(box.x + box.width - 20, y + 4, true, ink);
        if (offset < range - 1) Arrow(box.x + box.width - 20, y + viewHeight - 12, false, ink);
        using Kind = Topics::Kind;
        frames::MenuPlate(Caption(topics.kind == Kind::InstalledContent ? fusionhud::i18n::Text("$FusionHUD_InstalledContent", "Installed Content")
                                  : topics.kind == Kind::AddOns         ? fusionhud::i18n::Text("$FusionHUD_AddOns", "Add-ons")
                                                                        : fusionhud::i18n::Text("$FusionHUD_Help", "Help")));
        return result;
    }

    void DrawCredits(const Credits& credits) {
        if (!credits.text || credits.text->lines.empty()) return;
        Anchor(Edge::Left);
        const auto ink = fusionui::fo76::theme::MenuInk();
        frames::MenuPlate(Caption(fusionhud::i18n::Text("$FusionHUD_Credits", "Credits")));
        const auto& text = *credits.text;
        const auto family = FamilyNow();
        const float font = family == Family::Skyrim ? 22.0F : 18.0F, heading = font * 1.2F, pitch = font + 6;
        // The stock window starts at the hint bar and its lines fade in over the 60 above the start, then stay opaque.
        constexpr float kBottom = 650, kFadeIn = 60, kTop = -40;
        const float centre = Width() / 2;
        const float rollAtBottom = menus::CreditsHeightAt(text, credits.position);
        const float topRoll = rollAtBottom - (kBottom - kTop) / pitch;
        for (std::size_t i = menus::CreditsFirstShown(text, topRoll); i < text.lines.size(); ++i) {
            const float y = kBottom - (rollAtBottom - text.starts[i]) * pitch;
            if (y > kBottom) break;
            const float height = text.Weight(i) * pitch;
            const float alpha = std::clamp((kBottom - 10 - (y + height)) / kFadeIn, 0.0F, 1.0F);
            if (text.lines[i].empty() || alpha <= 0) continue;
            const bool title = i == 0, section = menus::CreditsHeading(text.lines[i]);
            const float size = title ? font * 2.2F : section ? heading : font;
            const auto color = Fade(section || title ? ink : Fade(ink, 0.85F), alpha);
            const bool bold = section || title;
            const float top = title ? TextTop(y, height, size, bold) : TextTop(y, pitch, size, bold);
            Text(centre, top, size, bold ? Caption(text.lines[i]) : text.lines[i], color, Align::Center, bold,
                 Width() - 160, Family::Starfield == family && section ? 2.0F : 0.0F);
            if (section && !title && family == Family::Skyrim) {
                Line(centre - 90, y + pitch + 4, centre + 90, y + pitch + 4, Fade(ink, 0.6F * alpha));
                frames::Diamond(centre, y + pitch + 4, 3, Fade(ink, alpha));
            }
        }
    }
}
