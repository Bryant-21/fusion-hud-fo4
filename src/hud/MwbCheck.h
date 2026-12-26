#pragma once
#include <imgui.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <string>

namespace fusionhud::mwb::magazine {
    enum Kind { Rifle, Pistol, Cell, Heavy };

    inline int Rounds(int kind, int level) {
        constexpr int rifle[] = {0, 2, 3, 4, 6};
        return kind == Rifle ? rifle[std::min(level, 4)] : std::min(level, 4);
    }

    struct Layout {
        ImVec2 dot, bend, end, icon;
    };

    inline Layout Place(ImVec2 screen, float scale, float x, float y, float width, bool counter) {
        const float margin = 12 * scale;
        const float length = width + 8 * scale;
        const float reach = 34 * scale + length + margin;
        const ImVec2 dot{x * screen.x, y * screen.y};
        const bool left = (counter && dot.x >= reach) || dot.x + reach > screen.x;
        const float sign = left ? -1.F : 1.F;
        const float lineY = dot.y < 74 * scale ? dot.y + 34 * scale : dot.y - 34 * scale;
        const ImVec2 bend{dot.x + sign * 34 * scale, lineY};
        const ImVec2 end{bend.x + sign * length, lineY};
        return {dot, bend, end, {std::min(bend.x, end.x) + 4 * scale, lineY - 26 * scale}};
    }

    inline void Icon(ImDrawList& draw, ImVec2 origin, float s, int kind, int level, ImU32 ink) {
        const auto point = [&](float x, float y) { return ImVec2{origin.x + s*x, origin.y + s*y}; };
        const int count = Rounds(kind, level);
        const auto tint = [&](int i) {
            return i < count ? ink : (ink & ~IM_COL32_A_MASK) | (static_cast<ImU32>((ink >> IM_COL32_A_SHIFT) * .15F) << IM_COL32_A_SHIFT);
        };
        const auto round = [&](int i, ImVec2 a, ImVec2 b, float height) {
            const float angle = std::atan2(b.y-a.y, b.x-a.x);
            const ImVec2 d{std::cos(angle), std::sin(angle)};
            const float r = height * s * .5F;
            ImVec2 path[9];
            path[0] = {a.x + d.y*r, a.y - d.x*r};
            for (int j = 0; j <= 6; ++j) {
                const float t = angle + (j-3)*.52359878F;
                path[j+1] = {b.x + r*(std::cos(t)-d.x), b.y + r*(std::sin(t)-d.y)};
            }
            path[8] = {a.x - d.y*r, a.y + d.x*r};
            draw.AddConvexPolyFilled(path, 9, tint(i));
        };
        if (kind == Heavy) {
            draw.AddRect(point(0,11), point(18,26), ink, s, 0, 2*s);
            draw.AddRect(point(5,16), point(13,19), ink, s, 0, 1.5F*s);
            for (int i = 0; i < 4; ++i) {
                const float x = 3.6F * (i+1);
                round(i, point(x,10.5F), point(x,.5F), 3);
            }
            return;
        }
        if (kind == Cell) {
            const ImVec2 outline[]{point(3,4), point(17,4), point(14,26), point(0,26)};
            draw.AddPolyline(outline, 4, ink, ImDrawFlags_Closed, 2*s);
            draw.AddRectFilled(point(7,0), point(13,3), ink, s);
            for (int i = 0; i < 4; ++i) {
                const float y = 24 - i*4.5F, x = 3 + 3*(26-y)/22;
                draw.AddRectFilled(point(x,y-3), point(x+8,y), tint(i));
            }
            return;
        }
        const bool pistol = kind == Pistol;
        const auto edge = [&](bool right, float t) {
            if (pistol) return point((right ? 11.F : 2.F) - 2*t, 3 + 19*t);
            return right ? point(10 + t + 5.5F*t*t, 3 + 24*t - 4.5F*t*t) : point(6*t*t, 3 + 28*t - 5*t*t);
        };
        ImVec2 outline[18];
        for (int i = 0; i <= 8; ++i) {
            outline[i] = edge(false, i/8.F);
            outline[17-i] = edge(true, i/8.F);
        }
        draw.AddPolyline(outline, 18, ink, ImDrawFlags_Closed, 2*s);
        if (pistol) draw.AddRectFilled(point(-1,22), point(11,25.5F), ink, s);
        const int capacity = pistol ? 4 : 6;
        for (int i = 0; i < capacity; ++i) {
            const float t = .08F + .84F*(i+.5F)/capacity;
            const auto a = edge(false, t), b = edge(true, t);
            const float inset = 2.2F*s / std::hypot(b.x-a.x, b.y-a.y);
            const float dx = (b.x-a.x)*inset, dy = (b.y-a.y)*inset;
            round(i, {a.x+dx,a.y+dy}, {b.x-dx,b.y-dy}, pistol ? 3.F : 2.4F);
        }
    }

    inline void Draw(ImDrawList& draw, ImFont& font, ImVec2 screen, float x, float y, bool counter,
                     int kind, int level, const std::string& label, ImU32 color, float alpha) {
        const float s = std::min(screen.x/1280.F, screen.y/720.F);
        if (s <= 0 || !std::isfinite(x) || !std::isfinite(y)) return;
        const float offset = (kind == Pistol ? 19.F : kind == Heavy ? 26.F : 25.F)*s;
        float size = 20*s;
        auto box = font.CalcTextSizeA(size, FLT_MAX, 0, label.c_str());
        const float limit = screen.x/2 - 54*s - offset;
        if (box.x > limit) {
            size *= limit / box.x;
            box = font.CalcTextSizeA(size, FLT_MAX, 0, label.c_str());
        }
        const auto layout = Place(screen, s, x, y, offset + box.x, counter);
        for (bool shadow : {true, false}) {
            const float shift = shadow ? 1.77F*s : 0;
            const auto at = [shift](ImVec2 p) { return ImVec2{p.x+shift,p.y+shift}; };
            const auto ink = (shadow ? 0U : color & ~IM_COL32_A_MASK) | (static_cast<ImU32>((shadow ? 217 : 255)*alpha) << IM_COL32_A_SHIFT);
            const ImVec2 line[]{at(layout.dot), at(layout.bend), at(layout.end)};
            draw.AddPolyline(line, 3, ink, ImDrawFlags_None, 1.5F*s);
            draw.AddCircleFilled(line[0], 3*s, ink);
            const auto icon = at(layout.icon);
            Icon(draw, icon, s, kind, level, ink);
            draw.AddText(&font, size, {icon.x+offset,icon.y+13*s-box.y/2}, ink, label.c_str());
        }
    }
}
