#include "styles/common/LoadScreen.h"
#include "styles/common/MenuParts.h"
#include "core/MainMenuLayout.h"
#include "core/MenuStyles.h"
#include "fusionui/fo76/Theme.h"
#include "hud/UiText.h"

#include <cmath>
#include <numbers>

// Each game's LoadingMenu in FO4's 720-line units (1080-line layouts divided by 1.5). Positions come from FO4 and
// Starfield's loadingmenu.swf, Skyrim's AS2 loadingmenu.swf, and FO3 / New Vegas' loading_menu.xml (laid out in code
// there, so its proportions: margins, right-hand level column, tip band).
namespace fusionhud::loadscreen {
    namespace {
        using namespace menuparts;
        constexpr float kPi = std::numbers::pi_v<float>;

        // The tip wrapped by the width Text() draws at (ImGui's own wrap measured a different font in game and ran the
        // tip through the LOADING panel), shrunk down to `minSize` to fit `height`, then cut with "...".
        loading::FittedTip Fit(std::string_view text, float width, float height, float size, float minSize, bool bold) {
            return loading::FitTip(text, width, height, size, minSize,
                                   [bold](std::string_view line, float at) { return TextWidth(at, line, bold); });
        }

        void DrawTip(const loading::FittedTip& tip, float left, float width, float top, float height, ImU32 ink, bool bold, Align align) {
            const float x = align == Align::Left ? left : align == Align::Right ? left + width : left + width / 2;
            kit::Canvas()->PushClipRect(At(left - 2, top - 2), At(left + width + 2, top + height + 4), true);
            for (std::size_t i = 0; i < tip.lines.size(); ++i)
                Text(x, top + loading::TipPitch(tip.size) * static_cast<float>(i), tip.size, tip.lines[i], ink, align, bold);
            kit::Canvas()->PopClipRect();
        }

        float TipHeight(const loading::FittedTip& tip) { return loading::TipPitch(tip.size) * static_cast<float>(tip.lines.size()); }

        void Spinner(float x, float y, float radius, float seconds, ImU32 ink) {
            const int phase = static_cast<int>(std::floor(std::fmod(std::max(0.0F, seconds), 1.0F) * 12));
            for (int i = 0; i < 12; ++i) {
                const float angle = static_cast<float>(i) * kPi / 6;
                const float alpha = 0.15F + static_cast<float>((i + 12 - phase) % 12) / 12 * 0.85F;
                Line(x + std::cos(angle) * radius * 0.55F, y + std::sin(angle) * radius * 0.55F, x + std::cos(angle) * radius,
                     y + std::sin(angle) * radius, Fade(ink, alpha), 2);
            }
        }

        void Turning(std::string_view key, float x, float y, float size, float seconds, ImU32 ink) {
            if (!fusionui::icons::HasArt(key)) return Spinner(x, y, size * 0.45F, seconds, ink);
            fusionui::icons::Draw(kit::Canvas(), key, At(x, y), Px(size), ink, 1.0F, true, fusionui::core::mainmenu::VaultCogAngle(seconds));
        }

        // FO4's VaultTecLogo_mc, traced in its own units (ring radius 77.85 with a 63.45 hole, three rounded wings a side,
        // the middle one longest).
        void VaultTecLogo(float cx, float cy, float scale, float seconds, ImU32 ink) {
            auto* canvas = kit::Canvas();
            const auto at = [&](float x, float y) { return At(cx + x * scale, cy + y * scale); };
            canvas->AddCircle(at(0, 0), Px(70.65F * scale), ink, 48, Px(14.4F * scale));
            struct Wing { float y0, y1, inner, outer; };
            for (const auto& [y0, y1, inner, outer] : {Wing{-49.3F, -25.2F, 60, 131.7F}, Wing{-11.8F, 12.3F, 76, 197.8F}, Wing{25.25F, 49.35F, 60, 131.7F}}) {
                const float round = Px((y1 - y0) / 2 * scale);
                canvas->AddRectFilled(at(inner, y0), at(outer, y1), ink, round, ImDrawFlags_RoundCornersRight);
                canvas->AddRectFilled(at(-outer, y0), at(-inner, y1), ink, round, ImDrawFlags_RoundCornersLeft);
            }
            const float angle = std::fmod(std::max(0.0F, seconds), 1.9F) / 1.9F * 2 * kPi - kPi / 2;
            canvas->AddCircleFilled(at(std::cos(angle) * 46, std::sin(angle) * 46), Px(9 * scale), ink, 16);
        }

        std::string LevelLine(const View& view) { return view.level.label + " " + std::to_string(view.level.number); }

        // FO4: the tip sits in a 2-unit frame at the lower left, growing upward; the data slide line, level meter and
        // "LEVEL n" stack above it (SetLoadingText's spacers). onSetSafeRect locks the text to the safe area's left edge and
        // the logo to its lower right corner, where FaderMenu's spinner follows it.
        void Fallout4(const View& view, ImU32 ink) {
            if (view.look == Look::Full) {
                constexpr float kWidth = 503, kFirstLine = 588;
                const float x = view.safeX + 13, labelX = view.safeX + 2, meterX = view.safeX + 3.5F;
                const auto tip = Fit(view.tip, kWidth, 120, 19, 13, true);
                const float pitch = loading::TipPitch(tip.size), height = std::max(pitch, TipHeight(tip));
                const float top = kFirstLine + pitch - height;
                frames::Panel(x - 8, top - 3, kWidth + 13, height + 13, ink);
                DrawTip(tip, x, kWidth, top, height, Fade(ink, 0xDD / 255.0F), true, Align::Left);
                Text(labelX, top - 28.75F, 17, view.slide, ink, Align::Left, false, 398);
                if (view.level.number > 0) {
                    const float meterY = top - 75;
                    kit::Canvas()->AddRect(At(meterX, meterY), At(meterX + 219, meterY + 11), Fade(ink, 0.7F), 0, 0, Px(1));
                    Box(meterX, meterY, 219 * std::clamp(view.progress, 0.0F, 1.0F), 11, ink);
                    Text(labelX, top - 99.35F, 19, LevelLine(view), ink, Align::Left, true, 102);
                }
            }
            VaultTecLogo(Width() - view.safeX - 30, 720 - view.safeY - 11.8F, 0.152F, view.seconds, ink);
        }

        void Fallout76(const View& view, float alpha) {
            namespace theme = fusionui::fo76::theme;
            const ImU32 gold = Fade(theme::Hud(theme::Gold), alpha);
            const float right = Width();
            if (view.look == Look::Full) {
                const float x0 = 32, x1 = right - 32, y0 = 640, y1 = 698, split = right - 403.3F;
                frames::Panel(x0, y0, x1 - x0, y1 - y0, Fade(IM_COL32_WHITE, alpha));
                Line(76.7F, y1, 140, y0, Fade(gold, 0.7F));
                Line(split, y1, split + 63.3F, y0, Fade(gold, 0.7F));
                if (fusionui::icons::HasArt("loading.survivalguide")) Icon("loading.survivalguide", 72, 669.3F, 61.3F, gold);
                const float tipX = 142.7F, tipWidth = split - tipX - 16;
                const auto tip = Fit(view.tip, tipWidth, y1 - y0 - 6, 16, 11, false);
                DrawTip(tip, tipX, tipWidth, (y0 + y1) / 2 - TipHeight(tip) / 2, TipHeight(tip), gold, false, Align::Left);
                const auto loading = fusionhud::i18n::Text("$FusionHUD_Loading", "LOADING");
                const float labelX = split + 68.7F;
                Text(labelX, 645.3F, 13.3F, loading, gold, Align::Left, true);
                const int dots = static_cast<int>(std::fmod(view.seconds * 2.5F, 4.0F));
                for (int i = 0; i < dots; ++i) Box(labelX + TextWidth(13.3F, loading) + 6.7F + static_cast<float>(i) * 5, 655, 2.7F, 2.7F, gold);
                if (view.level.number > 0) {
                    const auto line = Caption(LevelLine(view));
                    Text(labelX, 663, 13.3F, line, gold, Align::Left, true);
                    const float meterX = labelX + TextWidth(13.3F, line) + 8;
                    Meter(meterX, 668.2F, std::min(100.0F, x1 - 72 - meterX), 4, view.progress, gold);
                }
            }
            const float x = right - 61.3F, y = 668.7F;
            Turning("loading.vault", x, y, 62.7F, view.seconds, gold);
            if (fusionui::icons::HasArt("loading.vault"))
                fusionui::icons::Draw(kit::Canvas(), "loading.vault.number", At(x, y), Px(62.7F), Fade(IM_COL32_BLACK, alpha));
        }

        void Skyrim(const View& view, ImU32 ink) {
            if (view.look != Look::Full) return;
            const float right = Width() - 40;
            constexpr float kWidth = 500, kBottom = 466, kHeight = 200;
            const auto tip = Fit(view.tip, kWidth, kHeight, 22, 14, false);
            DrawTip(tip, right - kWidth, kWidth, kBottom - TipHeight(tip), TipHeight(tip),
                    Fade(ink, loading::FadeIn(view.tipSeconds, loading::kTipFade)), false, Align::Right);
            if (view.level.number <= 0) return;
            const float edge = Width();
            Text(edge - 306, 59.5F, 16, view.level.label, Fade(ink, 0x99 / 255.0F), Align::Right, false);
            Text(edge - 296, 54, 24, std::to_string(view.level.number), ink, Align::Left, false);
            frames::Bar(edge - 249, 63, 178, 8, view.progress, ink);
        }

        // loadingmenu.swf sets every line in $NB_Grotesk_Semibold, the Starfield body face: the name 28 white, the level
        // 24 and the tip 28 in #CCCCCC.
        void Starfield(const View& view, ImU32 ink) {
            if (view.look == Look::Full) {
                kit::Canvas()->AddRectFilledMultiColor(At(0, 533), At(Width(), 720), IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0),
                                                       IM_COL32(0, 0, 0, 225), IM_COL32(0, 0, 0, 225));
                const float width = std::min(875.0F, Width() - 62.2F - 100);
                const auto tip = Fit(view.tip, width, 72.5F, 18.7F, 12, false);
                DrawTip(tip, 62.2F, width, 621.1F, 72.5F, Fade(ink, 0xCC / 255.0F), false, Align::Left);
                if (view.level.number > 0) {
                    const float cx = 88.8F, cy = 571.7F, radius = 20;
                    for (int i = 0; i < 6; ++i) {
                        const float a0 = kPi / 3 * static_cast<float>(i) + kPi / 6, a1 = a0 + kPi / 3;
                        Line(cx + std::cos(a0) * radius, cy + std::sin(a0) * radius, cx + std::cos(a1) * radius, cy + std::sin(a1) * radius, ink, 1.5F);
                    }
                    Text(cx, cy - 9, 14, std::to_string(view.level.number), ink, Align::Center, true);
                    Text(128.9F, view.playerName.empty() ? 568.0F : 557.0F, 18.7F, view.playerName, ink, Align::Left, false, 430);
                    Text(128.9F, view.playerName.empty() ? 568.0F : 581.0F, 16, LevelLine(view), Fade(ink, 0xCC / 255.0F), Align::Left, false, 350);
                }
            }
            Spinner(Width() - 53.5F, 645.5F, 13, view.seconds, ink);
        }

        void Classic(const View& view, ImU32 ink) {
            const float right = Width() - 40;
            if (view.look == Look::Full) {
                Text(40, 40, 18, view.slide, ink, Align::Left, false, 420);
                if (view.level.number > 0) {
                    constexpr float kBar = 280, kY = 488;
                    Text(right, kY - 26, 18, LevelLine(view), ink, Align::Right, false);
                    frames::Bar(right - kBar, kY, kBar, 12, view.progress, ink);
                    Text(right - kBar, kY + 18, 16, std::to_string(view.level.number), ink, Align::Left, false);
                    Text(right, kY + 18, 16, std::to_string(view.level.number + 1), ink, Align::Right, false);
                }
                frames::Panel(40, 596, Width() - 80, 92, ink);
                const float width = Width() - 280;
                const auto tip = Fit(view.tip, width, 84, 19, 13, false);
                DrawTip(tip, (Width() - width) / 2, width, 642 - TipHeight(tip) / 2, TipHeight(tip),
                        Fade(ink, loading::FadeIn(view.tipSeconds, loading::kTipFade)), false, Align::Center);
            }
            Turning("loading.vault", Width() - 70, 642, 44, view.seconds, ink);
            // The vault door's number stays upright on the cog: Vault 21 (New Vegas), Vault 101 (FO3).
            if (fusionui::icons::HasArt("loading.vault")) {
                const ShadowScope bare(TextShadow::None);
                const bool vegas = FamilyNow() == Family::NewVegas;
                const float size = vegas ? 24.0F : 19.0F;
                Text(Width() - 70, 642 - size * 0.55F, size, vegas ? "21" : "101", IM_COL32_BLACK, Align::Center, true);
            }
        }
    }

    void Draw(const View& view) {
        const float alpha = loading::FadeIn(view.seconds, loading::kOpenFade);
        const auto display = ImGui::GetIO().DisplaySize;
        if (view.look == Look::Minimal) kit::Canvas()->AddRectFilled({0, 0}, display, Fade(IM_COL32_BLACK, alpha));
        if (view.backdrop && view.look == Look::Full) {
            const bool starfield = FamilyNow() == Family::Starfield;
            const auto fit = starfield ? fusionui::core::menus::PhotoFit(display.x, display.y, view.backdropWidth, view.backdropHeight)
                                       : fusionui::core::mainmenu::CoverRect(display.x, display.y, view.backdropWidth, view.backdropHeight);
            if (fit) {
                if (starfield) kit::Canvas()->AddRectFilled({0, 0}, display, Fade(IM_COL32_BLACK, alpha));
                kit::Canvas()->AddImage(view.backdrop, {fit->x, fit->y},
                                        {fit->x + view.backdropWidth * fit->scale, fit->y + view.backdropHeight * fit->scale}, {0, 0},
                                        {1, 1}, Fade(IM_COL32_WHITE, alpha));
            }
        }
        const auto ink = Fade(fusionui::fo76::theme::MenuInk(), alpha);
        switch (FamilyNow()) {
        case Family::Fallout4: return Fallout4(view, ink);
        case Family::Skyrim: return Skyrim(view, ink);
        case Family::Starfield: return Starfield(view, ink);
        case Family::Fallout3:
        case Family::NewVegas: return Classic(view, ink);
        default: return Fallout76(view, alpha);
        }
    }
}
