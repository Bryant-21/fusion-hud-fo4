#include "pch.h"
#include "workshop/OutsidePanels.h"
#include "fusionui/fo4/MenuRefs.h"

#include <RE/I/IMenu.h>

#include <cmath>
#include <string_view>

namespace fusionhud::workshop::panels {
    namespace {
        using Value = Scaleform::GFx::Value;

        // Who picks a place first: the widest, and last the info box, which comes and goes and so moves none of the others.
        constexpr std::array kPanels{"Panel_HQ", "Panel_Resources", "Panel_Settlement", "Panel_Meters", "Panel_InfoBox"};
        constexpr std::size_t kHeadquarters = 0;
        constexpr std::array kPlace{"x", "y", "scaleX", "scaleY"};
        using Placing = std::array<double, 4>;

        struct Held {
            bool moved{};
            Placing home{}, ours{};
        };
        std::array<Held, kPanels.size()> g_held;

        double Number(const Value& object, const char* name) {
            Value value;
            if (!object.GetMember(name, &value)) return 0;
            return value.IsNumber() ? value.GetNumber() : value.IsInt() ? value.GetInt() : value.IsUInt() ? value.GetUInt() : 0;
        }
        bool Clip(const Value& parent, const char* name, Value& clip) { return parent.GetMember(name, &clip) && clip.IsDisplayObject(); }
        bool Visible(const Value& clip) {
            Value value;
            return clip.GetMember("visible", &value) && value.IsBoolean() && value.GetBoolean();
        }
        // SS2 hides its whole widget, and other mods the HUD around it.
        bool OnScreen(Value clip) {
            while (clip.IsDisplayObject()) {
                Value visible, alpha, parent;
                if (clip.GetMember("visible", &visible) && visible.IsBoolean() && !visible.GetBoolean()) return false;
                if (clip.GetMember("alpha", &alpha) && alpha.IsNumber() && alpha.GetNumber() <= 0) return false;
                if (!clip.GetMember("parent", &parent)) break;
                clip = parent;
            }
            return true;
        }
        Placing Read(const Value& clip) {
            Placing placing;
            for (std::size_t i = 0; i < kPlace.size(); ++i) placing[i] = Number(clip, kPlace[i]);
            return placing;
        }
        void Write(Value& clip, const Placing& placing) {
            for (std::size_t i = 0; i < kPlace.size(); ++i) clip.SetMember(kPlace[i], Value{placing[i]});
        }
        // The movie keeps positions in twentieths of a unit.
        bool Same(const Placing& a, const Placing& b) {
            return std::abs(a[0] - b[0]) < 0.1 && std::abs(a[1] - b[1]) < 0.1 && std::abs(a[2] - b[2]) < 0.001 && std::abs(a[3] - b[3]) < 0.001;
        }

        // SS2 sends a panel's position and its scale apart, so whichever is not ours any more is its own new word: its first
        // load, a nudge, its settings.
        void TakeNews(Held& held, const Placing& now) {
            const bool place = std::abs(now[0] - held.ours[0]) < 0.1 && std::abs(now[1] - held.ours[1]) < 0.1;
            const bool scale = std::abs(now[2] - held.ours[2]) < 0.001 && std::abs(now[3] - held.ours[3]) < 0.001;
            if (!held.moved || !place) held.home[0] = now[0], held.home[1] = now[1];
            if (!held.moved || !scale) held.home[2] = now[2], held.home[3] = now[3];
        }

        // SS2HUD.swf's container of panels. HUDFramework parents its widgets into the compass bar, in power armor under the crosshair.
        bool Container(Value& container) {
            const auto hud = fusionui::fo4::menurefs::Get("HUDMenu");
            Value framework, group, part, surface;
            if (!hud || !hud->menuObj.IsObject() || !Clip(hud->menuObj, "HUDFramework", framework)) return false;
            const auto search = [&] {
                for (std::uint32_t i = 0, count = static_cast<std::uint32_t>(Number(surface, "numChildren")); i < count; ++i) {
                    Value holder;
                    const Value at{i};
                    if (!surface.Invoke("getChildAt", &holder, &at, 1) || !holder.IsDisplayObject()) continue;
                    for (std::uint32_t k = 0, widgets = static_cast<std::uint32_t>(Number(holder, "numChildren")); k < widgets; ++k) {
                        Value widget, panel;
                        const Value index{k};
                        if (holder.Invoke("getChildAt", &widget, &index, 1) && widget.IsDisplayObject() && Clip(widget, "FadingHUDContainer", container) &&
                            Clip(container, "Panel_Resources", panel))
                            return true;
                    }
                }
                return false;
            };
            if (Clip(hud->menuObj, "BottomCenterGroup_mc", group) && Clip(group, "CompassWidget_mc", part) && Clip(part, "CompassBar_mc", surface) && search())
                return true;
            return Clip(hud->menuObj, "CenterGroup_mc", group) && Clip(group, "HUDCrosshair_mc", part) && Clip(part, "CrosshairBase_mc", surface) && search();
        }

        // What the panel shows, in its own units. Its parts for other modes stay in it hidden, and its own bounds include them.
        std::optional<Box> Shown(Value& panel) {
            std::optional<Box> shown;
            for (std::uint32_t i = 0, count = static_cast<std::uint32_t>(Number(panel, "numChildren")); i < count; ++i) {
                Value child, bounds, field;
                const Value at{i};
                if (!panel.Invoke("getChildAt", &child, &at, 1) || !child.IsDisplayObject() || !Visible(child) ||
                    !child.Invoke("getBounds", &bounds, &panel, 1) || !bounds.IsObject())
                    continue;
                Box box{static_cast<float>(Number(bounds, "x")), static_cast<float>(Number(bounds, "y"))};
                box.right = box.left + static_cast<float>(Number(bounds, "width"));
                box.bottom = box.top + static_cast<float>(Number(bounds, "height"));
                // The info box's name is centred in a field twice as wide as the box.
                if (Clip(child, "dt_InfoBoxName", field)) {
                    const float centre = (box.left + box.right) / 2, half = std::min(static_cast<float>(Number(field, "textWidth")), box.Width()) / 2;
                    box.left = centre - half;
                    box.right = centre + half;
                }
                if (box.right <= box.left || box.bottom <= box.top) continue;
                shown = !shown ? box : Box{std::min(shown->left, box.left), std::min(shown->top, box.top), std::max(shown->right, box.right), std::max(shown->bottom, box.bottom)};
            }
            return shown;
        }
    }

    bool MoveAside(Menu menu, float width, float height) {
        Value container, transform, matrix;
        const auto hud = fusionui::fo4::menurefs::Get("HUDMenu");
        if (!hud || !hud->uiMovie || width <= 0 || height <= 0 || !Container(container) || !container.GetMember("transform", &transform) ||
            !transform.GetMember("concatenatedMatrix", &matrix) || !matrix.IsObject() || !OnScreen(container))
            return false;
        const double a = Number(matrix, "a"), d = Number(matrix, "d"), tx = Number(matrix, "tx"), ty = Number(matrix, "ty");
        const auto view = hud->uiMovie->GetVisibleFrameRect();
        if (a == 0 || d == 0 || view.x2 <= view.x1 || view.y2 <= view.y1) return false;
        // From the container's units to our menu's stage: stage = from + scale * unit.
        const double pixel = std::min(width / 1280.0, height / 720.0);
        const double toX = width / (view.x2 - view.x1) / pixel, toY = height / (view.y2 - view.y1) / pixel;
        const double scaleX = a * toX, scaleY = d * toY;
        const double fromX = (tx - view.x1) * toX - (width / pixel - 1280) / 2, fromY = (ty - view.y1) * toY - (height / pixel - 720) / 2;

        struct Seen {
            std::size_t index;
            Value panel;
            Placing now;
            Box local;
        };
        std::vector<Seen> seen;
        std::vector<Box> homes;
        for (std::size_t i = 0; i < kPanels.size(); ++i) {
            Value panel;
            if (!Clip(container, kPanels[i], panel)) continue;
            auto& held = g_held[i];
            const auto now = Read(panel);
            TakeNews(held, now);
            if (!Visible(panel)) continue;
            const auto local = Shown(panel);
            if (!local) continue;
            const auto& home = held.home;
            homes.push_back({static_cast<float>(fromX + scaleX * (home[0] + home[2] * local->left)), static_cast<float>(fromY + scaleY * (home[1] + home[3] * local->top)),
                             static_cast<float>(fromX + scaleX * (home[0] + home[2] * local->right)),
                             static_cast<float>(fromY + scaleY * (home[1] + home[3] * local->bottom))});
            seen.push_back({i, panel, now, *local});
        }
        menu.topHidden = !seen.empty() && seen[0].index == kHeadquarters && TopGivesWay(menu, homes[0]);
        const auto spots = Place(homes, SpaceOf(menu));
        for (std::size_t i = 0; i < seen.size(); ++i) {
            auto& [index, panel, now, local] = seen[i];
            auto& held = g_held[index];
            auto to = held.home;
            if (const auto& spot = spots[i]) {
                to[2] *= spot->scale;
                to[3] *= spot->scale;
                to[0] = (spot->left - fromX) / scaleX - to[2] * local.left;
                to[1] = (spot->top - fromY) / scaleY - to[3] * local.top;
            }
            if (Same(now, to)) continue;
            Write(panel, to);
            held.moved = spots[i].has_value();
            held.ours = Read(panel);
            spdlog::info("workshop: Sim Settlements 2's {} at ({:.0f}, {:.0f}) {} ({:.0f}, {:.0f}), scale {:.2f}", kPanels[index], held.home[0], held.home[1],
                         held.moved ? "moved beside the menu to" : "back at", held.ours[0], held.ours[1], held.ours[2]);
        }
        return menu.topHidden;
    }

    void PutBack() {
        if (std::ranges::none_of(g_held, &Held::moved)) return;
        if (Value container; Container(container))
            for (std::size_t i = 0; i < kPanels.size(); ++i)
                if (Value panel; g_held[i].moved && Clip(container, kPanels[i], panel)) {
                    TakeNews(g_held[i], Read(panel));
                    Write(panel, g_held[i].home);
                }
        g_held = {};
        spdlog::info("workshop: Sim Settlements 2's panels are back in their own places");
    }
}
