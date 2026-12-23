#include "fusionhud/HudExtras.h"
#include "fusionui/HudElements.h"
#include "styles/HudWidgets.h"

#include <algorithm>
#include <atomic>
#include <format>
#include <optional>

namespace fusionui::screens::hud {
    using namespace styles::hudDraw;
    namespace hl = core::hudlayout;

    namespace {
        constexpr float kText = 20, kRow = 26, kWidth = 170;  // 720-line units, at scale 1

        std::atomic<const FUSIONUI_HudElementsApi*> elementsApi{};
        std::atomic<FUSIONUI_HudElementId> element{};

        // An element of its own gets no style fit, so it takes the needs row's, as the carry weight does.
        float Fit() { return hl::StyleFit(kit::hud::layout::CurrentFamily(), hl::Id::Needs).scale; }

        std::optional<FUSIONUI_HudPlacement> DrawRows(FUSIONUI_HudElementId id, const DeathTracker& tracker, float alpha) {
            const auto* api = elementsApi.load();
            if (!api || !id || tracker.rows.empty()) return std::nullopt;
            float width = 0;
            for (const auto& row : tracker.rows) width = std::max(width, TextWidth(kText, row, true));
            const float height = kRow * static_cast<float>(tracker.rows.size());
            FUSIONUI_HudPlacement at{.size = sizeof(at)};
            const float unit = 1.5F * Fit();
            if (!api->place(id, width * unit, height * unit, &at)) return std::nullopt;
            if (alpha <= 0) return at;
            // Drawn on whatever stage is up (the HUD's or the layout editor's), at the element's own place and scale.
            const auto corner = kit::hud::ScreenToStage({at.x, at.y});
            const float x0 = corner.x / Scale(), y0 = corner.y / Scale(), k = at.scale * 1.5F * Fit() / Px(1);
            const auto ink = Fade(at.color | IM_COL32_A_MASK, at.alpha * alpha);
            Shadowed([&] {
                for (std::size_t i = 0; i < tracker.rows.size(); ++i)
                    Text(x0, y0 + (kRow * static_cast<float>(i) + (kRow - kText) / 2) * k, kText * k, tracker.rows[i], ink, Align::Left, true);
            });
            return at;
        }

        std::string Sample(std::string_view key, std::string_view english, int count) {
            return std::vformat(fusionhud::i18n::Text(key, english), std::make_format_args(count));
        }

        DeathTracker& LastShown() {
            static DeathTracker tracker{.rows = {Sample("$FusionHUD_DeathTrackerKnockdowns", "Knocked down: {}", 3),
                                                 Sample("$FusionHUD_DeathTrackerDeaths", "Deaths: {}", 1)}};
            return tracker;
        }
    }

    void SetDeathTrackerElement(const FUSIONUI_HudElementsApi* api, bool shown) {
        if (!api || shown == (element != 0)) return;
        elementsApi = api;
        if (!shown) {
            api->remove(element.exchange(0));
            return;
        }
        const FUSIONUI_HudElementDesc desc{
            .size = sizeof(desc),
            .id = "FusionHUD.death_tracker",
            .label = "$FusionHUD_OptDeathTracker",
            .flags = FUSIONUI_HUD_ELEMENT_ALWAYS,  // Fusion HUD itself decides when its pieces show
            // Left edge, mid-screen, where no HUD style draws.
            .box = {.anchor = FUSIONUI_HUD_ANCHOR_LEFT, .x = 40, .y = 0, .width = kWidth * 1.5F, .height = kRow * 2 * 1.5F},
            .preview = [](void*, FUSIONUI_HudElementId id) { DrawRows(id, LastShown(), 1); },
        };
        element = api->add(&desc);
    }

    void DeathTrackerWidget(const DeathTracker& tracker, float alpha) {
        if (DrawRows(element, tracker, alpha)) LastShown() = tracker;
    }
}
