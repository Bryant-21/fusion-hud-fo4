#include "fusionhud/HudExtras.h"
#include "fusionui/HudElements.h"
#include "styles/HudWidgets.h"
#include "styles/starfield/Palette.h"
#include "fusionui/fo76/Theme.h"

#include <array>
#include <atomic>
#include <optional>

namespace fusionui::screens::hud {
    using namespace styles::hudDraw;
    using modern::theme::Family;
    namespace hl = core::hudlayout;

    namespace {
        constexpr float kTop = 40, kWidth = 330, kHeight = 62;  // 1080-line units, as the element API takes them

        std::atomic<const FUSIONUI_HudElementsApi*> elementsApi{};
        std::atomic<FUSIONUI_HudElementId> element{};
        std::atomic<ClockCorner> corner{ClockCorner::Off};

        // Each style's own margin to the side of the screen, in 1080-line units.
        constexpr std::array<float, FUSIONUI_HUD_STYLE_COUNT> kMargins{73, 64 * 1.5F, 53 * 1.5F, 75 * 1.5F, 42.5F, 73 * 0.8F};

        Family FamilyNow() { return modern::theme::CurrentAppearance().family; }

        bool Fallout76() {
            const auto family = kit::hud::layout::CurrentFamily();
            return family == hl::Family::Fo76 || family == hl::Family::Fo76Minimal;
        }

        // Fallout 76 Minimal draws its corner pieces smaller. An element of its own gets no style fit, so it takes it here.
        float Fit() { return hl::StyleFit(kit::hud::layout::CurrentFamily(), hl::Id::Quests).scale; }

        // 720-line units, at scale 1.
        struct Look {
            float time, date;        // text sizes
            float gap;               // between the two lines
            float padX = 0, padY = 0;
            float dateAlpha = core::hud::styles::kObjectiveAlpha;
            bool boldDate = false;
        };
        Look LookOf(Family family) {
            switch (family) {
            case Family::Fallout4: return {.time = 24, .date = 16, .gap = 1, .dateAlpha = 0.85F};
            case Family::Fallout3:
            case Family::NewVegas: return {.time = 22, .date = 15, .gap = 5, .padX = 8, .dateAlpha = 1};
            case Family::Skyrim: return {.time = 22, .date = 15, .gap = 7, .dateAlpha = 0.85F};
            case Family::Starfield: return {.time = 20, .date = 12, .gap = 2, .padX = 9, .padY = 5, .dateAlpha = 1, .boldDate = true};
            default: return {.time = 22, .date = 15, .gap = 2};
            }
        }

        // Moves the style's own pieces in this corner under the clock. Returns where it ends, in their units, on the left.
        std::optional<float> Reserve(const FUSIONUI_HudPlacement& at) {
            const auto& display = ImGui::GetIO().DisplaySize;
            const float base = hl::StageScale(display.x, display.y, kit::kFo4Stage.w, kit::kFo4Stage.h);
            constexpr float kCorner = 60;  // moved lower than this, it is the player's to keep clear
            if (at.y / base > kCorner) return std::nullopt;
            const float bottom = (at.y + at.height) / base * (Fallout76() ? 1.5F : 1.0F) / Fit();
            const bool right = at.x + at.width / 2 > display.x / 2;
            common::ContextSlot<core::hud::styles::ClockReservation>().Set(ImGui::GetFrameCount(), right, bottom,
                                                                            core::hud::styles::CornerTop(FamilyNow(), right));
            return right ? std::nullopt : std::optional(bottom);
        }

        void Paint(const Clock& clock, const FUSIONUI_HudPlacement& at, const Look& look, float width, float height, bool right, float alpha) {
            const auto family = FamilyNow();
            // Drawn on whatever stage is up (the HUD's or the layout editor's), at the element's own place and scale.
            const auto corner0 = kit::hud::ScreenToStage({at.x, at.y});
            const float x0 = corner0.x / Scale(), y0 = corner0.y / Scale(), k = at.scale * 1.5F * Fit() / Px(1);
            const auto ink = Fade(at.color, alpha);
            const auto x = [&](float value) { return x0 + (right ? width - value : value) * k; };  // from the corner's side
            const auto y = [&](float value) { return y0 + value * k; };
            const auto align = right ? Align::Right : Align::Left;
            const bool both = !clock.time.empty() && !clock.date.empty();

            auto timeInk = ink, dateInk = Fade(ink, look.dateAlpha);
            if (family == Family::Starfield) {
                timeInk = Fade(styles::starfield::Ink(styles::starfield::kWhite, at.color), at.alpha * alpha);
                dateInk = Fade(styles::starfield::Ink(styles::starfield::kGrey, at.color), at.alpha * alpha);
                Box(x0, y0, width * k, height * k, Fade(modern::theme::SchemeFill(styles::starfield::kBacker), at.alpha * alpha));
            } else if (Fallout76() && fo76::theme::Fo76Inks()) {
                timeInk = Fade(fo76::theme::Gold, at.alpha * alpha);
                dateInk = ink;
            }

            Shadowed([&] {
                float top = look.padY;
                if (!clock.time.empty()) {
                    Text(x(look.padX), y(top), look.time * k, clock.time, timeInk, align, true);
                    top += look.time + 3;
                }
                if (ClassicFamily()) Line(x(1), y(0), x(1), y(height), ink, 2 * k);
                if (family == Family::Skyrim && both) {
                    // Skyrim's dividers are thin and fade out away from where they start.
                    const ImU32 from = Fade(ink, 0.7F), to = ink & ~IM_COL32_A_MASK;
                    const auto a = At(std::min(x(0), x(width)), y(top + look.gap / 2)), b = At(std::max(x(0), x(width)), y(top + look.gap / 2 + 1));
                    kit::Canvas()->AddRectFilledMultiColor(a, b, right ? to : from, right ? from : to, right ? from : to, right ? to : from);
                }
                if (both) top += look.gap;
                Text(x(look.padX), y(top), look.date * k, clock.date, dateInk, align, look.boldDate);
            });
        }

        std::optional<FUSIONUI_HudPlacement> DrawClock(FUSIONUI_HudElementId id, const Clock& clock, float alpha) {
            const auto* api = elementsApi.load();
            if (!api || !id || (clock.time.empty() && clock.date.empty())) return std::nullopt;
            const auto look = LookOf(FamilyNow());
            const bool both = !clock.time.empty() && !clock.date.empty();
            const float width = std::max(TextWidth(look.time, clock.time, true), TextWidth(look.date, clock.date, look.boldDate)) + look.padX * 2;
            const float height = look.padY * 2 + (clock.time.empty() ? 0 : look.time + 3) + (both ? look.gap : 0) + (clock.date.empty() ? 0 : look.date + 3);
            FUSIONUI_HudPlacement at{.size = sizeof(at)};
            const float unit = 1.5F * Fit();
            if (!api->place(id, width * unit, height * unit, &at)) return std::nullopt;
            if (alpha > 0) Paint(clock, at, look, width, height, corner == ClockCorner::Right, alpha);
            return at;
        }

        // The layout editor's sample shows the parts the player has on.
        Clock& LastShown() {
            static Clock clock{.time = "9:47 AM", .date = fusionhud::i18n::Text("$FusionHUD_ClockMonday", "Monday")};
            return clock;
        }
    }

    void SetClockCorner(const FUSIONUI_HudElementsApi* api, ClockCorner wanted) {
        if (!api || corner.exchange(wanted) == wanted) return;
        elementsApi = api;
        if (const auto old = element.exchange(0)) api->remove(old);
        if (wanted == ClockCorner::Off) return;
        const bool right = wanted == ClockCorner::Right;
        std::array<FUSIONUI_HudBox, FUSIONUI_HUD_STYLE_COUNT> boxes{};
        for (std::size_t i = 0; i < boxes.size(); ++i) {
            const float fit = i == FUSIONUI_HUD_STYLE_FO76_MINIMAL ? 0.8F : 1.0F;
            boxes[i] = {.anchor = static_cast<std::uint32_t>(right ? FUSIONUI_HUD_ANCHOR_TOP_RIGHT : FUSIONUI_HUD_ANCHOR_TOP_LEFT),
                        .x = right ? -kMargins[i] : kMargins[i], .y = kTop * fit, .width = kWidth * fit, .height = kHeight * fit};
        }
        // Each corner is an element of its own: an offset the player gave it in one would put it off the screen in the other.
        const FUSIONUI_HudElementDesc desc{
            .size = sizeof(desc),
            .id = right ? "FusionHUD.clock-right" : "FusionHUD.clock-left",
            .label = "$FusionHUD_OptClock",
            .flags = FUSIONUI_HUD_ELEMENT_ALWAYS,  // Fusion HUD itself decides when its pieces show
            .box = boxes[0],
            .styleBoxes = boxes.data(),
            .styleBoxCount = static_cast<std::uint32_t>(boxes.size()),
            .preview = [](void*, FUSIONUI_HudElementId id) { if (const auto at = DrawClock(id, LastShown(), 1)) Reserve(*at); },
        };
        element = api->add(&desc);
    }

    void ClockWidget(const Clock& clock, float alpha) {
        const auto at = DrawClock(element, clock, alpha);
        if (!at) return;
        if (LastShown().time != clock.time || LastShown().date != clock.date) LastShown() = clock;
        if (const auto bottom = Reserve(*at)) ReserveNotice(*bottom);
    }
}
