#include "styles/common/Overlays.h"
#include "styles/HudWidgets.h"
#include "hud/UiText.h"
#include "styles/starfield/Palette.h"
#include "core/FusionCoreRules.h"

namespace fusionui::styles::overlays {
    namespace {
        using namespace hudDraw;
        using modern::theme::Family;
        Family FamilyNow() { return modern::theme::CurrentAppearance().family; }

        std::string_view Art(std::string_view fo4, std::string_view skyrim, std::string_view starfield, std::string_view fo3,
                             std::string_view fnv) {
            switch (FamilyNow()) {
            case Family::Skyrim: return skyrim;
            case Family::Starfield: return starfield;
            case Family::Fallout3: return fo3;
            case Family::NewVegas: return fnv;
            default: return fo4;
            }
        }

        // Per-game pack art by its own key (DrawGame only maps the shared keys).
        void PackIcon(std::string_view key, float x, float y, float size, ImU32 color) { icons::Draw(kit::Canvas(), key, At(x, y), Px(size), color); }

        // styles/fo4/Hud.cpp FieldTop.
        float FieldTop(float y0, float size) { return y0 + 2 - (0.5F + 0.045F * size); }
    }

    void FatigueGain(const FatigueWarning& fatigue, const Palette& palette, float alpha) {
        Shadowed([&] {
            Anchor(Edge::Right);
            const auto warning = Fade(WarningInk(palette), alpha * fatigue.alpha);
            const auto art = Art("fo4.pipboy.rest", "skyrim.tales.sleep", "starfield.tales.sleep", "fo3.tales.sleep", "fo3.tales.sleep");
            const auto label = fusionhud::i18n::Text("$FusionHUD_FatigueGain", "+FATIGUE");
            switch (FamilyNow()) {
            case Family::Fallout4:
                // FatigueHead_mc (33 x 44 at 943, 616) and FatigueWarning_tf's bold 32 "+FATIGUE", over the AP bar's left half.
                PackIcon(art, 959.5F, 638, 40, warning);
                Text(981.2F, FieldTop(610, 32), 32, label, warning, Align::Left, true);
                break;
            case Family::Skyrim:
                PackIcon(art, 884, 652, 16, warning);
                Text(895, 644, 14, label, warning, Align::Left, false);
                break;
            case Family::Starfield:
                Text(1236, 556, 11, label, warning, Align::Right, true, 0, 0.2F);
                PackIcon(art, 1236 - TextWidth(11, label, true, 0.2F) - 10, 563, 14, warning);
                break;
            default:
                // Atop the hardcore column (HEAT 539, FERAL 556, FOOD / H2O 570).
                Text(956, 521, 15, label, warning);
                break;
            }
        });
    }

    void FlashlightIndicator(const Flashlight& light, const Palette& palette, float alpha) {
        Shadowed([&] {
            Anchor(Edge::Right);
            const auto ink = Fade(palette.hud, alpha * light.alpha);
            const auto art = Art("fo4.hud.flashlight", "skyrim.tales.lamp", "starfield.tales.lamp", "fo3.tales.lamp", "fo3.tales.lamp");
            switch (FamilyNow()) {
            case Family::Fallout4:
                // FlashLightWidget_mc: a 44-unit shaded square (1172, 406.5) round the 36.5-unit lamp.
                Fo4Shaded(1172, 406.5F, 1216, 450.5F, ink);
                PackIcon(art, 1194, 428.5F, 36.5F, ink);
                break;
            case Family::Skyrim: PackIcon(art, 1181, 537, 20, ink); break;
            case Family::Starfield: PackIcon(art, 1228, 532, 16, ink); break;
            default: PackIcon(art, 1230, 528, 18, ink); break;
            }
        });
    }

    void FusionCoreGauge(const FusionCore& core, const Palette& palette, float alpha) {
        namespace fc = fusionhud::fusioncore;
        Shadowed([&] {
            Anchor(Edge::Right);
            const auto ink = Fade(palette.hud, alpha);
            const auto warning = Fade(WarningInk(palette), alpha);
            const bool empty = fc::Empty(core.charge);
            const auto [right, top, icon] = [&]() -> std::tuple<float, float, float> {
                switch (FamilyNow()) {
                case Family::Fallout4: return {1216, 424, 20};
                case Family::Skyrim: return {1150, 536, 20};
                case Family::Starfield: return {1236, 490, 18};
                default: return {1236, 494, 18};
                }
            }();
            constexpr float kSize = 14, kMeter = 96;
            const auto count = fc::Count(core.cores);
            const auto percent = fc::Percent(core.charge);
            Text(right, top, kSize, count, ink, Align::Right, true);
            float x = right - TextWidth(kSize, count, true) - 10;
            Text(x, top, kSize, percent, empty ? warning : ink, Align::Right, true);
            x -= TextWidth(kSize, "100%", true) + 8;
            Meter(x - kMeter, top + 6, kMeter, 6, core.charge, ink);
            Icon(fc::kIcon, x - kMeter - 8 - icon / 2, top + 9, icon, ink);
            if (empty) Text(right, top - 18, 13, fusionhud::i18n::Text("$FusionHUD_FusionCoreEmpty", "FUSION CORE EMPTY"), warning, Align::Right, true);
        });
    }

    // hudmessagesmenu TutorialTip, centred at the top: a grey icon tile (TipIconBox_mc) holding a ringed "!", and beside
    // it TipTextBox_mc's dark plate with TipText_tf ($MAIN_Font_Bold 22, #B7B7B7, caps, 371 wide), 448 wide in all and
    // 50 tall, a line taller per extra line.
    void StarfieldTip(const Tutorial& tutorial, const Palette& palette, float alpha) {
        namespace sf = starfield;
        Anchor(Edge::Center);
        constexpr float kTotal = 448 / 1.5F, kLeft = 640 - kTotal / 2, kTop = 41.3F, kTile = 32, kText = 44.3F, kWidth = 371 / 1.5F;
        constexpr float kSize = 22 / 1.5F, kPitch = kSize + 5;
        const float a = alpha * tutorial.alpha;
        const auto text = sf::Upper(tutorial.text);
        const float rows = std::max(1.0F, std::round(PadWrappedHeight(kSize, kWidth, text, true) / (kSize + 5)));
        const float height = 50 / 1.5F + (rows - 1) * kPitch;
        Box(kLeft, kTop, kTile, height, Fade(sf::Ink(sf::kGrey, palette.hud), a));
        Box(kLeft + kTile + 1, kTop, kTotal - kTile - 1, height, Fade(fusionui::modern::theme::SchemeFill(IM_COL32_BLACK), a * 0.5F));
        const auto mark = Fade(sf::kInkOnLight, a);
        const ImVec2 centre = At(kLeft + kTile / 2, kTop + 50 / 3.0F);
        kit::Canvas()->AddCircle(centre, Px(10.5F), mark, 32, Px(1));
        Line(kLeft + kTile / 2, kTop + 50 / 3.0F - 5.5F, kLeft + kTile / 2, kTop + 50 / 3.0F + 1.5F, mark, 1.6F);
        kit::Canvas()->AddCircleFilled(At(kLeft + kTile / 2, kTop + 50 / 3.0F + 4.5F), Px(1), mark);
        const float y = kTop + (50 / 1.5F - kSize * core::styles::FontEm(Family::Starfield, true)) / 2;
        PadWrapped(kLeft + kText, y, kSize, kWidth, text, Fade(sf::Ink(sf::kGrey, palette.hud), a), true, Align::Left);
    }

    void TutorialPopup(const Tutorial& tutorial, const Palette& palette, float alpha) {
        if (FamilyNow() == Family::Starfield) return StarfieldTip(tutorial, palette, alpha);
        const bool fo4 = FamilyNow() == Family::Fallout4;
        const float top = NoticeTop(core::hud::styles::Notices(FamilyNow()).messages);
        const bool classic = FamilyNow() == Family::Fallout3 || FamilyNow() == Family::NewVegas;
        const float x = fo4 ? 71.0F : classic ? 53.0F : 45.0F, head = fo4 ? 63.0F : 40.0F, gap = fo4 ? 82.0F : 50.0F;
        const float width = fo4 ? 248.0F : 320.0F, size = fo4 ? 19.0F : 15.0F;
        const float height = std::max(head, PadWrappedHeight(size, width, tutorial.text, false)) + 4;
        Shadowed([&] {
            Anchor(Edge::Left);
            const auto ink = Fade(palette.hud, alpha * tutorial.alpha);
            if (fo4) Fo4BracketBox(x - 6, top - 2, x + gap + width + 6, top + height + 2, ink);
            static constexpr std::array<std::string_view, 3> kFaces{"fnv.message.vaultboy.thinking", "fnv.message.vaultboy.neutral",
                                                                     "fnv.message.vaultboy.very_happy"};
            // hudmenu.swf's TutorialHeads_mc Head_00 to Head_02, the one TutorialText.SetText picked.
            static constexpr std::array<std::string_view, 3> kFo4Heads{"fo4.hud.tutorial.head0", "fo4.hud.tutorial.head1", "fo4.hud.tutorial.head2"};
            const auto pick = static_cast<std::size_t>(std::clamp(tutorial.head, 0, 2));
            const auto face = Art(kFo4Heads[pick], "skyrim.tales.book", "starfield.tales.book", "fo3.tales.person", kFaces[pick]);
            PackIcon(face, x + head / 2, top + head / 2, head, ink);
            PadWrapped(x + gap, top, size, width, tutorial.text, ink, false, Align::Left);
        });
        ReserveNotice(top + height + 8);
    }

}
