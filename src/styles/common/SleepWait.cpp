#include "styles/common/SleepWait.h"
#include "styles/common/MenuParts.h"
#include "hud/UiText.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>

namespace fusionhud::sleepwait {
    namespace {
        using namespace menuparts;

        bool Slider() { return FamilyNow() == Family::Skyrim || FamilyNow() == Family::Starfield || Classic(); }

        void DayDial(const View& view, float target, float cx, float cy, float radius, bool full, ImU32 ink) {
            constexpr float kPi = std::numbers::pi_v<float>;
            // Hours after the anchor -> angle (screen y points down, so angles grow clockwise).
            const auto angle = [&](float hours) {
                return full ? kPi / 2 + WrapHour(view.anchor + hours) / 24.0F * 2 * kPi + (hours >= 24.0F ? 2 * kPi : 0.0F)
                            : kPi + std::clamp(hours, 0.0F, 24.0F) / 24.0F * kPi;
            };
            const auto point = [&](float hours, float r) {
                const float a = angle(hours);
                return ImVec2{cx + std::cos(a) * r, cy + std::sin(a) * r};
            };
            auto* canvas = kit::Canvas();
            const auto arc = [&](float from, float to, float r, ImU32 color, float thickness) {
                float a0 = angle(from), a1 = angle(to);
                if (a1 < a0) a1 += 2 * kPi;
                canvas->PathArcTo(At(cx, cy), Px(r), a0, a1, std::max(4, static_cast<int>((a1 - a0) * 24)));
                canvas->PathStroke(color, 0, Px(thickness));
            };
            const float ring = radius - 8, band = 13;
            const auto backing = fusionui::modern::theme::SchemeFill(IM_COL32(0, 0, 0, FamilyNow() == Family::Starfield ? 150 : 110));
            if (full) canvas->AddCircleFilled(At(cx, cy), Px(radius + 10), backing, 64);
            else {
                canvas->PathArcTo(At(cx, cy), Px(radius + 10), kPi, 2 * kPi, 48);
                canvas->PathFillConvex(backing);
            }
            if (!full) Box(cx - radius - 10, cy, 2 * radius + 20, 1, Fade(ink, 0.6F));
            constexpr int kSlices = 48;
            for (int i = 0; i < kSlices; ++i) {
                const float from = 24.0F * i / kSlices, to = 24.0F * (i + 1) / kSlices;
                arc(from, to + 0.05F, ring, Fade(ink, 0.08F + 0.42F * Daylight(view.anchor + (from + to) / 2, view.light)), band);
            }
            // The dial is the day the wait has reached; the target is a full turn away until its own day.
            const float day = DialDay(view.elapsed), passed = view.elapsed - day, end = target - day, aim = target - DialDay(target);
            if (passed > 0.05F) arc(0, passed, ring, Fade(ink, 0.55F), band);
            if (end > passed) arc(passed, std::min(end, 24.0F), radius + 2, ink, 3);
            for (int hour = static_cast<int>(std::ceil(view.anchor)); hour <= view.anchor + (full ? 23.99F : 24.0F); ++hour) {
                const float at = static_cast<float>(hour) - view.anchor;
                const bool major = hour % 6 == 0;
                const auto outer = point(at, ring - band / 2 - 1), inner = point(at, ring - band / 2 - (major ? 8.0F : 4.0F));
                Line(outer.x, outer.y, inner.x, inner.y, Fade(ink, major ? 0.9F : 0.45F), major ? 1.5F : 1.0F);
                if (major) {
                    const auto label = point(at, ring - band / 2 - 19);
                    Text(label.x, label.y - 6, 10, Clock(static_cast<float>(hour), TwelveHour(view.date)), Fade(ink, 0.75F), Align::Center, false);
                }
            }
            const auto sun = point(WrapHour(12.0F - view.anchor), ring), moon = point(WrapHour(0.0F - view.anchor), ring);
            for (const auto body : {sun, moon}) canvas->AddCircleFilled(At(body.x, body.y), Px(11), IM_COL32(0, 0, 0, 200));
            Icon("hud.time.sun", sun.x, sun.y, 15, ink);
            Icon("hud.time.moon", moon.x, moon.y, 13, ink);
            const auto mark = point(passed, radius + 2), markIn = point(passed, radius - 14);
            Line(markIn.x, markIn.y, mark.x, mark.y, ink, 2);
            const float hand = view.waiting ? passed : aim;
            const auto tip = point(hand, ring + band / 2), base = point(hand, 6);
            Line(base.x, base.y, tip.x, tip.y, ink, 2);
            const auto head = point(aim, radius + 12), left = point(aim - 0.35F, radius + 20), right = point(aim + 0.35F, radius + 20);
            canvas->AddTriangleFilled(At(head.x, head.y), At(left.x, left.y), At(right.x, right.y), ink);
            canvas->AddCircleFilled(At(cx, cy), Px(5), ink);
        }

        void Arrow(float x, float y, bool up, ImU32 ink) {
            const float dy = up ? -7.0F : 7.0F;
            kit::Canvas()->AddTriangleFilled(At(x - 9, y), At(x + 9, y), At(x, y + dy), ink);
        }
    }

    Outcome Menu(const View& view, Picker& picker) {
        const auto ink = fusionui::fo76::theme::MenuInk();
        const bool skyrim = FamilyNow() == Family::Skyrim;
        const bool dayColumn = view.waiting ? view.waitHours > kMaxHours : view.maxDays > 0;
        const std::string prompt = Caption(view.sleeping ? fusionhud::i18n::Text("$SleepPrompt", "Sleep for") : fusionhud::i18n::Text("$WaitPrompt", "Wait for"));
        const std::string hour = Caption(fusionhud::i18n::Text("$FusionHUD_Hour", "hour")), hours = Caption(fusionhud::i18n::Text("$FusionHUD_Hours", "hours"));
        const std::string day = Caption(fusionhud::i18n::Text("$FusionHUD_Day", "day")), days = Caption(fusionhud::i18n::Text("$FusionHUD_Days", "days"));
        const float dayWidth = dayColumn ? 64 + std::max(TextWidth(20, day), TextWidth(20, days)) : 0.0F;
        // The row's texts and the clock box, 40 from either edge.
        const float content = 40 + TextWidth(20, prompt) + 34 + dayWidth + 30 + std::max(TextWidth(20, hour), TextWidth(20, hours)) + 184;
        const float width = std::max(skyrim ? 560.0F : 520.0F, content), cx = Width() / 2, x = cx - width / 2;
        const auto dial = view.dial == Dial::Auto ? (FamilyNow() == Family::Starfield ? Dial::Full : Dial::Half) : view.dial;
        const float titleSpace = Classic() ? 26.0F : 52.0F;
        // The dial sits in the box under the date: a half dial's arrow tip reaches 124 above its centre, a full dial's 86 all round.
        const float dialSpace = dial == Dial::Full ? 180.0F : dial == Dial::Half ? 144.0F : 0.0F;
        const float height = titleSpace + 10 + dialSpace + 64 + (view.waiting ? 36.0F : (Slider() ? 34.0F : 0.0F) + 46.0F) + 18;
        const float top = (720.0F - height) / 2;  // menu units: the stage is 720 high
        const float row = top + titleSpace + 10 + dialSpace;
        const auto nav = kit::ReadNav();
        auto outcome = Outcome::None;

        const int target = view.waiting ? view.waitHours : picker.Total();
        const float span = static_cast<float>(target) + (view.waiting ? 0.0F : picker.extra);
        const auto accept = view.sleeping ? fusionhud::i18n::Text("$FusionHUD_Sleep", "Sleep") : fusionhud::i18n::Text("$FusionHUD_Wait", "Wait");
        frames::TitledPanel(x, top, width, height, view.date, ink, true);  // SleepWaitMenu BGRect_mc
        if (dial == Dial::Full) DayDial(view, span, cx, row - 98, 66, true, ink);
        else if (dial == Dial::Half) DayDial(view, span, cx, row - 24, 104, false, ink);

        const int remaining = static_cast<int>(std::ceil(static_cast<float>(view.waitHours) - view.elapsed));
        const int dayCount = !view.waiting ? picker.days : dayColumn ? remaining / 24 : 0;
        const int hourCount = view.waiting ? remaining - dayCount * 24 : picker.hours;
        const float clockX = x + width - 92;
        const float dayX = x + 40 + TextWidth(20, prompt) + 34, numberX = dayX + dayWidth;
        Text(dayX - 34, row + 10, 20, prompt, ink, Align::Right);
        if (dayColumn) {
            const auto dayInk = Fade(ink, dayCount > 0 ? 1.0F : 0.45F);
            Text(dayX, row, 34, std::to_string(dayCount), dayInk, Align::Center);
            Text(dayX + 30, row + 10, 20, dayCount == 1 ? day : days, dayInk);
        }
        Text(numberX, row, 34, std::to_string(hourCount), ink, Align::Center);
        Text(numberX + 30, row + 10, 20, hourCount == 1 ? hour : hours, ink);
        Text(clockX - 74, row + 6, 26, "\xC2\xBB", ink, Align::Center);
        const float arrival = Arrival(view.anchor, span);
        const Rect clock{clockX - 58, row - 4, 116, 46};
        frames::Panel(clock.x, clock.y, clock.width, clock.height, ink);
        const auto time = Clock(arrival, TwelveHour(view.date));
        if (view.waiting ? dayColumn : picker.days > 0) {
            Text(clockX, TextTop(clock.y + 4, 16, 14), 14, ArrivalDate(view.day, view.anchor, span), ink, Align::Center, true, clock.width - 10);
            Text(clockX, TextTop(clock.y + 20, 22, 20), 20, time, ink, Align::Center, true, clock.width - 10);
        } else Text(clockX, TextTop(clock.y, clock.height, 26), 26, time, ink, Align::Center, true, clock.width - 10);

        const auto stepper = [&](float at, bool more, bool less) {
            Arrow(at, row - 4, true, Fade(ink, more ? 1.0F : 0.3F));
            Arrow(at, row + 44, false, Fade(ink, less ? 1.0F : 0.3F));
            return static_cast<int>(Click(Rect{at - 14, row - 18, 28, 16})) - static_cast<int>(Click(Rect{at - 14, row + 40, 28, 16}));
        };
        float y = row + 64;
        if (!view.waiting) {
            if (dayColumn) picker.StepDays(stepper(dayX, picker.days < view.maxDays, picker.days > 0), view.maxDays);
            if (Slider()) {
                const Rect track{x + 40, y, width - 80, 12};
                frames::Bar(track.x, track.y, track.width, 6, static_cast<float>(picker.hours) / kMaxHours, ink);
                const Rect hit{track.x - 8, track.y - 10, track.width + 16, 26};
                if (Hover(hit) && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                    const float mouse = (ImGui::GetIO().MousePos.x - At(0, 0).x) / (At(1, 0).x - At(0, 0).x);
                    picker.Set(static_cast<int>(std::lround(std::clamp((mouse - track.x) / track.width, 0.0F, 1.0F) * kMaxHours)));
                }
                y += 34;
            } else {
                if (const int step = stepper(numberX, picker.hours < picker.MaxHours(), picker.hours > picker.MinHours())) picker.Step(step);
            }
            const float pitch = (width - 40) / static_cast<float>(kPresets.size());
            for (std::size_t i = 0; i < kPresets.size(); ++i) {
                const Rect chip{x + 20 + pitch * static_cast<float>(i) + 4, y, pitch - 8, 46};
                const float lands = PresetHour(kPresets[i], view.light);
                const bool selected = picker.preset == static_cast<int>(i);
                if (selected) Highlight(chip, ink);
                else if (Hover(chip)) Highlight(chip, Fade(ink, 0.35F));
                const auto color = selected ? OnHighlight(ink) : ink;
                Text(chip.x + chip.width / 2, TextTop(chip.y + 2, 20, 13), 13, Caption(std::string(PresetName(kPresets[i]))), Fade(color, 0.85F), Align::Center, false, chip.width - 6);
                Text(chip.x + chip.width / 2, TextTop(chip.y + 22, 22, 18), 18, Clock(lands, TwelveHour(view.date)), color, Align::Center, true, chip.width - 6);
                if (Click(chip)) picker.Pick(static_cast<int>(i), view.now, view.light);
            }
        } else {
            const float done = view.waitHours > 0 ? view.elapsed / static_cast<float>(view.waitHours) : 1.0F;
            Text(cx, y + 2, 16, Caption(view.sleeping ? fusionhud::i18n::Text("$FusionHUD_Sleeping", "Sleeping...") : fusionhud::i18n::Text("$FusionHUD_Waiting", "Waiting...")), ink, Align::Center, false);
            frames::Bar(x + 40, y + 30, width - 80, 6, done, ink);
        }

        const auto cancel = view.waiting ? fusionhud::i18n::Text("$FusionHUD_Stop", "Stop") : fusionhud::i18n::Text("$Cancel", "Cancel");
        const auto fewer = fusionhud::i18n::Text("$FusionHUD_FewerDays", "Fewer Days"), more = fusionhud::i18n::Text("$FusionHUD_MoreDays", "More Days");
        const std::array<fusionui::fo4::Hint, 4> hints{{
            {FUSIONUI_PAD_A, "Enter", accept.c_str(), !view.waiting},
            {FUSIONUI_PAD_B, "Tab", cancel.c_str()},
            {FUSIONUI_PAD_LB, "Z", fewer.c_str(), picker.days > 0},
            {FUSIONUI_PAD_RB, "C", more.c_str(), picker.days < view.maxDays},
        }};
        const bool dayKeys = dayColumn && !view.waiting;
        const int clicked = ScreenHints(std::span(hints).first(dayKeys ? 4 : 2), ink);
        frames::MenuPlate(Caption(accept));

        if (clicked == 1 || nav.cancel) return Outcome::Cancel;
        if (view.waiting) return outcome;
        if (nav.dy != 0) picker.Step(-nav.dy);
        if (const float wheel = ImGui::GetIO().MouseWheel; wheel != 0) {
            const int step = wheel > 0 ? 1 : -1;
            if (dayKeys && Hover(Rect{dayX - 30, row - 18, dayWidth, 74})) picker.StepDays(step, view.maxDays);
            else picker.Step(step);
        }
        if (dayKeys) {
            if (clicked == 2 || ImGui::IsKeyPressed(ImGuiKey_GamepadL1) || ImGui::IsKeyPressed(ImGuiKey_Z)) picker.StepDays(-1, view.maxDays);
            if (clicked == 3 || ImGui::IsKeyPressed(ImGuiKey_GamepadR1) || ImGui::IsKeyPressed(ImGuiKey_C)) picker.StepDays(1, view.maxDays);
        }
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadR2) || ImGui::IsKeyPressed(ImGuiKey_PageUp)) picker.Step(kTriggerStep);
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadL2) || ImGui::IsKeyPressed(ImGuiKey_PageDown)) picker.Step(-kTriggerStep);
        if (nav.dx != 0) picker.Cycle(nav.dx, view.now, view.light);
        if (clicked == 0 || nav.accept) outcome = Outcome::Accept;
        return outcome;
    }
}
