#include "styles/common/Book.h"
#include "styles/common/MenuParts.h"
#include "hud/UiText.h"

#include <array>

namespace fusionhud::book {
    namespace {
        using namespace menuparts;

        struct PageLook {
            ImU32 paper, ink;  // paper 0 alpha: the style draws its own panel instead
            float width, height, size;
            float top;           // of the text
            std::size_t lead{};  // characters of blank lines `top` stands for
        };

        constexpr float kMargin = 34, kInset = 6;

        PageLook StyleLook(bool note) {
            const auto hud = fusionui::fo76::theme::MenuInk();
            switch (FamilyNow()) {
            case Family::Skyrim: return {IM_COL32(222, 205, 166, 250), IM_COL32(52, 38, 24, 255), note ? 470.0F : 400.0F, 560, 18, kMargin};
            case Family::Starfield: return {0, IM_COL32(232, 236, 240, 255), note ? 480.0F : 420.0F, 540, 17, kMargin};
            case Family::Fallout3:
            case Family::NewVegas: return {0, hud, note ? 520.0F : 420.0F, 520, 17, kMargin};
            default: return {IM_COL32(234, 228, 210, 250), IM_COL32(38, 34, 30, 255), note ? 470.0F : 410.0F, 560, 17, kMargin};
            }
        }

        bool Paper(const PageLook& look) { return look.paper >> IM_COL32_A_SHIFT; }

        PageLook LookNow(const View& view) {
            auto look = StyleLook(view.note);
            if (!Paper(look) || !view.sheet.image) return look;
            // A torn half sheet is wider than tall: the page takes its shape instead of stretching it.
            if (view.sheet.aspect > 0) look.height = std::clamp((look.width - 2 * kInset) / view.sheet.aspect + 2 * kInset, 320.0F, look.height);
            look.top = std::max(kMargin, view.sheet.textTop * look.height);
            // The blank lines a newspaper's text starts with clear the header, which its sheet prints on every page.
            if (view.sheet.textTop > 0) {
                look.lead = std::min(view.text.find_first_not_of(" \t\r\n"), view.text.size());
                const auto blank = view.text.substr(0, look.lead);
                look.top += static_cast<float>(std::max(std::ranges::count(blank, '\r'), std::ranges::count(blank, '\n'))) * (look.size + 5);
            }
            return look;
        }

        std::vector<std::string> Paginate(std::string_view text, const PageLook& look) {
            const float width = look.width - 2 * kMargin, height = look.height - look.top - kMargin - 20;
            // WrappedHeight's line pitch, so a page holds what Wrapped draws.
            const int lines = static_cast<int>(height / (look.size + 5));
            return book::Paginate(text, width, lines, [&](const char* a, const char* b) {
                return TextWidth(look.size, {a, static_cast<std::size_t>(b - a)}, false);
            });
        }

        void Page(float x, float y, const PageLook& look, const Sheet& sheet, std::string_view text, int number, ImU32 hud) {
            frames::Panel(x, y, look.width, look.height, hud);
            const bool paper = Paper(look);
            if (paper && !(sheet.image && sheet.cutout)) Box(x + kInset, y + kInset, look.width - 2 * kInset, look.height - 2 * kInset, look.paper);
            if (paper && sheet.image) {
                kit::Canvas()->AddImage(sheet.image, At(x + kInset, y + kInset), At(x + look.width - kInset, y + look.height - kInset), sheet.topLeft,
                                        sheet.bottomRight, Fade(IM_COL32_WHITE, 1));
            } else if (paper && FamilyNow() == Family::Skyrim) {
                kit::Canvas()->AddRect(At(x + 12, y + 12), At(x + look.width - 12, y + look.height - 12), Fade(look.ink, 0.25F), 0, 0, Px(1));
            }
            // Dark ink on paper takes no shadow; on the style's own panel the text carries the screen's.
            const ShadowScope paperInk(paper ? TextShadow::None : CurrentTextShadow());
            Wrapped(x + kMargin, y + look.top, look.size, look.width - 2 * kMargin, text, look.ink, false, Align::Left);
            Text(x + look.width / 2, y + look.height - kMargin + 4, 13, std::to_string(number), Fade(look.ink, 0.6F), Align::Center, false);
        }
    }

    Request Menu(const View& view, Reader& reader) {
        const auto look = LookNow(view);
        const int family = static_cast<int>(FamilyNow());
        if (reader.source != view.text || reader.family != family || reader.height != look.height || reader.top != look.top) {
            reader.source = view.text;
            reader.family = family;
            reader.height = look.height;
            reader.top = look.top;
            reader.pages = Paginate(std::string_view(view.text).substr(look.lead), look);
            reader.page = std::clamp(reader.page - reader.page % PageStep(view.note), 0, static_cast<int>(reader.pages.size()) - 1);
        }
        const auto hud = fusionui::fo76::theme::MenuInk();
        const int count = static_cast<int>(reader.pages.size());
        const int shown = view.note ? 1 : 2;
        const float gap = view.note ? 0.0F : 8.0F, total = look.width * shown + gap, cx = Width() / 2;
        const float top = std::max(20.0F, (660 - look.height) / 2);
        Box(0, 0, Width(), 720, IM_COL32(0, 0, 0, 110));
        for (int i = 0; i < shown && reader.page + i < count; ++i)
            Page(cx - total / 2 + static_cast<float>(i) * (look.width + gap), top, look, view.sheet, reader.pages[static_cast<std::size_t>(reader.page + i)],
                 reader.page + i + 1, hud);

        const bool previous = CanTurn(reader.page, -1, count, view.note), next = CanTurn(reader.page, 1, count, view.note);
        // BookMenu.as's buttons in its bar's order, with its keys.
        const auto take = fusionhud::i18n::Text("$FusionHUD_Take", "Take"), prev = fusionhud::i18n::Text("$FusionHUD_Prev", "Prev"),
                   nextLabel = fusionhud::i18n::Text("$FusionHUD_Next", "Next"), exitLabel = fusionhud::i18n::Text("$FusionHUD_Exit", "Exit");
        const std::array<fusionui::fo4::Hint, 4> hints{{
            {FUSIONUI_PAD_A, kit::AcceptKeyName(), take.c_str(), view.canTake},
            {FUSIONUI_PAD_LT, "Up", prev.c_str(), previous},
            {FUSIONUI_PAD_RT, "Down", nextLabel.c_str(), next},
            {FUSIONUI_PAD_B, "Tab", exitLabel.c_str()},
        }};
        const int hint = ScreenHints(hints, hud);
        frames::MenuPlate(Caption(fusionhud::i18n::Text(view.note ? "$FusionHUD_Note" : "$FusionHUD_Book", view.note ? "Note" : "Book")));

        const auto nav = kit::ReadNav();
        const float wheel = ImGui::GetIO().MouseWheel;
        const auto pressed = [](std::initializer_list<ImGuiKey> keys) {
            for (const auto key : keys)
                if (ImGui::IsKeyPressed(key)) return true;
            return false;
        };
        if (hint == 3 || nav.cancel) return Request::Exit;
        if (view.canTake && (hint == 0 || pressed({kit::AcceptKey(), ImGuiKey_GamepadFaceDown}))) return Request::Take;
        const bool back = hint == 1 || nav.dx < 0 || nav.dy < 0 || wheel > 0 || pressed({ImGuiKey_PageUp, ImGuiKey_GamepadL2, ImGuiKey_GamepadL1});
        const bool forward = hint == 2 || nav.dx > 0 || nav.dy > 0 || wheel < 0 || pressed({ImGuiKey_PageDown, ImGuiKey_GamepadR2, ImGuiKey_GamepadR1});
        if (back && previous) {
            reader.page = Turn(reader.page, -1, count, view.note);
            return Request::Previous;
        }
        if (forward && next) {
            reader.page = Turn(reader.page, 1, count, view.note);
            return Request::Next;
        }
        return Request::None;
    }
}
