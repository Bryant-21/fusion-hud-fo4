#pragma once
// Icons are converted on the player's machine; nothing of the library is shipped.

#include "fusionui/screens/IconRun.h"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <unordered_map>
#include <vector>

namespace fusionhud::swficons {
    struct Bitmap {
        int size = 0;
        std::vector<std::uint8_t> alpha;
    };

    class Library {
    public:
        bool Load(std::span<const std::uint8_t> file);
        bool Has(std::string_view className) const;
        std::vector<Bitmap> Render(std::string_view className, int size) const;

        struct Point {
            float x = 0, y = 0;
        };
        struct Edge {
            Point a, b;
            int fill0 = 0, fill1 = 0, line = 0;  // index into Shape::fills / Shape::lines + 1, 0 none
        };
        struct Matrix {
            float sx = 1, r0 = 0, r1 = 0, sy = 1, tx = 0, ty = 0;
            Point Apply(Point p) const { return {sx * p.x + r1 * p.y + tx, r0 * p.x + sy * p.y + ty}; }
            Matrix Then(const Matrix& outer) const;
            Matrix Inverse() const;
        };
        struct Stop {
            float ratio = 0, brightness = 1, alpha = 1;
        };
        struct Fill {
            enum class Kind : std::uint8_t { Solid, Linear, Radial, Focal, Image };
            Kind kind = Kind::Solid;
            float brightness = 1, alpha = 1;
            std::vector<Stop> stops;
            std::uint8_t spread = 0;  // 0 pad, 1 reflect, 2 repeat
            float focal = 0;
            Matrix matrix;  // gradient square (twips) or image pixels to the shape
            std::uint16_t image = 0;
            bool clamp = false;
        };
        struct Line {
            float width = 1;
            Fill fill;
        };
        struct Shape {
            std::vector<Fill> fills;
            std::vector<Line> lines;
            std::vector<std::pair<int, int>> groups;  // each style group's end in fills and lines: painted in order
            std::vector<Edge> edges;
        };
        struct Image {
            int width = 0, height = 0;
            std::vector<std::uint8_t> brightness, alpha;
        };
        struct Place {
            int depth = 0;
            std::uint16_t id = 0;
            Matrix matrix;
            bool hidden = false;
        };

    private:
        std::unordered_map<std::uint16_t, Shape> shapes_;
        std::unordered_map<std::uint16_t, std::vector<Place>> sprites_;
        std::unordered_map<std::uint16_t, Image> images_;
        std::unordered_map<std::string, std::uint16_t> classes_;
    };

    // As FallUI draws one: a black copy of the sub-icon over the main layers, then the sub-icon on it.
    std::vector<Bitmap> WithSubIcon(std::vector<Bitmap> main, const std::vector<Bitmap>& sub);

    // `color` 0xFFRRGGBB, or 0 for the caller's ink. A coloured layer shades with a darker colour, so the row does not
    // show through.
    void AppendRuns(std::vector<fusionui::screens::hud::IconRun>& runs, const Bitmap& bitmap, int grid, std::uint32_t color);

    std::string Pack(const Bitmap& bitmap);
    Bitmap Unpack(std::string_view text, int size);
}
