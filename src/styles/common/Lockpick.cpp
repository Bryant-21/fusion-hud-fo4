#include "styles/common/Lockpick.h"
#include "styles/common/MenuParts.h"
#include "hud/UiText.h"

#include <array>
#include <format>

namespace fusionhud::lockpick {
    namespace {
        using namespace menuparts;

        std::string Count(const View& view) {
            if (view.picks.count < 0) return "-";
            return view.picks.capped ? std::format("{}+", view.picks.count) : std::to_string(view.picks.count);
        }

        std::string Level(const View& view) { return view.level.empty() ? view.levelText : view.level; }

        int ExitHint(const View& view, ImU32 ink) {
            const std::string label = Caption(view.exitLabel);
            const std::array<fusionui::fo4::Hint, 1> hints{{{FUSIONUI_PAD_B, view.exitKey.c_str(), label.c_str()}}};
            return ScreenHints(hints, ink, false);
        }

        // LockpickingMenu_mc's lines under the lock: LockLevelText at 592, NumLockpicksText at 625 on the 1280 x 720 stage.
        void Fallout4(const View& view, ImU32 ink) {
            const float cx = Width() / 2;
            frames::Panel(cx - 160, 584, 320, 68, ink);
            Text(cx, TextTop(588, 32, 22), 22, view.levelText.empty() ? Level(view) : view.levelText, ink, Align::Center, true, 296);
            const auto count = Count(view);
            Text(cx, TextTop(620, 28, 20, false), 20, view.picksText.empty() ? std::vformat(fusionhud::i18n::Text("$FusionHUD_BobbyPinsLeft", "{} Bobby Pins Left"), std::make_format_args(count))
                                                     : view.picksText,
                 ink, Align::Center, false, 296);
            ExitHint(view, ink);
        }

        void Fallout76(const View& view, ImU32 ink) {
            const float x = 64, y = 560;
            Box(x, y, 3, 92, ink);
            Text(x + 16, y, 14, fusionhud::i18n::Text("$FusionHUD_LockLevelCaps", "LOCK LEVEL"), Fade(ink, 0.75F), Align::Left, false);
            Text(x + 16, y + 16, 28, Caption(Level(view)), ink, Align::Left, true, 300);
            Text(x + 16, y + 52, 14, fusionhud::i18n::Text("$FusionHUD_BobbyPinsCaps", "BOBBY PINS"), Fade(ink, 0.75F), Align::Left, false);
            Text(x + 16, y + 68, 24, Count(view), ink, Align::Left, true);
            frames::MenuPlate(Caption(fusionhud::i18n::Text("$FusionHUD_Lockpicking", "Lockpicking")));
            ExitHint(view, ink);
        }

        void Skyrim(const View& view, ImU32 ink) {
            const float x = 70, y = 566;
            frames::Panel(x, y, 300, 96, ink);
            Text(x + 150, TextTop(y + 4, 48, 26, false), 26, lockterm::TitleCase(Level(view)), ink, Align::Center, false, 280);
            const auto count = Count(view);
            Text(x + 150, TextTop(y + 52, 36, 18, false), 18, std::vformat(fusionhud::i18n::Text("$FusionHUD_BobbyPinsCount", "Bobby Pins: {}"), std::make_format_args(count)), Fade(ink, 0.85F), Align::Center, false, 280);
            ExitHint(view, ink);
        }

        // Starfield has the Digipick instead of a pick and lock.
        void Starfield(const View& view, ImU32 ink) {
            const float x = 56, y = 64, width = 300;
            frames::Panel(x, y, width, 112, ink);
            Text(x + 18, TextTop(y + 8, 18, 13, false), 13, fusionhud::i18n::Text("$FusionHUD_LockedCaps", "LOCKED"), Fade(ink, 0.7F), Align::Left, false, 0, 2);
            Text(x + 18, TextTop(y + 28, 40, 30), 30, Caption(Level(view)), ink, Align::Left, true, width - 36);
            Box(x + 18, y + 72, width - 36, 1, Fade(ink, 0.4F));
            Text(x + 18, TextTop(y + 78, 24, 15, false), 15, fusionhud::i18n::Text("$FusionHUD_BobbyPinsCaps", "BOBBY PINS"), Fade(ink, 0.85F), Align::Left, false, 0, 1);
            Text(x + width - 18, TextTop(y + 78, 24, 18), 18, Count(view), ink, Align::Right, true);
            ExitHint(view, ink);
        }

        void Classic(const View& view, ImU32 ink) {
            const float x = 60, y = 570, width = 330;
            frames::Panel(x, y, width, 76, ink);
            Text(x + 16, TextTop(y + 6, 30, 19, false), 19, fusionhud::i18n::Text("$FusionHUD_LockLevel", "Lock Level"), ink, Align::Left, false);
            Text(x + width - 16, TextTop(y + 6, 30, 19, false), 19, lockterm::TitleCase(Level(view)), ink, Align::Right, false, width / 2);
            Text(x + 16, TextTop(y + 38, 30, 19, false), 19, fusionhud::i18n::Text("$FusionHUD_BobbyPins", "Bobby Pins"), ink, Align::Left, false);
            Text(x + width - 16, TextTop(y + 38, 30, 19, false), 19, Count(view), ink, Align::Right, false);
            ExitHint(view, ink);
        }
    }

    void Draw(const View& view) {
        const auto ink = fusionui::fo76::theme::MenuInk();
        switch (FamilyNow()) {
        case Family::Fallout76: Fallout76(view, ink); break;
        case Family::Skyrim: Skyrim(view, ink); break;
        case Family::Starfield: Starfield(view, ink); break;
        case Family::Fallout3:
        case Family::NewVegas: Classic(view, ink); break;
        default: Fallout4(view, ink); break;
        }
    }
}
