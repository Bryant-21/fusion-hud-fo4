#include "fusionhud/HudExtras.h"
#include "fusionui/HudElements.h"
#include "styles/HudWidgets.h"

#include <array>
#include <atomic>
#include <optional>

namespace fusionui::screens::hud {
    using namespace styles::hudDraw;
    namespace hl = core::hudlayout;

    namespace {
        constexpr float kText = 20, kIcon = 22, kGap = 6;  // 720-line units, at scale 1

        std::atomic<const FUSIONUI_HudElementsApi*> elementsApi{};
        std::atomic<FUSIONUI_HudElementId> element{};

        // An element of its own gets no style fit, so it takes the needs row's.
        float Fit() { return hl::StyleFit(kit::hud::layout::CurrentFamily(), hl::Id::Needs).scale; }

        std::optional<FUSIONUI_HudPlacement> DrawWeight(FUSIONUI_HudElementId id, const CarryWeight& weight, Palette palette, float alpha) {
            const auto* api = elementsApi.load();
            const auto text = fusionhud::hudrules::WeightText(weight.carried, weight.maximum);
            if (!api || !id || text.empty()) return std::nullopt;
            const float width = kIcon + kGap + TextWidth(kText, text, true), height = kIcon + 4;
            FUSIONUI_HudPlacement at{.size = sizeof(at)};
            const float unit = 1.5F * Fit();
            if (!api->place(id, width * unit, height * unit, &at)) return std::nullopt;
            if (alpha <= 0) return at;
            // Drawn on whatever stage is up (the HUD's or the layout editor's), at the element's own place and scale.
            const auto corner = kit::hud::ScreenToStage({at.x, at.y});
            const float x0 = corner.x / Scale(), y0 = corner.y / Scale(), k = at.scale * 1.5F * Fit() / Px(1);
            palette.hud = at.color | IM_COL32_A_MASK;
            const auto ink = Fade(StrainInk(CarryStrain(weight.carried, weight.maximum, weight.warning), palette), at.alpha * alpha);
            Shadowed([&] {
                Icon("item.weight", x0 + kIcon / 2 * k, y0 + height / 2 * k, kIcon * k, ink);
                Text(x0 + width * k, y0 + (height - kText) / 2 * k, kText * k, text, ink, Align::Right, true);
            });
            return at;
        }

        CarryWeight& LastShown() {
            static CarryWeight weight{.carried = 183, .maximum = 250};
            return weight;
        }
    }

    void AddCarryWeightElement(const FUSIONUI_HudElementsApi* api) {
        if (!api || element) return;
        elementsApi = api;
        // Beside each style's bottom-right meters, clear of its ammo, explosives and overheat rows, in 1080-line units
        // from the screen's bottom-right corner. Fallout 4's ammo stack rises with condition and overheat, so its weight
        // sits left of the AP bar instead.
        constexpr std::array<std::array<float, 2>, FUSIONUI_HUD_STYLE_COUNT> kPlaces{{
            {-82, -282},   // Fallout 76
            {-461, -78},   // Fallout 4
            {-62, -282},   // Fallout 3 / New Vegas
            {-181, -165},  // Skyrim
            {-60, -270},   // Starfield
            {-58, -180},   // Fallout 76 Minimal
        }};
        std::array<FUSIONUI_HudBox, FUSIONUI_HUD_STYLE_COUNT> boxes{};
        for (std::size_t i = 0; i < boxes.size(); ++i)
            boxes[i] = {.anchor = FUSIONUI_HUD_ANCHOR_BOTTOM_RIGHT, .x = kPlaces[i][0], .y = kPlaces[i][1], .width = 150, .height = 39};
        const FUSIONUI_HudElementDesc desc{
            .size = sizeof(desc),
            .id = "FusionHUD.carry_weight",
            .label = "$FusionHUD_OptCarryWeight",
            .flags = FUSIONUI_HUD_ELEMENT_ALWAYS,  // Fusion HUD itself decides when its pieces show
            .box = boxes[1],
            .styleBoxes = boxes.data(),
            .styleBoxCount = static_cast<std::uint32_t>(boxes.size()),
            .preview = [](void*, FUSIONUI_HudElementId id) { DrawWeight(id, LastShown(), Palette{}, 1); },
        };
        element = api->add(&desc);
    }

    void CarryWeightWidget(const CarryWeight& weight, const Palette& palette, float alpha) {
        if (DrawWeight(element, weight, palette, alpha)) LastShown() = weight;
    }
}
