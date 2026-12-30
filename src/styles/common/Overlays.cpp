#include "styles/common/Overlays.h"
#include "fusionhud/TeamLayout.h"
#include "styles/Frames.h"
#include "styles/HudWidgets.h"
#include "styles/BarDirection.h"
#include "styles/CurrencyColors.h"
#include "fusionui/modern/GameArt.h"
#include "core/HintBarMirror.h"
#include "core/OverlayStyles.h"
#include "core/NoticeTimings.h"
#include "fusionui/fo76/Markers.h"
#include "fusionui/screens/Style.h"
#include "styles/fo76/HudExtras.h"
#include "hud/UiText.h"
#include "styles/starfield/Palette.h"
#include "styles/RecordBox.h"

#include <imgui_internal.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <format>
#include <vector>

namespace fusionui::styles::overlays {
    namespace {
        std::atomic_bool g_subtitleBackground{};
        using namespace hudDraw;
        using namespace frames;
        using modern::theme::Family;
        Family FamilyNow() { return modern::theme::CurrentAppearance().family; }
        auto Layout() { return core::hud::styles::Overlays(FamilyNow()); }
        auto Anchors() { return core::hud::styles::Notices(FamilyNow()); }
        float Alpha(float age, float life, float alpha) { return alpha * core::hud::styles::OverlayAlpha(age, life, FamilyNow()); }
        bool Classic() { return FamilyNow() == Family::Fallout3 || FamilyNow() == Family::NewVegas; }
        ImU32 Ink(float alpha) { return Fade(fo76::theme::MenuInk(), alpha); }
        ImU32 Hostile(const Palette& palette, float alpha) { return Fade(WarningInk(palette), alpha); }

        std::vector<std::string_view> WrapLines(float size, float width, std::string_view text, bool bold) {
            std::vector<std::string_view> lines;
            hudDraw::PadLines(size, width, text, bold, [&](std::string_view line) { lines.push_back(line); });
            return lines;
        }

        float CentredText(float top, float height, float size, bool bold) {
            return top + (height - size * core::styles::FontEm(FamilyNow(), bold)) / 2;
        }

        // hudmessagesmenu SubtitleText_tf: $NB_Grotesk_Semibold 27, #D3D3D3, centred in 1111 over BottomCenterGroup_mc. In
        // game every line sits on its own black plate (60%) and the speaker's name leads the first line in pale yellow.
        void StarfieldSubtitle(const Subtitle& subtitle, const Palette& palette, float alpha) {
            namespace sf = starfield;
            Anchor(Edge::Center);
            constexpr float kSize = 18, kWrap = 1111 / 1.5F, kPitch = 26.8F, kPlate = 24.8F, kPad = 14, kBottom = 651;
            const float a = alpha * subtitle.alpha;
            const std::string full = subtitle.speaker.empty() ? subtitle.text : subtitle.speaker + ": " + subtitle.text;
            const auto lines = WrapLines(kSize, kWrap, full, false);
            if (lines.empty()) return;  // a plate for no lines would be lines.size() - 1 = SIZE_MAX pitches tall
            const auto body = Fade(sf::Ink(sf::kSubtitle, palette.hud), a);
            float widest = 0;
            for (const auto line : lines) widest = std::max(widest, TextWidth(kSize, line, false));
            const float height = kPlate + kPitch * static_cast<float>(lines.size() - 1);
            const float bottom = SubtitleBottom(kBottom, height, widest / 2 + kPad);
            float top = bottom - height;
            SubtitleBacking(widest, top, bottom, palette, a);
            for (std::size_t i = 0; i < lines.size(); ++i) {
                const auto line = lines[i];
                const float width = TextWidth(kSize, line, false), left = 640 - width / 2;
                if (!g_subtitleBackground) Box(left - kPad, top, width + 2 * kPad, kPlate, Fade(fusionui::modern::theme::SchemeFill(IM_COL32_BLACK), a * 0.6F));
                const float y = CentredText(top, kPlate, kSize, false);
                const std::size_t name = i == 0 && !subtitle.speaker.empty() ? std::min(subtitle.speaker.size(), line.size()) : 0;
                Text(left, y, kSize, line.substr(0, name), Fade(sf::kSpeaker, a), Align::Left, false);
                Text(left + TextWidth(kSize, line.substr(0, name), false), y, kSize, line.substr(name), body, Align::Left, false);
                top += kPitch;
            }
        }

        // hudmessagesmenu Messages_mc at (1825, 25): each Text_tf ($MAIN_Font_Bold 18, white, right-aligned in 378) ends 5
        // short of the clip, on a 154/256 black plate (41 tall, 21 more a line). Objectives are QuestObjectiveText plates;
        // a completed one turns light grey with dark type behind CheckMark_mc.
        void StarfieldMessages(const Messages& list, const Palette& palette, float alpha) {
            namespace sf = starfield;
            Anchor(Edge::Right);
            constexpr float kTextRight = (1825 - 5) / 1.5F, kWrap = 378 / 1.5F, kSize = 12, kPitch = 21 / 1.5F, kPlate = 41 / 1.5F;
            float top = BelowClock(true, 25 / 1.5F);
            for (const auto& message : list.messages) {
                const float a = alpha * message.alpha;
                const auto text = sf::Upper(message.text);
                const auto lines = WrapLines(kSize, kWrap, text, true);
                if (lines.empty()) continue;
                float width = 0;
                for (const auto line : lines) width = std::max(width, PadTextWidth(kSize, line, true));
                const float height = kPlate + kPitch * static_cast<float>(lines.size() - 1);
                Box(kTextRight - width - 20, top, width + 26, height, Fade(fusionui::modern::theme::SchemeFill(sf::kBacker), a));
                float y = CentredText(top, kPlate, kSize, true);
                for (const auto line : lines) {
                    PadText(kTextRight, y, kSize, line, Fade(sf::Ink(sf::kWhite, palette.hud), a), Align::Right, true);
                    y += kPitch;
                }
                top += height + 4;
            }
            fusionui::fo4::hud::Part objectives(fusionui::fo4::hud::LayoutId::Objectives);
            Anchor(Edge::Left);
            constexpr float kX = (42.5F + 59.15F) / 1.5F, kWidth = 380 / 1.5F, kRow = 39.5F / 1.5F;
            float y = NoticeTop(Anchors().objectives);
            for (const auto& objective : list.objectives) {
                const float a = alpha * objective.alpha;
                const float indent = objective.completed ? 22.5F : 11.3F;
                const auto text = sf::Upper(objective.text);
                const auto lines = WrapLines(12, kWidth - indent - 8, text, true);
                if (lines.empty()) continue;
                const float height = kRow + kPitch * static_cast<float>(lines.size() - 1);
                const auto ink = Fade(objective.completed ? sf::kInkOnLight : sf::Ink(sf::kWhite, palette.hud), a);
                Box(kX, y, kWidth, height, objective.completed ? Fade(sf::Ink(sf::kGrey, palette.hud), a * 0.92F) : Fade(fusionui::modern::theme::SchemeFill(sf::kBacker), a));
                if (objective.completed) {
                    const float cy = y + kRow / 2;
                    const ImVec2 check[]{At(kX + 7, cy), At(kX + 10.5F, cy + 3.5F), At(kX + 17.5F, cy - 4)};
                    kit::Canvas()->AddPolyline(check, 3, ink, ImDrawFlags_None, Px(1.6F));
                }
                float line = CentredText(y, kRow, 12, true);
                for (const auto part : lines) {
                    Text(kX + indent, line, 12, part, ink, Align::Left, true);
                    line += kPitch;
                }
                y += height + 2;
            }
            if (!list.objectives.empty()) ReserveNotice(y + 6);
        }

        void Image(ImTextureID texture, float x, float y, float width, float height, float alpha, float rounding = 0, ImU32 color = IM_COL32_WHITE) {
            if (texture) kit::Canvas()->AddImageRounded(texture, At(x, y), At(x + width, y + height), {0, 0}, {1, 1},
                                                       Fade(color, alpha), Px(rounding));
        }

        // Height of the capitals at `size` in the current style's font, in stage units (TextTop's measure).
        float CapHeight(float size, bool bold) {
            const float pixels = Px(size * core::styles::FontEm(modern::theme::CurrentAppearance().family, bold));
            const ImFontGlyph* h = Font(bold)->GetFontBaked(pixels)->FindGlyph('H');
            return (h ? h->Y1 - h->Y0 : pixels * 0.7F) / Px(1);
        }

        // The first glyph's left side bearing in stage units: text drawn at x - Bearing starts its ink on x.
        float Bearing(float size, std::string_view text, bool bold) {
            if (text.empty()) return 0;
            unsigned int c = 0;
            ImTextCharFromUtf8(&c, text.data(), text.data() + text.size());
            const float pixels = Px(size * core::styles::FontEm(modern::theme::CurrentAppearance().family, bold));
            const ImFontGlyph* glyph = Font(bold)->GetFontBaked(pixels)->FindGlyph(static_cast<ImWchar>(c));
            return glyph ? glyph->X0 / Px(1) : 0;
        }

        core::hud::styles::Lane Lane(core::hud::styles::Lane lane) {
            Anchor(lane.x > 800 ? Edge::Right : lane.x > 400 ? Edge::Center : Edge::Left);
            if (lane.y < 250) lane.y = BelowClock(lane.x > 800, lane.y);
            return lane;
        }

        void ReserveLeft(core::hud::styles::Lane lane, float bottom) {
            if (lane.x <= 400) ReserveNotice(bottom);
        }

        float Lines(float x, float y, float width, std::span<const std::string> lines, ImU32 ink, float size = 15) {
            for (const auto& text : lines) y = Wrapped(x, y, size, width, text, ink, false, Align::Left) + 2;
            return y;
        }

        bool NativeNoticeBody(const Reward& reward, const Palette& palette, float alpha) {
            if (reward.kind == RewardKind::Rewards) return false;
            using namespace core::hud::styles;
            const float life = screens::hud::RewardLife(reward, FamilyNow());
            const auto ink = Fade(palette.hud, Alpha(reward.age, life, alpha));
            float x{}, y{}, width{}, size = 15;
            Align align = Align::Left;
            if (FamilyNow() == Family::Skyrim && reward.kind == RewardKind::Discovered) {
                Anchor(Edge::Right);
                const auto locationInk = Fade(palette.hud, alpha * NoticeAlpha(SkyrimLocation, reward.age, 24, 1));
                const float drop = BelowClock(true, 0);
                Text(1205.65F, 54.2F + drop, 22, reward.title + (reward.header.empty() ? "" : " " + reward.header), locationInk, Align::Right, false, 351.95F, 1);
                Lines(855.7F, 92 + drop, 350, reward.lines, locationInk, 13);
                return true;
            }
            if (FamilyNow() == Family::Starfield && reward.kind == RewardKind::Discovered) {
                Anchor(Edge::Center);
                const float titleAlpha = alpha * NoticeAlpha(StarfieldLocationTitle, reward.age, 30, 2);
                const float subtitleAlpha = alpha * NoticeAlpha(StarfieldLocationDiscovered, reward.age, 30, 2);
                Box(320, 360 - 117.5F / 1.5F, 640, 48.5F / 1.5F, Fade(fusionui::modern::theme::SchemeFill(IM_COL32(16, 16, 16, 255)), titleAlpha));
                Box(320, 360 - 70.25F / 1.5F, 640, 25.0F / 1.5F, Fade(IM_COL32(212, 212, 212, 255), subtitleAlpha));
                Text(640, 287, 24, reward.title, Fade(palette.hud, titleAlpha), Align::Center, false, 620, 4.0F / 1.5F);
                Text(640, 360 - 65.5F / 1.5F, 12, reward.header, Fade(palette.hud, subtitleAlpha), Align::Center, true, 620);
                Icon("compass.location", 640, 360 + LocationIconY(reward.age) / 1.5F, 30, Fade(palette.hud, alpha * NoticeAlpha(StarfieldLocationIcon, reward.age, 30, 2)));
                Lines(340, 343, 600, reward.lines, Fade(palette.hud, titleAlpha), 13);
                return true;
            }
            if (FamilyNow() == Family::Skyrim) {
                Anchor(Edge::Center);
                const auto text = QuestNoticeText(reward);
                y = NoticeTop(Anchors().quest, NoticeGroup::Center);
                float point = 30.6597F;
                const float measured = TextWidth(point, text);
                if (measured > 1100) point *= 1100 / measured;
                const float left = 640 - TextWidth(point, text) / 2;
                const char* begin = text.data();
                const char* end = begin + text.size();
                int glyph = 0;
                for (const char* at = begin; at < end; ++glyph) {
                    const char* next = at + 1;
                    while (next < end && (static_cast<unsigned char>(*next) & 0xC0) == 0x80) ++next;
                    const float a = alpha * NoticeAlpha(SkyrimQuestLetter, reward.age - glyph / 24.0F, 24, 2);
                    Text(left + TextWidth(point, {begin, static_cast<std::size_t>(at - begin)}), y, point,
                         {at, static_cast<std::size_t>(next - at)}, Fade(palette.hud, a));
                    at = next;
                }
                x = 640; width = 450; y += 213.1F - 152.5698F; size = 24; align = Align::Center;
            } else if (FamilyNow() == Family::Starfield) {
                Anchor(Edge::Left);
                x = 42.5F / 1.5F; y = NoticeTop(Anchors().quest); width = 380.0F / 1.5F;
                if (const auto card = NoticeCardNow()) {
                    x = (*card)[1] + 16;
                    y = BesideNoticeCard(*card, std::max(58.0F / 1.5F, 28.0F / 1.5F + 5 + WrappedHeight(22.0F / 1.5F, width - 14, reward.title, true)));
                }
                auto* list = kit::Canvas();
                list->ChannelsSplit(2);
                list->ChannelsSetCurrent(1);
                const float bottom = Wrapped(x + 76.0F / 1.5F, y + 28.0F / 1.5F, 22.0F / 1.5F, width - 14, reward.title, ink, true, Align::Left);
                Text(x + 76.0F / 1.5F, y + 8.8F / 1.5F, 16.0F / 1.5F, reward.header, ink, Align::Left, true, width - 14);
                Icon("hud.quest", x + 29.0F / 1.5F, y + 29.0F / 1.5F, 25, ink);
                list->ChannelsSetCurrent(0);
                const float a = static_cast<float>(ink >> IM_COL32_A_SHIFT) / 255;
                const auto back = Fade(fusionui::modern::theme::SchemeFill(IM_COL32_BLACK), a * 154.0F / 256);
                const float height = std::max(58.0F / 1.5F, bottom - y + 5);
                Box(x, y, 58.0F / 1.5F, height, back);
                Box(x + 59.0F / 1.5F, y, width, height, back);
                list->ChannelsMerge();
                x += 76.0F / 1.5F; y += height + 9; size = 12;
            } else {
                Anchor(Edge::Left);
                x = FamilyNow() == Family::Fallout4 ? 63.0F : Classic() ? 53.0F : 45.0F;
                // FO4's QuestUpdates_mc is a fixed slot; the classic games queue the notice with their messages, beside the
                // quest's Vault Boy (stacked under all the rows it ran down onto the HP meter).
                const auto anchors = Anchors();
                y = anchors.questGroup == NoticeGroup::Quest ? anchors.quest : NoticeTop(anchors.quest, anchors.questGroup);
                width = FamilyNow() == Family::Fallout4 ? 500.0F : 460.0F;
                if (const auto card = NoticeCardNow(); card && Classic()) {
                    x = (*card)[1] + 16;
                    y = BesideNoticeCard(*card, 25 + WrappedHeight(24, width, reward.title, true));
                }
                Text(x, y, FamilyNow() == Family::Fallout4 ? 20.0F : 17.0F, reward.header, ink, Align::Left, false, width);
                y = Wrapped(x, y + (FamilyNow() == Family::Fallout4 ? 19 : 25), FamilyNow() == Family::Fallout4 ? 35.0F : 24.0F,
                            width, reward.title, ink, true, Align::Left);
                if (Classic()) Line(x - 12, y - 52, x - 12, y + 2, ink, 2);
            }
            for (const auto& line : reward.lines) y = Wrapped(x, y + 3, size, width, line, ink, false, align);
            if (!reward.description.empty()) y = Wrapped(x, y + 8, std::min(size, 17.0F), width, reward.description, ink, false, align);
            Text(x, y + 8, 13, reward.prompt, ink, align, false, width);
            return true;
        }
        bool NativeNotice(const Reward& reward, const Palette& palette, float alpha) {
            bool drawn = false;
            Shadowed([&] { drawn = NativeNoticeBody(reward, palette, alpha); });
            return drawn;
        }
    }

    void DamageNumbers(std::span<const DamageNumber> numbers, float alpha) {
        Shadowed([&] {
            Anchor(Edge::Left);
            for (const auto& number : numbers) {
                const bool bounce = number.fade >= 0;
                const float a = bounce ? alpha * number.fade : Alpha(number.age, number.crit ? 1.6F : 1.25F, alpha);
                const float size = (number.crit ? 27.0F : number.resisted ? 17.0F : 21.0F) * number.scale;
                const auto color = core::hud::styles::DamageNumberInk(number.base ? number.base : common::HudColor(), number.crit, number.resisted);
                Text(number.at.x / Scale(), number.at.y / Scale() - (bounce ? 0.0F : number.age * 18) - size / 2, size,
                     std::to_string(number.value), Fade(color, a), Align::Center, number.crit);
            }
        });
    }

    void Nameplates(std::span<const Nameplate> plates, const Palette& palette, float alpha) {
        Shadowed([&] {
            Anchor(Edge::Left);
            for (const auto& plate : plates) {
                const float s = plate.scale, width = Layout().nameplateWidth * s;
                const float lift = !plate.expanded ? 0.0F : FamilyNow() == Family::Starfield ? 16.0F : 40.0F;
                const float x = plate.at.x / Scale(), y = plate.at.y / Scale() - lift * s;
                const auto color = plate.color ? plate.color : plate.disposition == Disposition::Hostile ? EnemyInk(palette) :
                                   plate.disposition == Disposition::Friendly ? FriendlyInk(palette) : palette.hud;
                const auto ink = Fade(color, alpha);
                Text(x, y - 35 * s, 15 * s, plate.name, ink, Align::Center, true, width);
                if (plate.pet) {
                    const float cap = 0.7F * 15 * s, named = std::min(TextWidth(15 * s, plate.name), width);
                    const float px = x - named / 2 - 6 * s - cap / 2, py = y - 35 * s - TextTop(0, 0, 15 * s);
                    TextShadowed(ink, [&](float dx, float dy, ImU32 c) {
                        fo76::markers::Draw(kit::Canvas(), fo76::markers::Shape::Paw, At(px + dx, py + dy), Px(cap / 7.2F), {c, c, c, c});
                    });
                }
                if (plate.level >= 0) Text(x - width / 2 - 8 * s, y - 35 * s, 13 * s, std::to_string(plate.level), ink, Align::Right);
                for (int i = 0; i < plate.stars; ++i) Icon("legendary.star", x + width / 2 + (12 + 14 * i) * s, y - 24 * s, 12 * s, ink);
                if (plate.legendary) Icon("hud.enemy.legendary", x, y - 48 * s, 17 * s, ink);
                if (const auto key = EncounterIcon(plate.encounter, plate.encounterLevel); !key.empty())
                    Icon(key, x - width / 2 - 28 * s, y - 25 * s, 20 * s, ink);
                if (plate.trail > plate.health) Bar(x - width / 2, y - 9 * s, width, 5 * s, plate.trail, Fade(ink, 0.35F));
                Bar(x - width / 2, y - 9 * s, width, 5 * s, plate.health, ink);
                if (plate.expanded && FamilyNow() == Family::Starfield) {
                    // Below the damage-over-time icons right of the bar when they run.
                    CompactDetailRow(x - width / 2, y + (plate.dots.empty() ? -2.0F : 3.0F) * s, 10 * s, plate.healthText, plate.resistances, ink);
                } else if (plate.expanded) {
                    Text(x, y + 2 * s, 12 * s, plate.healthText, ink, Align::Center);
                    float dx = -static_cast<float>(plate.resistances.size()) * 22 * s;
                    for (const auto& resistance : plate.resistances) {
                        Icon(resistance.icon, x + dx, y + 29 * s, 15 * s, ink);
                        Text(x + dx + 9 * s, y + 21 * s, 11 * s, std::to_string(resistance.value), ink);
                        dx += 44 * s;
                    }
                }
                for (std::size_t i = 0; i < plate.dots.size(); ++i)
                    Icon(plate.dots[i], x + width / 2 + (10 + 18 * static_cast<float>(i)) * s, y - 5 * s, 15 * s, ink);
            }
        });
    }

    void ExplosiveWarnings(std::span<const ExplosiveWarning> warnings, const Palette& palette, float alpha) {
        Shadowed([&] {
            Anchor(Edge::Center);
            for (const auto& warning : warnings) {
                const float x = 640 + std::sin(warning.bearing) * 100, y = 360 - std::cos(warning.bearing) * 100;
                const auto ink = Hostile(palette, alpha * warning.alpha * (0.65F + 0.35F * std::cos(warning.age * 6.73F)));
                const auto key = warning.kind == Explosive::Mine ? "hud.explosive.mine" : warning.kind == Explosive::Car ? "hud.explosive.car" : "hud.explosive.grenade";
                Icon(key, x, y, 23, ink);
                const float sn = std::sin(warning.bearing), cs = std::cos(warning.bearing);
                const auto at = [&](float along, float across) { return At(640 + sn * along + cs * across, 360 - cs * along + sn * across); };
                const std::array chevron{at(120, -8), at(128, 0), at(120, 8)};
                kit::Canvas()->AddPolyline(chevron.data(), static_cast<int>(chevron.size()), ink, 0, Px(3));
            }
        });
    }

    void DpadPopupGroup(const DpadPopup& popup, const Palette& palette, float alpha) {
        Shadowed([&] {
            Anchor(Edge::Left);
            const auto ink = Fade(palette.hud, alpha * popup.alpha);
            constexpr float kCell = 10, kStep = 12, cx = 64;
            const auto family = FamilyNow();
            const float cy = family == Family::Starfield ? 515 : family == Family::Skyrim ? 545 : Classic() ? 570 : 592;
            constexpr std::array<std::pair<float, float>, 4> arms{{{0, -1}, {1, 0}, {0, 1}, {-1, 0}}};
            const auto cell = [&](float x, float y, bool lit) {
                const float x0 = x - kCell / 2, y0 = y - kCell / 2;
                if (lit) return Box(x0, y0, kCell, kCell, ink);
                kit::Canvas()->AddRect(At(x0, y0), At(x0 + kCell, y0 + kCell), Fade(ink, 0.55F), 0, 0, Px(1));
            };
            cell(cx, cy, false);
            for (std::size_t i = 0; i < arms.size(); ++i)
                cell(cx + arms[i].first * kStep, cy + arms[i].second * kStep, i == static_cast<std::size_t>(popup.pressed));
            Text(cx + 24, TextTop(cy - 10, 20, 16), 16, popup.label, ink, Align::Left, true);
        });
    }

    void PowerArmorWarningPlate(const PowerArmorWarning& warning, const Palette& palette, float alpha) {
        // Low centre: FO4 flashes it among the right meters, which the helmet's gauges hold in power armor.
        Shadowed([&] {
            Anchor(Edge::Center);
            const auto ink = Hostile(palette, alpha * warning.alpha);
            constexpr float kSize = 17, kTop = 452, kHeight = 32, kMax = 520;
            const auto text = FamilyNow() == Family::Starfield ? starfield::Upper(warning.text) : warning.text;
            const float width = std::min(TextWidth(kSize, text, true), kMax);
            auto* list = kit::Canvas();
            list->ChannelsSplit(2);
            list->ChannelsSetCurrent(1);
            Text(640, TextTop(kTop, kHeight, kSize), kSize, text, ink, Align::Center, true, kMax);
            list->ChannelsSetCurrent(0);
            Panel(640 - width / 2 - 16, kTop, width + 32, kHeight, ink);
            list->ChannelsMerge();
        });
    }

    void RewardBanner(const Reward& reward, const Palette& palette, float alpha) {
        if (NativeNotice(reward, palette, alpha)) return;
        Shadowed([&] {
            const auto lane = Lane(Layout().reward);
            const auto ink = Fade(palette.hud, Alpha(reward.age, fo76::hud::RewardLife(reward), alpha));
            float x = lane.x, y = lane.y, width = lane.width;
            const float top = y - 8;
            auto* list = kit::Canvas();
            list->ChannelsSplit(2);
            list->ChannelsSetCurrent(1);
            Icon(reward.kind == RewardKind::Discovered ? "compass.location" : "hud.quest", x + 8, y + 10, 18, ink);
            Text(x + 24, TextTop(y, 20, 15, false), 15, reward.header, ink, Align::Left, false, width - 24);
            y = Wrapped(x, y + 25, 22, width, reward.title, ink, true, Align::Left);
            if (reward.stars > 0) {
                for (int i = 0; i < reward.stars; ++i) Icon("legendary.star", x + 8 + 20 * i, y + 9, 16, ink);
                y += 25;
            }
            y = Lines(x, y + 4, width, reward.lines, ink);
            if (!reward.description.empty()) y = Wrapped(x, y + 7, 14, width, reward.description, ink, false, Align::Left);
            Text(x, TextTop(y + 6, 18, 13, false), 13, reward.prompt, ink, Align::Left, false, width);
            list->ChannelsSetCurrent(0);
            Panel(x - 12, top, width + 24, y + (reward.prompt.empty() ? 12 : 32) - top, ink);
            list->ChannelsMerge();
        });
    }

    void CurrencyFlyout(const CurrencyUpdate& update, float alpha) {
        Shadowed([&] {
            const auto lane = Lane(Layout().currency);
            const auto ink = Ink(Alpha(update.age, 2.3F, alpha));
            const auto own = currency::g_ownColors ? currency::ColorsOf(update.icon) : std::nullopt;
            const auto& appearance = modern::theme::CurrentAppearance();
            const auto art = currency::ArtOf(update.icon, modern::art::Pack(appearance.iconSet, appearance.family));
            if (own && own->logo && fusionui::icons::HasArt(art)) {
                // Drawn layer by layer: a pack's black rim (`<art>.back`, Skyrim) under the whole icon would hide the disc.
                const auto layers = currency::LayersOf(*own, currency::SolidDisc(art));
                const auto centre = At(lane.x + 12, lane.y + 13);
                const float a = static_cast<float>(ink >> IM_COL32_A_SHIFT & 0xFF) / 255;
                const auto back = std::string(art) + ".back";
                const bool rim = fusionui::icons::HasArt(back);
                if (rim) fusionui::icons::Draw(kit::Canvas(), back, centre, Px(23), fusionui::Palette4{IM_COL32_BLACK, IM_COL32_BLACK, IM_COL32_BLACK, IM_COL32_BLACK}, a, true);
                kit::Canvas()->AddCircleFilled(centre, Px(23 * layers.radius), IconInk(layers.disc, ink));
                fusionui::icons::Draw(kit::Canvas(), art, centre, Px(23), layers.mask | IM_COL32_A_MASK, a, !rim);
            } else
                Icon(update.icon, lane.x + 12, lane.y + 13, 23, own ? IconInk(own->body, ink) : ink);
            const float progress = std::clamp((update.age - 0.35F) / 0.5F, 0.0F, 1.0F);
            const auto total = static_cast<long long>(update.before) + std::llround(static_cast<double>(update.change) * progress);
            Text(lane.x + 32, lane.y, 21, std::to_string(total), ink);
            Text(lane.x + lane.width, lane.y + 3, 16, std::format("{:+}", update.change), ink, Align::Right);
            Line(lane.x, lane.y + 31, lane.x + lane.width, lane.y + 31, Fade(ink, 0.5F));
            ReserveLeft(lane, lane.y + 31);
        });
    }

    void ChallengeUpdate(const ChallengeProgress& progress, float alpha) {
        Shadowed([&] {
            const auto lane = Lane(Layout().challenge);
            const auto ink = Ink(Alpha(progress.age, fo76::hud::ChallengeFlyoutLife(), alpha));
            Panel(lane.x, lane.y, lane.width, 81, ink);
            Wrapped(lane.x + 12, lane.y + 8, 15, lane.width - 85, progress.text, ink, false, Align::Left);
            Text(lane.x + lane.width - 12, lane.y + 9, 17, std::format("{}/{}", progress.current, progress.total), ink, Align::Right);
            Bar(lane.x + 12, lane.y + 65, lane.width - 24, 4, progress.total > 0 ? static_cast<float>(progress.current) / progress.total : 0, ink);
            ReserveLeft(lane, lane.y + 81);
        });
    }

    void ChallengeComplete(const ChallengeDone& done, float alpha) {
        Shadowed([&] {
            const auto lane = Lane(Layout().challenge);
            const auto ink = Ink(Alpha(done.age, fo76::hud::ChallengeFlyoutLife(), alpha));
            Panel(lane.x, lane.y, lane.width, 91, ink);
            Text(lane.x + 12, lane.y + 5, 15, done.header, ink, Align::Left, true, lane.width - 24);
            const float y = Wrapped(lane.x + 12, lane.y + 27, 14, lane.width - 80, done.text, ink, false, Align::Left);
            if (done.rewardIcon.empty())
                Text(lane.x + 12, y + 4, 15, done.rewardLabel + " " + done.rewardValue, ink, Align::Left, true, lane.width - 85);
            else {
                Icon(done.rewardIcon, lane.x + 21, y + 13, 18, ink);
                Text(lane.x + 34, y + 4, 15, done.rewardValue, ink, Align::Left, true, lane.width - 107);
            }
            Image(done.rewardImage, lane.x + lane.width - 67, lane.y + 27, 53, 53, static_cast<float>(ink >> IM_COL32_A_SHIFT) / 255);
            ReserveLeft(lane, lane.y + 91);
        });
    }

    void TeamRows(std::span<const TeamMember> team, const Palette& palette, float alpha, const TeamLook& look) {
        // One gap from the portrait to the text and from the bar's end to the icons after it.
        constexpr float kTeamGap = 6;
        Shadowed([&] {
            Anchor(Edge::Left);
            // Rows stand on each style's bottom-left vitals (FO4 HP label, FO3 / FNV bracket upright, Starfield watch disc,
            // Skyrim magicka meter). FO4's and Skyrim's magicka rows sit under the team, so the rows rise over them.
            const bool magicka = core::hud::styles::MagickaDrawn();
            const auto [edge, bottom] = Classic()                         ? std::pair{53.0F, 592.0F}
                                        : FamilyNow() == Family::Starfield ? std::pair{108.37F - 74, 544.0F}
                                        : FamilyNow() == Family::Skyrim    ? std::pair{121.3F, magicka ? 592.0F : 624.0F}
                                                                           : std::pair{61.0F, magicka ? 594.0F : 624.0F};
            // The compact health ring (3 out, 3 wide) is the outer edge then, so it is what lines up.
            const bool ring = look.compact && look.shape == TeamLook::Shape::Circle;
            const float top = FamilyNow() == Family::Skyrim ? 106.0F : 60.0F;  // Skyrim's compass spans the second column.
            // Name, bar(s) and the line under them; a row as tall as its tallest block keeps the next row clear of it.
            const float nameCaps = CapHeight(15, true), subCaps = CapHeight(11, false);
            const auto bars = [&](const TeamMember& m) { return 4.0F + (m.ap >= 0 && !ring ? 4.0F : 0.0F); };
            const auto block = [&](const TeamMember& m) {
                const bool line = !m.subtitle.empty() || m.stimpaks >= 0 || m.grenades >= 0;
                return nameCaps + 7 + bars(m) + (line ? 5 + subCaps : 0);
            };
            float tallest = 0;
            if (!look.compact)
                for (const auto& m : team) tallest = std::max(tallest, block(m));
            const auto grid = fusionhud::teamlayout::Fit(team.size(), bottom - top, std::max(1.0F, look.portrait / Scale()), 8, std::max(43.0F, tallest + 8));
            const float side = grid.side, left = edge + (ring ? 4.5F : 0.0F);
            const float rowHeight = grid.columns > 1 ? std::max(side, 43.0F) : side;
            const float weapon = grid.columns > 1 ? 44.0F : 64.0F;
            const float fixed = side + kTeamGap + 26 + (look.weapon ? weapon : 0) + 12;
            const float width = look.compact ? 45.0F : std::clamp((610 - left) / static_cast<float>(grid.columns) - fixed, 96.0F, 175.0F);
            for (std::size_t i = 0; i < team.size(); ++i) {
                const auto& member = team[i];
                const float x = left + grid.Column(i) * (fixed + width), y = bottom - rowHeight - grid.AboveBottom(i);
                const auto ink = Fade(member.downed ? WarningInk(palette) : uicolors::Color(uicolors::Role::Friendly, palette.hud), alpha);
                const float rounding = look.shape == TeamLook::Shape::Circle ? side / 2 : look.shape == TeamLook::Shape::Rounded ? 5.0F : 0;
                // Without a tile the shadow is the portrait's own cut-out, so "none" leaves no square behind it.
                if (look.shadow && look.background)
                    kit::Canvas()->AddRectFilled(At(x + 2, y + 2), At(x + side + 2, y + side + 2), Fade(IM_COL32_BLACK, alpha * 0.7F * look.backgroundOpacity), Px(rounding));
                else if (look.shadow && member.portrait)
                    kit::Canvas()->AddImageRounded(member.portrait, At(x + 2, y + 2), At(x + side + 2, y + side + 2), {0, 0}, {1, 1},
                                                   Fade(IM_COL32_BLACK, alpha * 0.7F), Px(rounding));
                if (look.background) kit::Canvas()->AddRectFilled(At(x, y), At(x + side, y + side), Fade(look.background, alpha * look.backgroundOpacity), Px(rounding));
                Image(member.portrait, x, y, side, side, alpha, rounding, look.tint ? ink | IM_COL32_A_MASK : IM_COL32_WHITE);
                if (!member.portrait) Icon(member.downed ? "hud.revive" : "compass.teammate", x + side / 2, y + side / 2, side * 0.7F, ink);
                // Soft: outlines stepping outward, each fainter, instead of one hard line.
                if (look.border)
                    for (int k = 0, layers = look.softBorder ? 4 : 1; k < layers; ++k)
                        kit::Canvas()->AddRect(At(x - k, y - k), At(x + side + k, y + side + k), Fade(ink, look.softBorder ? 0.75F * (1 - k / 4.0F) : 1),
                                               Px(rounding + k), 0, Px(1));
                const float tx = x + side + kTeamGap;
                // Name, bar and subtitle stand centred on the portrait's height, spaced by each style's own capitals (the
                // families draw one size at different heights) with room for descenders under the name.
                const bool ap = member.ap >= 0 && !ring;
                const float under = bars(member);
                const float ty = y + std::max(0.0F, (side - block(member)) / 2), barY = look.compact ? y + side / 2 : ty + nameCaps + 7;
                if (!look.compact) {
                    const auto title = member.downed ? ink : Fade(fusionui::fo76::theme::HudTint(fusionui::fo76::theme::Gold, palette.hud), alpha);
                    Text(tx - Bearing(15, member.name, true), TextTop(ty, nameCaps, 15, true), 15, member.name, title, Align::Left, true, width - 35);
                    if (member.level >= 0) Text(tx + width - 3, TextTop(ty, nameCaps, 12, true), 12, std::to_string(member.level), ink, Align::Right);
                    // Under the bar, as fo76 has it: most rows have no subtitle, and above the bar it left a blank line.
                    const float lineTop = TextTop(barY + under + 5, subCaps, 11, false);
                    float right = tx + width;
                    const auto count = [&](std::string_view icon, int n) {
                        if (n < 0) return;
                        const auto text = std::to_string(n);
                        Text(right, lineTop, 11, text, ink, Align::Right);
                        right -= TextWidth(11, text, false) + 2;
                        Icon(icon, right - subCaps / 2 - 1, barY + under + 5 + subCaps / 2, subCaps + 4, ink);
                        right -= subCaps + 4 + 6;
                    };
                    count("hud.explosive.grenade", member.grenades);
                    count("item.type.stimpak", member.stimpaks);
                    Text(tx - Bearing(11, member.subtitle, false), lineTop, 11, member.subtitle, ink, Align::Left, false, right - tx - 4);
                }
                const float rads = std::clamp(member.rads, 0.0F, 1.0F), health = std::clamp(member.health, 0.0F, 1 - rads);
                if (ring) {
                    constexpr float pi = 3.14159265F;
                    const auto arc = [&](float from, float to, ImU32 color) {
                        if (to <= from) return;
                        kit::Canvas()->PathArcTo(At(x + side / 2, y + side / 2), Px(side / 2 + 3), -pi / 2 + from * 2 * pi, -pi / 2 + to * 2 * pi);
                        kit::Canvas()->PathStroke(color, 0, Px(3));
                    };
                    arc(0, 1, Fade(ink, 0.2F));
                    arc(0, health, ink);
                    arc(1 - rads, 1, Fade(RadsInk(palette), alpha));
                } else {
                    Bar(tx, barY, width, 4, health, ink);
                    if (rads > 0) Box(tx + width * (1 - rads), barY, width * rads, 4, Fade(RadsInk(palette), alpha));
                    if (ap) Bar(tx, barY + 6, width, 2, member.ap, ink);
                }
                if (member.leader) Icon("hud.team.leader", x + 5, y - 4, 15, ink);
                if (member.status != TeamMember::Status::None) {
                    // On the portrait's corner: a dark disc keeps it readable over the picture.
                    kit::Canvas()->AddCircleFilled(At(x + 7, y + side - 7), Px(9), Fade(IM_COL32_BLACK, alpha * 0.75F));
                    fusionui::screens::hud::TeamStatusIcon(kit::Canvas(), [](float px, float py) { return At(px, py); }, x + 7, y + side - 7, 12,
                                                           ink, static_cast<int>(member.status));
                }
                if (member.levelUp) Icon("hud.levelup", tx + width + kTeamGap + 9, ty + nameCaps / 2, 18, ink);
                constexpr std::string_view voice[] = {"", "hud.voice.mic", "hud.voice.speaking", "hud.voice.muted", "hud.voice.channel"};
                if (member.voice != TeamMember::Voice::None) Icon(voice[static_cast<int>(member.voice)], tx + width + kTeamGap + 7, barY + 2, 14, ink);
                if (look.weapon && !member.weapon.empty()) {
                    const float wx = tx + width + 26, wy = y + side / 2 - 12;
                    fusionhud::conditionart::Draw(kit::Canvas(), member.weapon, wx, wy, wx + weapon, wy + 24, 1, ink, ink,
                                                  [](float px, float py) { return At(px, py); });
                }
            }
        });
    }

    void RevivePrompt(const Revive& revive, float alpha) {
        Shadowed([&] {
            const Palette palette = Recolored(Palette{}, colorblind::Current());
            Anchor(Edge::Center);
            const auto ink = Ink(alpha);
            Panel(450, 460, 380, 100, ink);
            Text(640, 468, 21, revive.title, ink, Align::Center, true, 350);
            Text(640, 499, 19, std::to_string(revive.seconds), Hostile(palette, alpha), Align::Center);
            Text(640, 528, 14, revive.hint, ink, Align::Center, false, 350);
            if (revive.hold > 0) Bar(480, 553, 320, 4, revive.hold, ink);
        });
    }

    void CampHintBanner(const CampHint& hint, const Palette& palette, float alpha) {
        Shadowed([&] {
            Anchor(Edge::Center);
            const auto ink = Fade(palette.hud, alpha);
            Text(640, 404, 17, hint.text, ink, Align::Center, true, 500);
            Text(640, 431, 13, hint.key.empty() ? hint.action : "[" + hint.key + "] " + hint.action, ink, Align::Center, false, 500);
        });
    }

    void PromptPanelOverlay(const PromptPanel& panel, const Palette& palette, float alpha) {
        Shadowed([&] {
            Anchor(Edge::Center);
            const auto ink = Fade(palette.hud, alpha);
            constexpr float kGap = 22, kRowWidth = 900;
            // A key naming pad buttons ("Xenon_A") draws their glyphs while a pad is in use.
            struct Item {
                std::string key;
                std::vector<std::uint32_t> pads;
                const std::string* label;
                float keyWidth = 0, width = 0;
            };
            std::vector<std::vector<Item>> rows(1);
            float row = 0;
            for (const auto& prompt : panel.prompts) {
                Item item{"[" + prompt.key + "]", fusionhud::hintbar::NamedPads(prompt.key), &prompt.label};
                item.keyWidth = KeyWidth(14, item.key, item.pads);
                item.width = item.keyWidth + 5 + TextWidth(14, prompt.label, HintBold());
                if (!rows.back().empty() && row + kGap + item.width > kRowWidth) {
                    rows.emplace_back();
                    row = 0;
                }
                row += (rows.back().empty() ? 0 : kGap) + item.width;
                rows.back().push_back(std::move(item));
            }
            const float height = 26 + (panel.subtitle.empty() ? 0 : 20) + (panel.status.empty() ? 0 : 20) + 20 * static_cast<float>(rows.size());
            // Stock compass markers reach up to 611 of the 720 stage; the panel ends above them.
            float y = 600 - height;
            Text(640, y, 18, panel.title, ink, Align::Center, true, kRowWidth);
            y += 26;
            if (!panel.subtitle.empty()) {
                Text(640, y, 14, panel.subtitle, ink, Align::Center, false, kRowWidth);
                y += 20;
            }
            if (!panel.status.empty()) {
                Text(640, y, 14, panel.status, Hostile(palette, alpha), Align::Center, false, kRowWidth);
                y += 20;
            }
            for (const auto& items : rows) {
                float total = kGap * static_cast<float>(items.empty() ? 0 : items.size() - 1);
                for (const auto& item : items) total += item.width;
                float x = 640 - total / 2;
                for (const auto& item : items) {
                    Key(x, y, 14, item.key, item.pads, ink);
                    Text(x + item.keyWidth + 5, y, 14, *item.label, ink, Align::Left, HintBold());
                    x += item.width + kGap;
                }
                y += 20;
            }
        });
    }

    void ReputationMeter(const ReputationUpdate& update, const Palette& palette, float alpha) {
        Shadowed([&] {
            const auto lane = Lane(Layout().reputation);
            const auto ink = Fade(palette.hud, Alpha(update.age, ReputationLife(update), alpha));
            const auto fill = update.loss ? Hostile(palette, static_cast<float>(ink >> IM_COL32_A_SHIFT) / 255) : ink;
            Panel(lane.x, lane.y, lane.width, 114, ink);
            Text(lane.x + 12, lane.y + 5, 15, update.title, ink, Align::Left, true, lane.width - 24);
            Text(lane.x + 12, lane.y + 30, 12, update.standing, ink, Align::Left, false, lane.width - 24);
            if (update.levelUp) Text(lane.x + lane.width / 2, lane.y + 75, 16, update.banner, ink, Align::Center, true, lane.width - 24);
            else {
                Icon(ReputationFace(update.faction, update.leftTier), lane.x + 22, lane.y + 75, 28, ink);
                Icon(ReputationFace(update.faction, update.rightTier), lane.x + lane.width - 22, lane.y + 75, 28, ink);
                Bar(lane.x + 47, lane.y + 72, lane.width - 94, 6, ReputationFill(update), fill);
            }
        });
    }

    void RadioFlyoutPanel(const RadioFlyout& radio, const Palette& palette, float alpha) {
        Shadowed([&] {
            const auto lane = Lane(Layout().radio);
            const float fade = radio.offAge >= 0 ? 1 - std::clamp(radio.offAge / kRadioRollOff, 0.0F, 1.0F) : std::clamp(radio.age / kRadioRollOn, 0.0F, 1.0F);
            const auto ink = Fade(palette.hud, alpha * fade);
            Panel(lane.x, lane.y, lane.width, 70, ink);
            Icon(radio.portrait, lane.x + 28, lane.y + 35, 42, ink);
            Text(lane.x + 60, lane.y + 6, 17, radio.speaker, ink, Align::Left, true, lane.width - 72);
            for (int i = 0; i < 24; ++i) {
                const float height = radio.speaking ? 4 + 14 * std::fabs(std::sin(radio.age * 8 + i * 1.3F)) : 2;
                Box(lane.x + 62 + i * 8, lane.y + 48 - height / 2, 3, height, ink);
            }
            Anchor(Edge::Center);
            float widest = 0, bottom = 570;
            hudDraw::WrapLines(16, 740, radio.subtitle, false, [&](std::string_view line) {
                widest = std::max(widest, TextWidth(16, line, false));
                bottom += 21;
            });
            if (widest > 0) SubtitleBacking(widest, 570, bottom, palette, alpha * fade);
            Wrapped(640, 570, 16, 740, radio.subtitle, ink, false, Align::Center);
        });
    }

    void CasinoWidget(const CasinoResult& result, const Palette& palette, float alpha) {
        Shadowed([&] {
            const auto lane = Lane(Layout().casino);
            const auto ink = Fade(palette.hud, Alpha(result.age, kCasinoLife, alpha));
            Panel(lane.x, lane.y, lane.width, 112, ink);
            const bool reveal = result.age >= (result.game == CasinoResult::Game::Roulette ? 200.0F : 160.0F) / 30;
            Text(lane.x + lane.width / 2, lane.y + 5, 18, reveal ? result.verdict : std::string{}, ink, Align::Center, true, lane.width - 24);
            const auto color = result.color == CasinoResult::Color::Red ? Fade(palette.hostile, static_cast<float>(ink >> IM_COL32_A_SHIFT) / 255) : ink;
            Text(lane.x + 30, lane.y + 32, 31, reveal ? std::to_string(result.number) : "...", color, Align::Left, true, 85);
            Text(lane.x + 115, lane.y + 43, 16, reveal ? result.colorName : std::string{}, ink, Align::Left, false, lane.width - 130);
            if (reveal && result.game == CasinoResult::Game::Roulette && result.color != CasinoResult::Color::None) {
                const auto swatch = result.color == CasinoResult::Color::Red ? palette.hostile : result.color == CasinoResult::Color::Green ? IM_COL32(50, 155, 76, 255) : IM_COL32_BLACK;
                Box(lane.x + lane.width - 34, lane.y + 42, 19, 19, Fade(swatch, static_cast<float>(ink >> IM_COL32_A_SHIFT) / 255));
                kit::Canvas()->AddRect(At(lane.x + lane.width - 34, lane.y + 42), At(lane.x + lane.width - 15, lane.y + 61), ink, 0, 0, Px(1));
            }
            Text(lane.x + 12, lane.y + 86, 12, result.bet, ink, Align::Left, false, lane.width - 24);
        });
    }

    void CasinoFanfareBurst(const CasinoFanfare& fanfare, const Palette& palette, float alpha) {
        Shadowed([&] {
            const auto lane = Lane(Layout().casino);
            const auto ink = Fade(palette.hud, Alpha(fanfare.age, kFanfareLife, alpha));
            Panel(lane.x, lane.y - 54, lane.width, 42, ink);
            const bool derby = fanfare.kind == CasinoFanfare::Kind::DerbyWin || fanfare.kind == CasinoFanfare::Kind::DerbyLose;
            const bool loss = fanfare.kind == CasinoFanfare::Kind::SlotsLose || fanfare.kind == CasinoFanfare::Kind::DerbyLose;
            const int count = fanfare.kind == CasinoFanfare::Kind::Slots5 ? 5 : derby ? 1 : 3;
            for (int i = 0; i < count; ++i) {
                const float x = lane.x + lane.width / 2 + (i - (count - 1) / 2.0F) * 35;
                Icon(derby ? (loss ? "casino.derby.lose" : "casino.derby.win") : "currency.caps.hud", x, lane.y - 33, 25, ink);
                if (loss) { Line(x - 12, lane.y - 45, x + 12, lane.y - 21, ink, 2); Line(x + 12, lane.y - 45, x - 12, lane.y - 21, ink, 2); }
            }
        });
    }

    void VatsLabels(const VatsOverlay& vats, const Palette& palette, float alpha) {
        Shadowed([&] {
            Anchor(Edge::Center);
            const auto positions = VatsLayout(vats.parts);
            for (std::size_t i = 0; i < vats.parts.size(); ++i) {
                const auto& part = vats.parts[i];
                if (!part.visible) continue;
                const bool selected = static_cast<int>(i) == vats.selected;
                const auto ink = Fade(palette.hud, alpha * (selected ? VatsPulse(vats.age) : 0.65F));
                const float x = positions[i].x / Scale(), y = positions[i].y / Scale();
                if (selected) Panel(x - 75, y - 30, 150, 65, ink);
                Text(x, y - 24, selected ? 23.0F : 17.0F, std::format("{}%", part.chance), ink, Align::Center);
                if (selected) Text(x, y + 9, 13, part.name, ink, Align::Center, true, 140);
                if (selected || part.health < 1) Bar(x - 47, y + 37, 94, 3, part.health, ink);
            }
            if (vats.critical) Text(640, 603, 18, fusionhud::i18n::Text("$FusionHUD_CriticalCaps", "CRITICAL"), Fade(palette.hud, alpha), Align::Center);
        });
    }

    // FO4 brackets the whole message list (Messages_mc bShowBrackets, bUseShadedBackground, padding 6 x 2) and leaves the
    // objective popups bare; its rows hold at 0.85 alpha (HUDMessageItemInternal_mc) while the brackets stay at the list's.
    void MessageList(const Messages& list, const Palette& palette, float alpha) {
        // The reservation is read and written once: Shadowed runs the drawing several times in FO3 / FNV.
        const bool fo4 = FamilyNow() == Family::Fallout4, starfield = FamilyNow() == Family::Starfield;
        if (starfield) return StarfieldMessages(list, palette, alpha);
        const float start = NoticeTop(Anchors().messages);
        // FO4's ObjectiveUpdates_mc is its own slot under the quest notice and the XP meter (308, 65 lower while
        // XPMeter_mc shows): each row on a shaded strip 346 wide, its text 28 in, the box only once completed.
        const float objectivesStart = NoticeTop(Anchors().objectives, NoticeGroup::Quest);
        float objectivesY = objectivesStart;
        if (fo4)
            Shadowed([&] {
                fusionui::fo4::hud::Part objectives(fusionui::fo4::hud::LayoutId::Objectives);
                Anchor(Edge::Left);
                constexpr float kX = 64, kWidth = 346, kIndent = 28, kSize = 17;
                objectivesY = objectivesStart;
                for (const auto& objective : list.objectives) {
                    const auto ink = Fade(palette.hud, alpha * objective.alpha);
                    const float height = std::max(26.0F, WrappedHeight(kSize, kWidth - kIndent - 8, objective.text, false) + 6);
                    hudDraw::Fo4Shaded(kX, objectivesY, kX + kWidth, objectivesY + height, ink);
                    if (objective.completed) {
                        const float box = 10, top = objectivesY + (height - box) / 2;
                        kit::Canvas()->AddRect(At(kX + 9, top), At(kX + 9 + box, top + box), ink, 0, 0, Px(1.5F));
                        Box(kX + 11, top + 2, box - 4, box - 4, ink);
                    }
                    Wrapped(kX + kIndent, objectivesY + 3, kSize, kWidth - kIndent - 8, objective.text, ink, false, Align::Left);
                    objectivesY += height + 4;
                }
            });
        if (fo4 && !list.objectives.empty()) ReserveNotice(objectivesY, NoticeGroup::Quest);
        float y = start;
        Shadowed([&] {
            Anchor(Edge::Left);
            // FO4's lines wrap at 420, clear of the enemy meter (its bar 540..740) at the top centre.
            const float x = fo4 ? 63.0F : Classic() ? 53.0F : 45.0F, width = 420.0F, size = fo4 ? 17.0F : 15.0F;
            y = start;
            float messagesRight = x, messagesAlpha = 0;
            const auto row = [&](std::string_view text, ImU32 ink, float indent) {
                const float height = std::max(size + 5, PadWrappedHeight(size, width - indent, text, false)) + 4;
                const float right = x + indent + std::min(width - indent, PadTextWidth(size, text, false));
                PadWrapped(x + indent, y, size, width - indent, text, ink, false, Align::Left);
                y += height + 4;
                return right;
            };
            for (const auto& message : list.messages) {
                // FO4's hudmenu stores isWarning but never tints by it: every message takes the HUD colour.
                const auto ink = Fade(palette.hud, alpha * message.alpha);
                if (message.radio) Icon("hud.radio", x + 8, y + size / 2 + 2, size, ink);
                messagesRight = std::max(messagesRight, row(message.text, ink, message.radio ? 20.0F : 0.0F));
                messagesAlpha = std::max(messagesAlpha, message.alpha / 0.85F);
            }
            if (fo4 && !list.messages.empty())
                Fo4BracketBox(x - 8, start - 4, messagesRight + 8, y - 2, Fade(palette.hud, alpha * std::min(1.0F, messagesAlpha)));
            fusionui::fo4::hud::Part objectives(fusionui::fo4::hud::LayoutId::Objectives);
            Anchor(Edge::Left);
            for (const auto& objective : list.objectives) {
                if (fo4) break;
                const auto ink = Fade(palette.hud, alpha * objective.alpha);
                const float box = size * 0.6F, top = y + (size + 5 - box) / 2;
                kit::Canvas()->AddRect(At(x, top), At(x + box, top + box), ink, 0, 0, Px(1.5F));
                if (objective.completed) Box(x + 2, top + 2, box - 4, box - 4, ink);
                row(objective.text, ink, box + 8);
            }
        });
        if (!list.messages.empty() || (!fo4 && !list.objectives.empty())) ReserveNotice(y);
    }

    float SubtitleBottom(float bottom, float height, float halfWidth) {
        using Id = kit::hud::LayoutId;
        constexpr std::array kBottomHud{Id::Health, Id::Radiation, Id::Ap, Id::Magicka, Id::Weapon, Id::Grenades, Id::Needs, Id::Effects,
                                        Id::FusionCore, Id::Compass, Id::Experience, Id::Currency, Id::Crit, Id::Encounter, Id::Fatigue, Id::Flashlight,
                                        Id::PowerArmorWarning};
        constexpr float kGap = 8;
        // Raising the lines past one part can take them into another above it.
        for (bool moved = true; moved;) {
            moved = false;
            for (const auto id : kBottomHud) {
                const auto box = kit::hud::layout::Box(id);
                if (box.Empty()) continue;
                const auto low = kit::hud::ScreenToStage({box.x0, box.y0}), high = kit::hud::ScreenToStage({box.x1, box.y1});
                const float x0 = low.x / Scale(), y0 = low.y / Scale(), x1 = high.x / Scale(), y1 = high.y / Scale();
                // A part the player moved to the top half is no bottom HUD.
                if (y0 < 360 || x1 <= 640 - halfWidth || x0 >= 640 + halfWidth || y1 <= bottom - height || y0 - kGap >= bottom) continue;
                bottom = y0 - kGap;
                moved = true;
            }
        }
        return bottom;
    }

    void SubtitleBacking(float textWidth, float top, float bottom, const Palette& palette, float alpha) {
        if (!g_subtitleBackground || CurrentHaloPass() == HaloPass::Halo) return;
        // Starfield's dialogue options are plates of their own, not a Panel; Fallout 4's have nothing behind them, and its
        // shaded background (the HUD colour, dimmed) leaves text of that colour hard to read over bright ground.
        const auto fill = FamilyNow() == Family::Starfield  ? Fade(modern::theme::SchemeFill(starfield::kGlassRow), alpha)
                          : FamilyNow() == Family::Fallout4 ? Fade(modern::theme::Backdrop(fo76::theme::MenuPanel), alpha)
                                                            : PanelFill(Fade(palette.hud, alpha));
        constexpr float kPadX = 12, kPadY = 4;
        core::framebacking::ClassicBacking(kit::Canvas(), At(640 - textWidth / 2 - kPadX, top - kPadY), At(640 + textWidth / 2 + kPadX, bottom + kPadY), fill, Px(1));
    }

    void SubtitleText(const Subtitle& subtitle, const Palette& palette, float alpha) {
        if (FamilyNow() == Family::Starfield) return StarfieldSubtitle(subtitle, palette, alpha);
        Shadowed([&] {
            Anchor(Edge::Center);
            const auto ink = Fade(palette.hud, alpha * subtitle.alpha);
            const bool ownLine = FamilyNow() == Family::Fallout4;
            const float size = FamilyNow() == Family::Fallout4 ? 18.0F : 16.0F, width = 760;
            const auto text = ownLine || subtitle.speaker.empty() ? subtitle.text : subtitle.speaker + ": " + subtitle.text;
            const float height = WrappedHeight(size, width, text, false) + (ownLine && !subtitle.speaker.empty() ? size + 6 : 0);
            float widest = ownLine ? std::min(TextWidth(size, subtitle.speaker, true), width) : 0;
            hudDraw::WrapLines(size, width, text, false, [&](std::string_view line) { widest = std::max(widest, TextWidth(size, line, false)); });
            const float bottom = SubtitleBottom(640, height, widest / 2);
            float y = bottom - height;
            SubtitleBacking(widest, y, bottom, palette, alpha * subtitle.alpha);
            if (ownLine && !subtitle.speaker.empty()) {
                Text(640, y, size, subtitle.speaker, ink, Align::Center, true, width);
                y += size + 6;
            }
            Wrapped(640, y, size, width, text, ink, false, Align::Center);
        });
    }

    // FO4 shows the movie top left (QuestVaultBoy_mc, 160 high at 550:400) over QuestUpdates_mc; FO3 / FNV show a smaller
    // one there; Starfield (no vanilla movie) does the same, since centred it ran into the target-anchored enemy tag;
    // Skyrim centres it. The game draws the movie itself.
    void VaultBoyFrame(const VaultBoySlot& slot, const Palette& palette, float alpha) {
        const bool fo4 = FamilyNow() == Family::Fallout4, starfield = FamilyNow() == Family::Starfield;
        const bool left = fo4 || Classic() || starfield;
        Anchor(left ? Edge::Left : Edge::Center);
        const float height = left && !fo4 ? 120.0F : 160.0F;
        const float width = height * 550 / 400;
        const float x = fo4 ? 64.0F : starfield ? 28.0F : Classic() ? 53.0F : left ? 45.0F : 640 - width / 2;
        const auto anchors = Anchors();
        const bool skyrim = FamilyNow() == Family::Skyrim;
        const float y = !left ? (skyrim ? NoticeTop(130, NoticeGroup::Center) : 130.0F)
                      : anchors.questGroup == NoticeGroup::Quest ? std::max(anchors.vaultBoy, BelowClock(false, anchors.messages)) : NoticeTop(anchors.vaultBoy, anchors.questGroup);
        if (slot.preview) {
            const auto ink = Fade(palette.hud, alpha);
            kit::Canvas()->AddRect(At(x, y), At(x + width, y + height), ink, 0, 0, Px(1.5F));
            Text(x + width / 2, y + height / 2 - 8, 14, fusionhud::i18n::Text("$FusionHUD_VaultBoyCaps", "VAULT BOY"), ink, Align::Center, true, width);
        } else {
            fusionhud::styles::RecordBox(kit::Canvas(), At(x, y), At(x + width, y + height));
        }
        if (left && (slot.playing || slot.preview)) ReserveNotice(y + height + 8, anchors.questGroup);
        // The game puts its movie in this box on any frame it lays the box out, playing or not; a classic notice keyed
        // to `playing` drew its text where the movie then landed.
        if (left && (slot.playing || slot.preview || Classic())) NoticeCard(y, x + width, y + height);
        if (skyrim && (slot.playing || slot.preview)) ReserveNotice(y + height + 8, NoticeGroup::Center);
    }

    void LocationText(const LocationName& location, const Palette& palette, float alpha) {
        Shadowed([&] {
            const auto ink = Fade(palette.hud, alpha * location.alpha);
            switch (FamilyNow()) {
            case Family::Skyrim:
                Anchor(Edge::Right);
                Text(1205, BelowClock(true, 40), 18, location.text, ink, Align::Right, false, 420);
                break;
            case Family::Starfield:
                // hudmessagesmenu LocationTextAnim: LocationText_tf ($MAIN_Font 36, #39ABC2) centred under the place's
                // icon (LocationIcon_mc 70 above it), high in the middle. The watch keeps the place's name after.
                Anchor(Edge::Center);
                Icon("compass.location", 640, 73, 26, Fade(starfield::kLocation, alpha * location.alpha));
                Text(640, 92, 24, starfield::Upper(location.text), Fade(starfield::kLocation, alpha * location.alpha), Align::Center, true, 880);
                break;
            case Family::Fallout4:
                // LeftMeters_mc.LocationText_mc.RegionText: (61, 578)-(447, 608), regular 20, inside its 2-unit gutter.
                Anchor(Edge::Left);
                Text(63, 580, 17, location.text, ink, Align::Left, false, 384);
                break;
            default:
                Anchor(Edge::Center);
                Text(640, 700, 15, location.text, ink, Align::Center, true, 420);
                break;
            }
        });
    }
}

void fusionui::screens::hud::SetSubtitleBackground(bool on) { styles::overlays::g_subtitleBackground = on; }
void fusionui::screens::hud::SetCurrencyColors(bool on) { styles::currency::g_ownColors = on; }
void fusionui::screens::hud::SetReverseBars(bool on) { styles::bars::g_reverse = on; }
void fusionui::screens::hud::SetNecWeaponBarFlipped(bool on) { styles::bars::g_necWeaponFlipped = on; }
void fusionui::screens::hud::SetConditionDirection(std::string_view direction) { styles::bars::g_weaponEnd = fusionhud::conditionfill::Parse(direction); }
