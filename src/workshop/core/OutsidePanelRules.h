#pragma once
// Where another mod's workshop panels go while our build menu is up. Everything is on the menu's 1280 x 720 stage, which is
// fitted to the screen and centred, so x runs past 0 and 1280 on an ultrawide.
#include <algorithm>
#include <array>
#include <optional>
#include <span>
#include <vector>

namespace fusionhud::workshop::panels {
    struct Box {
        float left{}, top{}, right{}, bottom{};
        float Width() const { return right - left; }
        float Height() const { return bottom - top; }
        bool Overlaps(const Box& other) const {
            return left + 0.5F < other.right && other.left + 0.5F < right && top + 0.5F < other.bottom && other.top + 0.5F < bottom;
        }
    };

    enum class Style { Fallout76, Fallout4, Skyrim, Starfield, Fallout3 };

    struct Menu {
        Style style{Style::Fallout76};
        float screenWidth{1280};         // of the stage the screen shows
        float listShift{}, cardShift{};  // the side panels' offsets on a wide screen
        bool expanded{};                 // the requirements card
        bool modify{};                   // the categories stay beside the list
        bool cameraHelp{};
        bool topHidden{};                // the row of budget, ratings and Build / Modify gave way to SS2's headquarters bar
        std::optional<Box> preview;      // the place of the selection's 3D model, where that is not under the card
    };

    struct Space {
        Box room;                // where a moved panel may go
        std::vector<Box> menu;   // never covered
        // Given up in this order: the message passes and draws over a panel, a panel shrinks before it covers the crosshair,
        // and covers the selection's 3D model before it stays under the menu.
        std::vector<Box> message, crosshair, model;
    };

    // Our row along the top of the screen.
    inline std::vector<Box> TopRow(const Menu& menu) {
        const float l = menu.listShift, c = menu.cardShift;
        if (menu.style == Style::Fallout76) return {{352 + l, 20, 1013 + c, 62}};
        return {{30 + l, 8, 330 + l, 46}, {306, 4, 974, 62}};  // Build / Modify, the budget and ratings
    }

    // The places are the largest each part of the menu takes, so scrolling, variants or a longer card move no panel.
    inline Space SpaceOf(const Menu& menu) {
        const float l = menu.listShift, c = menu.cardShift, extra = (menu.screenWidth - 1280) / 2;
        Space space{.room = {8 - extra, 66, 1272 + extra, 666}, .crosshair = {{580, 300, 700, 420}}};
        space.menu.push_back({90, 672, 1190, 720});  // the key hints
        if (menu.topHidden) space.room.top = 0;
        else space.menu.append_range(TopRow(menu));
        if (menu.style == Style::Fallout76) {
            space.menu.insert(space.menu.end(), {{33 + l, 20, 352 + l, 674}, {1013 + c, 20, 1251 + c, 674}});
            space.message.push_back({377, 583, 903, 674});
            return space;
        }
        space.message.push_back(menu.style == Style::Fallout4 ? Box{490, 440, 790, 510} : Box{377, 590, 903, 664});
        const auto card = [&](Box shut, Box open) { space.menu.push_back(menu.expanded ? open : shut); };
        switch (menu.style) {
            case Style::Fallout4:
                space.menu.insert(space.menu.end(), {{43 + l, 514, 1237 + c, 651}, {375, 132, 895, 162}});
                card({800 + c, 224, 1101 + c, 501}, {729 + c, 60, 1231 + c, 651});
                if (menu.cameraHelp) space.menu.push_back({800 + c, 60, 1101 + c, 215});
                break;
            case Style::Skyrim:
                space.menu.push_back({30 + l, 55, 480 + l, 640});
                card({899 + c, 80, 1231 + c, 651}, {829 + c, 59, 1231 + c, 651});
                break;
            case Style::Starfield:
                space.menu.push_back({(menu.modify ? 846 : 1051) + c, 65, 1248 + c, 640});
                card({549 + c, 105, 831 + c, 651}, {549 + c, 59, 1031 + c, 651});
                break;
            default:
                space.menu.push_back({45 + l, 95, 545 + l, 640});
                card({899 + c, 95, 1231 + c, 651}, {779 + c, 59, 1231 + c, 651});
        }
        if (menu.preview) {
            // A model seldom reaches the corners of its square.
            const auto& area = *menu.preview;
            const float x = (area.left + area.right) / 2, y = (area.top + area.bottom) / 2, half = std::min(area.Width(), area.Height()) * 0.33F;
            space.model.push_back({x - half, y - half, x + half, y + half});
        }
        return space;
    }

    struct Spot {
        float left{}, top{}, scale{1};
    };

    // One entry for each panel, in order of who picks first: where it goes, or nothing when it stays, because the menu leaves
    // it clear or because there is no room for it even smaller. The nearest free place wins.
    inline std::vector<std::optional<Spot>> Place(std::span<const Box> panels, const Space& space) {
        constexpr float kGap = 8;
        const auto hits = [](const Box& box, std::span<const Box> others) {
            return std::ranges::any_of(others, [&](const Box& other) { return box.Overlaps(other); });
        };
        std::vector<std::optional<Spot>> spots(panels.size());
        std::vector<Box> taken;
        std::vector<std::size_t> covered;
        for (std::size_t i = 0; i < panels.size(); ++i) {
            if (hits(panels[i], space.menu) || hits(panels[i], space.model)) covered.push_back(i);
            else taken.push_back(panels[i]);
        }
        const auto nearest = [&](const Box& home, std::span<const Box> blocked, float scale) {
            const auto& room = space.room;
            const float width = home.Width() * scale, height = home.Height() * scale;
            std::vector<float> xs{home.left, room.left, room.right - width}, ys{home.top, room.top, room.bottom - height};
            for (const auto& box : blocked) {
                xs.insert(xs.end(), {box.right + kGap, box.left - kGap - width});
                ys.insert(ys.end(), {box.bottom + kGap, box.top - kGap - height});
            }
            std::optional<Spot> best;
            float bestAway{};
            for (const float x : xs)
                for (const float y : ys) {
                    const float away = (x - home.left) * (x - home.left) + (y - home.top) * (y - home.top);
                    if (x < room.left || y < room.top || x + width > room.right || y + height > room.bottom || (best && away >= bestAway) ||
                        hits({x, y, x + width, y + height}, blocked))
                        continue;
                    best = {x, y, scale};
                    bestAway = away;
                }
            return best;
        };
        for (const auto i : covered) {
            auto blocked = space.menu;
            blocked.insert(blocked.end(), taken.begin(), taken.end());
            const auto modelled = blocked.size() + space.model.size();
            for (const auto* part : {&space.model, &space.crosshair, &space.message}) blocked.insert(blocked.end(), part->begin(), part->end());
            const auto all = blocked.size(), steady = all - space.message.size(), menu = modelled - space.model.size();
            constexpr std::array kScales{1.0F, 0.8F, 0.65F};
            const auto fit = [&](std::size_t keep, float scale) {
                if (!spots[i]) spots[i] = nearest(panels[i], std::span{blocked}.first(keep), scale);
            };
            for (const float scale : kScales) {
                fit(all, scale);
                fit(steady, scale);
            }
            for (const auto keep : {modelled, menu})
                for (const float scale : kScales) fit(keep, scale);
            if (const auto& spot = spots[i])
                taken.push_back({spot->left, spot->top, spot->left + panels[i].Width() * spot->scale, spot->top + panels[i].Height() * spot->scale});
        }
        return spots;
    }

    // Whether our top row hides for SS2's headquarters bar, nearly as wide as the screen, whose own place is under it. FO4's
    // layout has room for the bar below the row, unless the open card or the camera's keys take it.
    inline bool TopGivesWay(const Menu& menu, const Box& bar) {
        if (std::ranges::none_of(TopRow(menu), [&](const Box& part) { return bar.Overlaps(part); })) return false;
        return menu.style != Style::Fallout4 || !Place(std::span{&bar, 1}, SpaceOf(menu))[0];
    }
}
