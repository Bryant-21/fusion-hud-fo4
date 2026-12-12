#include "styles/common/Overlays.h"
#include "styles/HudWidgets.h"
#include "fusionui/GameIcons.h"
#include "fusionui/Icons.h"
#include "styles/starfield/Palette.h"
#include "fusionui/Colorblind.h"
#include <numbers>

// Positions follow HUDMarkerData::CalculateFloatingMarkerPositionAndVisiblity: only on screen and in front, no edge
// clamp; FO4's distance fade is already in the marker's alpha.
namespace fusionui::styles::overlays {
    namespace {
        using namespace hudDraw;
        using modern::theme::Family;

        // HUDMenu.swf's FloatingTarget frames (Quest / Location / Enemy, QuestDoor, PlayerSet, Recon / EnemyTargeted), traced:
        // FO4 stage units about the marker's point, in the HUD colour, or the hostile one (SetToHUDColor).
        void Fo4Marker(MarkerType type, float x, float y, ImU32 ink) {
            switch (type) {
            case MarkerType::QuestDoor: {
                // Shape 392, hung right of and below the point.
                const auto frame = [&](float x0, float y0, float x1, float y1, float ix0, float iy0, float ix1, float iy1) {
                    Box(x + x0, y + y0, x1 - x0, iy0 - y0, ink);
                    Box(x + x0, y + iy1, x1 - x0, y1 - iy1, ink);
                    Box(x + x0, y + iy0, ix0 - x0, iy1 - iy0, ink);
                    Box(x + ix1, y + iy0, x1 - ix1, iy1 - iy0, ink);
                };
                frame(-0.55F, 15.8F, 25.05F, 49.35F, 1.9F, 18.3F, 22.55F, 46.9F);
                frame(4.5F, 21.3F, 19.95F, 28.8F, 7, 23.8F, 17.5F, 26.35F);
                kit::Canvas()->AddCircleFilled(At(x + 18.45F, y + 34.55F), Px(1.77F), ink, 12);
                Box(x + 6.65F, y - 5.2F, 11.4F, 11.4F, ink);
                Box(x + 11.35F, y + 6.2F, 2, 11.05F, ink);
                break;
            }
            case MarkerType::PlayerSet:
                // Shape 397.
                Box(x - 6.4F, y - 21.15F, 12.8F, 1.1F, ink);
                Box(x - 6.4F, y - 9.2F, 12.8F, 0.9F, ink);
                Box(x - 6.4F, y - 20.05F, 1, 10.85F, ink);
                Box(x + 5.4F, y - 20.05F, 1, 10.85F, ink);
                Box(x - 0.75F, y - 8.3F, 1.5F, 8.4F, ink);
                break;
            case MarkerType::Recon:
            case MarkerType::EnemyTargeted: {
                // Shape 395, placed 8.4 above the point.
                const ImVec2 points[]{At(x + 5.25F, y - 8.45F), At(x, y), At(x - 5.2F, y - 8.4F), At(x + 0.05F, y - 16.85F)};
                kit::Canvas()->AddConvexPolyFilled(points, 4, ink);
                break;
            }
            default:
                // Shape 390.
                Box(x - 5, y - 19.6F, 10, 10, ink);
                Box(x - 0.75F, y - 9.6F, 1.5F, 9.7F, ink);
                break;
            }
        }

        std::string_view Art(Family family, const WorldMarker& marker) {
            const auto type = marker.type;
            const std::string_view pack = family == Family::Skyrim ? "skyrim" : family == Family::Starfield ? "starfield"
                                        : family == Family::Fallout3 ? "fo3" : "fnv";
            if (type == MarkerType::PlayerSet) return PinArt(family);
            constexpr std::string_view kKeys[]{"compass.quest", "compass.quest.door", "", "compass.location", "compass.teammate",
                                               "compass.powerarmor", "compass.enemy", "compass.enemy.targeted", "compass.enemy.targeted"};
            // Dogmeat keeps the pet art.
            return icons::GameKey(pack, type == MarkerType::Companion && marker.icon == "compass.pet" ? "compass.pet" : kKeys[static_cast<int>(type)]);
        }

        void SkyrimMarker(std::string_view art, float x, float y, float size, ImU32 ink) {
            const std::string back = std::string(art) + ".back";
            if (icons::HasArt(back)) icons::Draw(kit::Canvas(), back, At(x, y - size / 2), Px(size), Fade(kit::Black, static_cast<float>(ink >> IM_COL32_A_SHIFT) / 255));
            icons::Draw(kit::Canvas(), art, At(x, y - size / 2), Px(size), ink);
        }
    }

    void WorldMarkers(std::span<const WorldMarker> markers, const Palette& palette, float alpha) {
        const auto family = modern::theme::CurrentAppearance().family;
        Shadowed([&] {
            Anchor(Edge::Left);
            for (const auto& marker : markers) {
                const float x = marker.at.x / Scale(), y = marker.at.y / Scale();
                const auto ink = Fade(marker.hostile ? EnemyInk(palette) : palette.hud, alpha * marker.alpha);
                const auto mark = quest_markers::Key(family, fusionhud::core::stylemarkers::World(marker));
                if (family == Family::Fallout4 && !mark.empty()) {
                    const float size = marker.type == MarkerType::Companion ? 20.0F : 38.0F;
                    icons::Draw(kit::Canvas(), mark, At(x, y - size / 2), Px(size), ink);
                    continue;
                }
                if (family == Family::Fallout4) {
                    Fo4Marker(marker.type, x, y, ink);
                    continue;
                }
                const auto art = mark.empty() ? Art(family, marker) : mark;
                if (art.empty()) continue;
                if (family == Family::Skyrim) {
                    // hudmenu.swf's enemy dot is a quarter of the quest art's size.
                    const bool dot = marker.type == MarkerType::Enemy || marker.type == MarkerType::EnemyTargeted || marker.type == MarkerType::Recon;
                    SkyrimMarker(art, x, y, dot ? 9.0F : mark.empty() ? 30.0F : 34.0F, ink);
                } else if (family == Family::Starfield) {
                    const bool quest = !marker.hostile && (marker.type == MarkerType::Quest || marker.type == MarkerType::QuestDoor);
                    icons::Draw(kit::Canvas(), art, At(x, y - (mark.empty() ? 9 : 12)), Px(mark.empty() ? 18 : 24), quest ? Fade(colorblind::Recolor(colorblind::Role::Quest, starfield::kQuest), alpha * marker.alpha) : ink);
                    Text(x, y - (mark.empty() ? 32 : 38), 10, marker.distance, ink, Align::Center);
                } else {
                    // Fallout 3 / New Vegas quest marks point down at the target; the art points up, for the compass.
                    const auto kind = fusionhud::core::stylemarkers::World(marker);
                    const bool down = !mark.empty() && (kind == quest_markers::Mark::Main || kind == quest_markers::Mark::Side);
                    icons::Draw(kit::Canvas(), art, At(x, y - (mark.empty() ? 9 : 11)), Px(mark.empty() ? 16 : 22), ink, 1.0F, false,
                                down ? std::numbers::pi_v<float> : 0.0F);
                }
            }
        });
    }
}
