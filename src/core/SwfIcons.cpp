#include "core/SwfIcons.h"

#include "core/Images.h"
#include "core/Lzma.h"
#include "fusionframework/icons/Catalog.h"
#include "fusionframework/icons/Raster.h"

#include <zlib.h>

#include <algorithm>
#include <cmath>
#include <tuple>

namespace fusionhud::swficons {
    namespace {
        using Fill = Library::Fill;
        using Image = Library::Image;
        using Line = Library::Line;
        using Matrix = Library::Matrix;
        using Point = Library::Point;
        using Shape = Library::Shape;
        using Images = std::unordered_map<std::uint16_t, Image>;

        constexpr std::size_t kMaxInflated = 64u << 20;
        constexpr int kSamples = 4;
        constexpr int kCurveSteps = 8;

        class Reader {
        public:
            Reader(std::span<const std::uint8_t> data, std::size_t pos = 0) : data_(data), pos_(pos) {}
            bool Ok() const { return ok_; }
            void Fail() { ok_ = false; }
            std::size_t Pos() const { return pos_; }
            void Seek(std::size_t pos) {
                pos_ = pos;
                bit_ = 0;
            }
            void Align() {
                if (bit_) {
                    bit_ = 0;
                    ++pos_;
                }
            }
            std::uint8_t U8() {
                Align();
                if (pos_ >= data_.size()) {
                    ok_ = false;
                    return 0;
                }
                return data_[pos_++];
            }
            std::uint16_t U16() {
                const std::uint16_t low = U8();
                return static_cast<std::uint16_t>(low | U8() << 8);
            }
            std::uint32_t U32() {
                const std::uint32_t low = U16();
                return low | static_cast<std::uint32_t>(U16()) << 16;
            }
            std::uint32_t UB(int bits) {
                std::uint64_t value = 0;
                for (int i = 0; i < bits; ++i) {
                    if (pos_ >= data_.size()) {
                        ok_ = false;
                        return 0;
                    }
                    value = value << 1 | ((data_[pos_] >> (7 - bit_)) & 1);
                    if (++bit_ == 8) {
                        bit_ = 0;
                        ++pos_;
                    }
                }
                return static_cast<std::uint32_t>(value);
            }
            std::int32_t SB(int bits) {
                if (bits <= 0) return 0;
                const std::uint64_t value = UB(bits);
                const std::uint64_t sign = 1ull << (bits - 1);
                return static_cast<std::int32_t>(static_cast<std::int64_t>(value ^ sign) - static_cast<std::int64_t>(sign));
            }
            float Twips(int bits) { return static_cast<float>(SB(bits)) / 20.0F; }
            float Fixed(int bits) { return static_cast<float>(SB(bits)) / 65536.0F; }
            std::string String() {
                Align();
                std::string text;
                while (pos_ < data_.size() && data_[pos_]) text.push_back(static_cast<char>(data_[pos_++]));
                if (pos_ >= data_.size()) ok_ = false;
                ++pos_;
                return text;
            }

        private:
            std::span<const std::uint8_t> data_;
            std::size_t pos_;
            int bit_ = 0;
            bool ok_ = true;
        };

        void SkipRect(Reader& r) {
            const int bits = static_cast<int>(r.UB(5));
            r.UB(bits * 4);
            r.Align();
        }

        Matrix ReadMatrix(Reader& r) {
            Matrix m;
            if (r.UB(1)) {
                const int bits = static_cast<int>(r.UB(5));
                m.sx = r.Fixed(bits);
                m.sy = r.Fixed(bits);
            }
            if (r.UB(1)) {
                const int bits = static_cast<int>(r.UB(5));
                m.r0 = r.Fixed(bits);
                m.r1 = r.Fixed(bits);
            }
            const int bits = static_cast<int>(r.UB(5));
            m.tx = r.Twips(bits);
            m.ty = r.Twips(bits);
            r.Align();
            return m;
        }

        bool ReadHiddenByColor(Reader& r) {
            const bool add = r.UB(1), mult = r.UB(1);
            const int bits = static_cast<int>(r.UB(4));
            int alphaMult = 256, alphaAdd = 0;
            if (mult) {
                r.SB(bits);
                r.SB(bits);
                r.SB(bits);
                alphaMult = r.SB(bits);
            }
            if (add) {
                r.SB(bits);
                r.SB(bits);
                r.SB(bits);
                alphaAdd = r.SB(bits);
            }
            r.Align();
            return alphaMult <= 0 && alphaAdd <= 0;
        }

        std::pair<float, float> Color(Reader& r, bool withAlpha) {
            const float red = r.U8(), green = r.U8(), blue = r.U8();
            const float alpha = withAlpha ? r.U8() : 255.0F;
            return {(0.299F * red + 0.587F * green + 0.114F * blue) / 255.0F, alpha / 255.0F};
        }

        Fill ReadFill(Reader& r, int version) {
            Fill fill;
            const auto type = r.U8();
            if (type == 0x00) {
                std::tie(fill.brightness, fill.alpha) = Color(r, version >= 3);
                return fill;
            }
            if (type == 0x10 || type == 0x12 || type == 0x13) {
                fill.kind = type == 0x10 ? Fill::Kind::Linear : type == 0x12 ? Fill::Kind::Radial : Fill::Kind::Focal;
                fill.matrix = ReadMatrix(r);
                const auto header = r.U8();
                fill.spread = static_cast<std::uint8_t>(std::min(header >> 6, 2));
                for (int i = 0, count = header & 0x0F; i < count; ++i) {
                    Library::Stop stop;
                    stop.ratio = static_cast<float>(r.U8()) / 255.0F;
                    std::tie(stop.brightness, stop.alpha) = Color(r, version >= 3);
                    fill.stops.push_back(stop);
                }
                // A focal point on the circle has no rays out of it.
                if (type == 0x13) fill.focal = std::clamp(static_cast<float>(static_cast<std::int16_t>(r.U16())) / 256.0F, -0.98F, 0.98F);
                if (fill.stops.empty()) {
                    fill.kind = Fill::Kind::Solid;
                    fill.alpha = 0;
                }
                return fill;
            }
            if (type >= 0x40 && type <= 0x43) {
                fill.kind = Fill::Kind::Image;
                fill.image = r.U16();
                fill.matrix = ReadMatrix(r);
                fill.clamp = type & 1;
                return fill;
            }
            r.Fail();  // an unknown fill type: the rest of this shape can't be read
            return fill;
        }

        void ReadFills(Reader& r, int version, std::vector<Fill>& fills) {
            int count = r.U8();
            if (count == 0xFF && version >= 2) count = r.U16();
            for (int i = 0; i < count && r.Ok(); ++i) fills.push_back(ReadFill(r, version));
        }

        // shortcut: strokes draw with round caps and joins and scale with the icon; read the cap, join and
        // no-scale flags when a library's strokes look wrong.
        void ReadLines(Reader& r, int version, std::vector<Line>& lines) {
            int count = r.U8();
            if (count == 0xFF) count = r.U16();
            for (int i = 0; i < count && r.Ok(); ++i) {
                Line line;
                line.width = static_cast<float>(r.U16()) / 20.0F;
                if (version == 4) {
                    const auto flags = r.U8();
                    r.U8();
                    if (((flags >> 4) & 3) == 2) r.U16();
                    if (flags & 0x08) line.fill = ReadFill(r, version);
                    else std::tie(line.fill.brightness, line.fill.alpha) = Color(r, true);
                } else {
                    std::tie(line.fill.brightness, line.fill.alpha) = Color(r, version >= 3);
                }
                lines.push_back(std::move(line));
            }
        }

        Shape ReadShape(Reader& r, int version, std::size_t end) {
            Shape shape;
            SkipRect(r);
            if (version == 4) {
                SkipRect(r);
                r.U8();
            }
            ReadFills(r, version, shape.fills);
            ReadLines(r, version, shape.lines);
            int fillBits = static_cast<int>(r.UB(4)), lineBits = static_cast<int>(r.UB(4));
            std::size_t fillBase = 0, lineBase = 0;
            Point pen{};
            int fill0 = 0, fill1 = 0, line = 0;
            auto edge = [&](Point next) {
                // A damaged file can name a style past the shape's own; that edge is dropped, never read out of bounds.
                const bool known = static_cast<std::size_t>(std::max(fill0, fill1)) <= shape.fills.size() && static_cast<std::size_t>(line) <= shape.lines.size();
                if (known && (fill0 != fill1 || line)) shape.edges.push_back({pen, next, fill0, fill1, line});
                pen = next;
            };
            while (r.Ok() && r.Pos() < end) {
                if (!r.UB(1)) {
                    const auto flags = r.UB(5);
                    if (!flags) break;
                    if (flags & 0x01) {
                        const int bits = static_cast<int>(r.UB(5));
                        pen.x = r.Twips(bits);
                        pen.y = r.Twips(bits);
                    }
                    if (flags & 0x02) {
                        const auto f = static_cast<int>(r.UB(fillBits));
                        fill0 = f ? static_cast<int>(fillBase) + f : 0;
                    }
                    if (flags & 0x04) {
                        const auto f = static_cast<int>(r.UB(fillBits));
                        fill1 = f ? static_cast<int>(fillBase) + f : 0;
                    }
                    if (flags & 0x08) {
                        const auto l = static_cast<int>(r.UB(lineBits));
                        line = l ? static_cast<int>(lineBase) + l : 0;
                    }
                    if (flags & 0x10) {
                        shape.groups.emplace_back(static_cast<int>(shape.fills.size()), static_cast<int>(shape.lines.size()));
                        fillBase = shape.fills.size();
                        lineBase = shape.lines.size();
                        ReadFills(r, version, shape.fills);
                        ReadLines(r, version, shape.lines);
                        fillBits = static_cast<int>(r.UB(4));
                        lineBits = static_cast<int>(r.UB(4));
                    }
                    continue;
                }
                const bool straight = r.UB(1);
                const int bits = static_cast<int>(r.UB(4)) + 2;
                if (straight) {
                    Point next = pen;
                    if (r.UB(1)) {
                        next.x += r.Twips(bits);
                        next.y += r.Twips(bits);
                    } else if (r.UB(1)) next.y += r.Twips(bits);
                    else next.x += r.Twips(bits);
                    edge(next);
                    continue;
                }
                Point control = pen;
                control.x += r.Twips(bits);
                control.y += r.Twips(bits);
                Point anchor = control;
                anchor.x += r.Twips(bits);
                anchor.y += r.Twips(bits);
                const Point start = pen;
                for (int k = 1; k <= kCurveSteps; ++k) {
                    const float t = static_cast<float>(k) / kCurveSteps, u = 1 - t;
                    edge({u * u * start.x + 2 * u * t * control.x + t * t * anchor.x, u * u * start.y + 2 * u * t * control.y + t * t * anchor.y});
                }
            }
            shape.groups.emplace_back(static_cast<int>(shape.fills.size()), static_cast<int>(shape.lines.size()));
            return shape;
        }

        void ReadPlace(Reader& r, int code, std::vector<Library::Place>& places) {
            Library::Place place;
            bool hasCharacter = false, hasMatrix = false, move = false;
            if (code == 4) {
                place.id = r.U16();
                place.depth = r.U16();
                place.matrix = ReadMatrix(r);
                hasCharacter = hasMatrix = true;
            } else {
                const auto flags = r.U8();
                const auto flags3 = code == 70 ? r.U8() : std::uint8_t{0};
                place.depth = r.U16();
                hasCharacter = flags & 0x02;
                hasMatrix = flags & 0x04;
                move = flags & 0x01;
                if (code == 70 && ((flags3 & 0x08) || ((flags3 & 0x10) && hasCharacter))) r.String();
                if (hasCharacter) place.id = r.U16();
                if (hasMatrix) place.matrix = ReadMatrix(r);
                if (flags & 0x08) place.hidden = ReadHiddenByColor(r);
            }
            const auto existing = std::ranges::find(places, place.depth, &Library::Place::depth);
            if (existing != places.end() && (move || !hasCharacter)) {
                if (hasCharacter) existing->id = place.id;
                if (hasMatrix) existing->matrix = place.matrix;
                existing->hidden = place.hidden;
            } else if (hasCharacter) {
                places.push_back(place);
            }
        }

        struct Draw {
            const Shape* shape;
            Matrix matrix;
        };

        struct Shade {
            float brightness = 0, alpha = 0;
        };

        float Spread(float t, int spread) {
            if (spread == 1) {
                t = std::fmod(std::abs(t), 2.0F);
                return t > 1 ? 2 - t : t;
            }
            if (spread == 2) return t - std::floor(t);
            return std::clamp(t, 0.0F, 1.0F);
        }

        Matrix ToFill(const Fill& fill, const Matrix& place) {
            const auto inverse = fill.matrix.Then(place).Inverse();
            return fill.kind == Fill::Kind::Image ? inverse.Then({20, 0, 0, 20, 0, 0}) : inverse;
        }

        // shortcut: gradients blend in sRGB and images sample the nearest pixel; blend in linear RGB and smooth
        // when a library asks for it and its icons look off.
        Shade ShadeAt(const Fill& fill, Point at, const Images& images) {
            using Kind = Fill::Kind;
            if (fill.kind == Kind::Solid) return {fill.brightness, fill.alpha};
            if (fill.kind == Kind::Image) {
                const auto found = images.find(fill.image);
                if (found == images.end() || !found->second.width || !found->second.height) return {};
                const auto& image = found->second;
                auto index = [&](float v, int n) {
                    const int i = static_cast<int>(std::floor(v));
                    return fill.clamp ? std::clamp(i, 0, n - 1) : (i % n + n) % n;
                };
                const auto i = static_cast<std::size_t>(index(at.y, image.height)) * image.width + index(at.x, image.width);
                return {image.brightness[i] / 255.0F, image.alpha[i] / 255.0F};
            }
            constexpr float kHalf = 819.2F;  // the gradient square's half side: 16384 twips
            float t = 0;
            if (fill.kind == Kind::Linear) {
                t = (at.x + kHalf) / (2 * kHalf);
            } else if (fill.kind == Kind::Radial) {
                t = std::hypot(at.x, at.y) / kHalf;
            } else {
                const float fx = fill.focal * kHalf, dx = at.x - fx, dy = at.y;
                const float a = dx * dx + dy * dy, b = fx * dx, c = fx * fx - kHalf * kHalf;
                if (a > 0) t = a / (-b + std::sqrt(b * b - a * c));
            }
            t = Spread(t, fill.spread);
            const auto& stops = fill.stops;
            if (t <= stops.front().ratio) return {stops.front().brightness, stops.front().alpha};
            for (std::size_t k = 1; k < stops.size(); ++k) {
                if (t > stops[k].ratio) continue;
                const auto &from = stops[k - 1], &to = stops[k];
                const float u = to.ratio > from.ratio ? (t - from.ratio) / (to.ratio - from.ratio) : 1;
                return {from.brightness + (to.brightness - from.brightness) * u, from.alpha + (to.alpha - from.alpha) * u};
            }
            return {stops.back().brightness, stops.back().alpha};
        }

        float Scale(const Matrix& m) { return std::sqrt(std::abs(m.sx * m.sy - m.r0 * m.r1)); }

        // Fills, then strokes, style group by style group, as Flash paints a shape.
        void Paint(std::vector<float>& value, int size, const Draw& draw, const Matrix& fit, const Images& images) {
            const int grid = size * kSamples;
            const auto place = draw.matrix.Then(fit);
            const auto& shape = *draw.shape;
            std::vector<std::uint8_t> count(static_cast<std::size_t>(size) * size), hit;
            auto blend = [&](const Fill& fill) {
                const auto toFill = ToFill(fill, place);
                for (int y = 0; y < size; ++y)
                    for (int x = 0; x < size; ++x) {
                        const auto i = static_cast<std::size_t>(y) * size + x;
                        if (!count[i]) continue;
                        const auto shade = ShadeAt(fill, toFill.Apply({static_cast<float>(x) + 0.5F, static_cast<float>(y) + 0.5F}), images);
                        const float cover = static_cast<float>(count[i]) / (kSamples * kSamples) * shade.alpha;
                        value[i] = value[i] * (1 - cover) + shade.brightness * cover;
                    }
            };
            struct Segment {
                Point a, b;
            };
            int fillStart = 0, lineStart = 0;
            for (const auto [fillEnd, lineEnd] : shape.groups) {
                for (int style = fillStart + 1; style <= fillEnd; ++style) {
                    std::vector<Segment> segments;
                    for (const auto& e : shape.edges)
                        if ((e.fill0 == style) != (e.fill1 == style)) segments.push_back({place.Apply(e.a), place.Apply(e.b)});
                    if (segments.empty()) continue;
                    std::ranges::fill(count, std::uint8_t{0});
                    std::vector<float> crossings;
                    for (int row = 0; row < grid; ++row) {
                        const float y = (static_cast<float>(row) + 0.5F) / kSamples;
                        crossings.clear();
                        for (const auto& seg : segments)
                            if ((seg.a.y <= y) != (seg.b.y <= y)) crossings.push_back(seg.a.x + (y - seg.a.y) * (seg.b.x - seg.a.x) / (seg.b.y - seg.a.y));
                        std::ranges::sort(crossings);
                        auto* line = count.data() + static_cast<std::size_t>(row / kSamples) * size;
                        for (std::size_t i = 0; i + 1 < crossings.size(); i += 2) {
                            const int from = std::max(0, static_cast<int>(std::ceil(crossings[i] * kSamples - 0.5F)));
                            const int to = std::min(grid, static_cast<int>(std::ceil(crossings[i + 1] * kSamples - 0.5F)));
                            for (int column = from; column < to; ++column) ++line[column / kSamples];
                        }
                    }
                    blend(shape.fills[static_cast<std::size_t>(style) - 1]);
                }
                for (int style = lineStart + 1; style <= lineEnd; ++style) {
                    const auto& stroke = shape.lines[static_cast<std::size_t>(style) - 1];
                    // Flash draws a stroke thinner than a pixel one pixel wide.
                    const float half = std::max(stroke.width * Scale(place), 1.0F) * kSamples / 2;
                    hit.assign(static_cast<std::size_t>(grid) * grid, 0);
                    bool any = false;
                    for (const auto& e : shape.edges) {
                        if (e.line != style) continue;
                        any = true;
                        auto a = place.Apply(e.a), b = place.Apply(e.b);
                        a = {a.x * kSamples, a.y * kSamples};
                        b = {b.x * kSamples, b.y * kSamples};
                        const float dx = b.x - a.x, dy = b.y - a.y, length2 = dx * dx + dy * dy;
                        const int x0 = std::max(0, static_cast<int>(std::floor(std::min(a.x, b.x) - half)));
                        const int x1 = std::min(grid - 1, static_cast<int>(std::ceil(std::max(a.x, b.x) + half)));
                        const int y0 = std::max(0, static_cast<int>(std::floor(std::min(a.y, b.y) - half)));
                        const int y1 = std::min(grid - 1, static_cast<int>(std::ceil(std::max(a.y, b.y) + half)));
                        for (int y = y0; y <= y1; ++y)
                            for (int x = x0; x <= x1; ++x) {
                                const float px = static_cast<float>(x) + 0.5F - a.x, py = static_cast<float>(y) + 0.5F - a.y;
                                const float t = length2 > 0 ? std::clamp((px * dx + py * dy) / length2, 0.0F, 1.0F) : 0.0F;
                                const float ex = px - t * dx, ey = py - t * dy;
                                if (ex * ex + ey * ey <= half * half) hit[static_cast<std::size_t>(y) * grid + x] = 1;
                            }
                    }
                    if (!any) continue;
                    std::ranges::fill(count, std::uint8_t{0});
                    for (int y = 0; y < grid; ++y)
                        for (int x = 0; x < grid; ++x)
                            count[static_cast<std::size_t>(y / kSamples) * size + x / kSamples] += hit[static_cast<std::size_t>(y) * grid + x];
                    blend(stroke.fill);
                }
                fillStart = fillEnd;
                lineStart = lineEnd;
            }
        }

        void Collect(std::uint16_t id, const Matrix& matrix, std::vector<Draw>& out, int depth,
                     const std::unordered_map<std::uint16_t, Shape>& shapes, const std::unordered_map<std::uint16_t, std::vector<Library::Place>>& sprites) {
            if (depth > 16) return;
            if (const auto shape = shapes.find(id); shape != shapes.end()) {
                out.push_back({&shape->second, matrix});
                return;
            }
            const auto sprite = sprites.find(id);
            if (sprite == sprites.end()) return;
            auto places = sprite->second;
            std::ranges::sort(places, {}, &Library::Place::depth);
            for (const auto& place : places)
                if (!place.hidden) Collect(place.id, place.matrix.Then(matrix), out, depth + 1, shapes, sprites);
        }

        bool Inflate(std::span<const std::uint8_t> packed, std::vector<std::uint8_t>& out) {
            auto size = static_cast<uLongf>(out.size());
            return !packed.empty() && uncompress(out.data(), &size, packed.data(), static_cast<uLong>(packed.size())) == Z_OK && size == out.size();
        }

        std::uint8_t Brightness(float red, float green, float blue, float alpha, bool premultiplied) {
            const float luma = 0.299F * red + 0.587F * green + 0.114F * blue;
            const float value = premultiplied ? (alpha > 0 ? luma * 255.0F / alpha : 0.0F) : luma;
            return static_cast<std::uint8_t>(std::lround(std::clamp(value, 0.0F, 255.0F)));
        }

        // DefineBitsLossless(2): a palette, 15-bit or 32-bit image, zlib-compressed; version 2's colours carry
        // premultiplied alpha.
        Image Lossless(Reader& r, std::size_t end, std::span<const std::uint8_t> data, bool withAlpha) {
            const int format = r.U8(), width = r.U16(), height = r.U16();
            const int colors = format == 3 ? r.U8() + 1 : 0;
            if (!r.Ok() || width <= 0 || height <= 0 || r.Pos() > end || (format != 3 && format != 4 && format != 5)) return {};
            const int entry = withAlpha ? 4 : 3;
            const int stride = format == 3 ? (width + 3) & ~3 : format == 4 ? (width * 2 + 3) & ~3 : width * 4;
            const std::size_t table = format == 3 ? static_cast<std::size_t>(colors) * entry : 0;
            if (static_cast<std::size_t>(stride) * height > kMaxInflated) return {};
            std::vector<std::uint8_t> raw(table + static_cast<std::size_t>(stride) * height);
            if (!Inflate(data.subspan(r.Pos(), end - r.Pos()), raw)) return {};
            Image image{width, height, std::vector<std::uint8_t>(static_cast<std::size_t>(width) * height), std::vector<std::uint8_t>(static_cast<std::size_t>(width) * height)};
            for (int y = 0; y < height; ++y)
                for (int x = 0; x < width; ++x) {
                    const auto* row = raw.data() + table + static_cast<std::size_t>(y) * stride;
                    float red, green, blue, alpha = 255;
                    if (format == 3) {
                        if (row[x] >= colors) continue;
                        const auto* color = raw.data() + static_cast<std::size_t>(row[x]) * entry;
                        red = color[0], green = color[1], blue = color[2];
                        if (withAlpha) alpha = color[3];
                    } else if (format == 4) {
                        const int pixel = row[x * 2] << 8 | row[x * 2 + 1];
                        red = static_cast<float>((pixel >> 10 & 31) * 255 / 31);
                        green = static_cast<float>((pixel >> 5 & 31) * 255 / 31);
                        blue = static_cast<float>((pixel & 31) * 255 / 31);
                    } else {
                        const auto* pixel = row + x * 4;
                        if (withAlpha) alpha = pixel[0];
                        red = pixel[1], green = pixel[2], blue = pixel[3];
                    }
                    const auto i = static_cast<std::size_t>(y) * width + x;
                    image.brightness[i] = Brightness(red, green, blue, alpha, withAlpha);
                    image.alpha[i] = static_cast<std::uint8_t>(alpha);
                }
            return image;
        }

        // DefineBits/JPEG2/3/4: a JPEG (or PNG or GIF) file, with a separate zlib alpha plane for a JPEG in 3 and 4.
        Image Encoded(std::span<const std::uint8_t> tables, std::span<const std::uint8_t> file, std::span<const std::uint8_t> alphaPlane) {
            std::vector<std::uint8_t> bytes(tables.begin(), tables.end());
            bytes.insert(bytes.end(), file.begin(), file.end());
            const bool jpeg = bytes.size() > 2 && bytes[0] == 0xFF && (bytes[1] == 0xD8 || bytes[1] == 0xD9);
            // Flash writes a stray end-then-start marker pair at the front or between the tables and the image;
            // FF D9 never occurs inside JPEG data otherwise.
            if (jpeg)
                for (std::size_t i = 0; i + 4 <= bytes.size();) {
                    if (bytes[i] == 0xFF && bytes[i + 1] == 0xD9 && bytes[i + 2] == 0xFF && bytes[i + 3] == 0xD8) bytes.erase(bytes.begin() + static_cast<std::ptrdiff_t>(i), bytes.begin() + static_cast<std::ptrdiff_t>(i) + 4);
                    else ++i;
                }
            const auto decoded = images::Decode(bytes);
            if (!decoded) return {};
            const int width = decoded->width, height = decoded->height;
            Image image{width, height, std::vector<std::uint8_t>(static_cast<std::size_t>(width) * height), std::vector<std::uint8_t>(static_cast<std::size_t>(width) * height)};
            for (std::size_t i = 0; i < image.alpha.size(); ++i) {
                const auto* pixel = decoded->pixels.data() + i * 4;
                image.brightness[i] = Brightness(pixel[0], pixel[1], pixel[2], pixel[3], false);
                image.alpha[i] = pixel[3];
            }
            if (jpeg && !alphaPlane.empty()) {
                std::vector<std::uint8_t> alpha(image.alpha.size());
                if (Inflate(alphaPlane, alpha)) image.alpha = std::move(alpha);
            }
            return image;
        }
    }

    Library::Matrix Library::Matrix::Inverse() const {
        const float det = sx * sy - r0 * r1;
        if (std::abs(det) < 1e-12F) return {0, 0, 0, 0, 0, 0};
        const Matrix m{sy / det, -r0 / det, -r1 / det, sx / det, 0, 0};
        return {m.sx, m.r0, m.r1, m.sy, -(m.sx * tx + m.r1 * ty), -(m.r0 * tx + m.sy * ty)};
    }

    Library::Matrix Library::Matrix::Then(const Matrix& outer) const {
        return {outer.sx * sx + outer.r1 * r0, outer.r0 * sx + outer.sy * r0, outer.sx * r1 + outer.r1 * sy,
                outer.r0 * r1 + outer.sy * sy, outer.sx * tx + outer.r1 * ty + outer.tx, outer.r0 * tx + outer.sy * ty + outer.ty};
    }

    bool Library::Load(std::span<const std::uint8_t> file) {
        shapes_.clear();
        sprites_.clear();
        images_.clear();
        classes_.clear();
        if (file.size() < 8 || file[1] != 'W' || file[2] != 'S') return false;
        std::vector<std::uint8_t> inflated;
        std::span<const std::uint8_t> data = file;
        const std::size_t fileLength = static_cast<std::size_t>(file[4]) | file[5] << 8 | file[6] << 16 | static_cast<std::size_t>(file[7]) << 24;
        if (file[0] == 'C') {
            if (fileLength < 8 || fileLength > kMaxInflated) return false;
            inflated.assign(file.begin(), file.begin() + 8);
            inflated.resize(fileLength);
            uLongf size = static_cast<uLongf>(fileLength - 8);
            if (uncompress(inflated.data() + 8, &size, file.data() + 8, static_cast<uLong>(file.size() - 8)) != Z_OK) return false;
            inflated.resize(8 + size);
            data = inflated;
        } else if (file[0] == 'Z') {
            // After the 8-byte header: the packed length (4 bytes), then the LZMA stream's 5-byte header and data.
            if (fileLength < 8 || fileLength > kMaxInflated || file.size() < 17) return false;
            auto body = lzma::Decode(file.subspan(12, 5), file.subspan(17), fileLength - 8);
            if (!body) return false;
            inflated.assign(file.begin(), file.begin() + 8);
            inflated.insert(inflated.end(), body->begin(), body->end());
            data = inflated;
        } else if (file[0] != 'F') {
            return false;
        }
        Reader r(data, 8);
        SkipRect(r);
        r.U16();
        r.U16();
        std::vector<std::pair<std::uint16_t, std::string>> names;
        std::span<const std::uint8_t> jpegTables;
        auto readTags = [&](auto& self, std::size_t end, std::vector<Place>* sprite) -> void {
            bool shown = false;
            while (r.Ok() && r.Pos() + 2 <= end) {
                const auto header = r.U16();
                const int code = header >> 6;
                std::size_t length = header & 0x3F;
                if (length == 0x3F) length = r.U32();
                const auto start = r.Pos(), next = start + length;
                if (next > end || !r.Ok()) return;
                if (code == 0) return;
                if (sprite) {
                    if (code == 1) shown = true;
                    if (!shown && (code == 4 || code == 26 || code == 70)) ReadPlace(r, code, *sprite);
                } else if (code == 2 || code == 22 || code == 32 || code == 83) {
                    const auto id = r.U16();
                    shapes_[id] = ReadShape(r, code == 2 ? 1 : code == 22 ? 2 : code == 32 ? 3 : 4, next);
                } else if (code == 39) {
                    const auto id = r.U16();
                    r.U16();
                    std::vector<Place> places;
                    self(self, next, &places);
                    sprites_[id] = std::move(places);
                } else if (code == 8) {
                    jpegTables = data.subspan(start, length);
                } else if (code == 20 || code == 36) {
                    const auto id = r.U16();
                    images_[id] = Lossless(r, next, data, code == 36);
                } else if (code == 6 || code == 21) {
                    const auto id = r.U16();
                    if (r.Ok() && r.Pos() <= next)
                        images_[id] = Encoded(code == 6 ? jpegTables : std::span<const std::uint8_t>{}, data.subspan(r.Pos(), next - r.Pos()), {});
                } else if (code == 35 || code == 90) {
                    const auto id = r.U16();
                    const std::size_t size = r.U32();
                    if (code == 90) r.U16();
                    if (r.Ok() && r.Pos() <= next && size <= next - r.Pos())
                        images_[id] = Encoded({}, data.subspan(r.Pos(), size), data.subspan(r.Pos() + size, next - r.Pos() - size));
                } else if (code == 76 || code == 56) {
                    const int count = r.U16();
                    for (int i = 0; i < count && r.Ok(); ++i) {
                        const auto id = r.U16();
                        names.emplace_back(id, r.String());
                    }
                }
                r.Seek(next);
            }
        };
        readTags(readTags, data.size(), nullptr);
        for (auto& [id, name] : names) classes_[std::move(name)] = id;
        return !classes_.empty();
    }

    bool Library::Has(std::string_view className) const { return classes_.contains(std::string(className)); }

    std::vector<Bitmap> Library::Render(std::string_view className, int size) const {
        const auto found = classes_.find(std::string(className));
        if (found == classes_.end() || size <= 0) return {};
        std::vector<std::vector<Draw>> layers;
        if (const auto sprite = sprites_.find(found->second); sprite != sprites_.end()) {
            auto places = sprite->second;
            std::ranges::sort(places, {}, &Place::depth);
            for (const auto& place : places) {
                if (place.hidden) continue;
                auto& layer = layers.emplace_back();
                Collect(place.id, place.matrix, layer, 0, shapes_, sprites_);
            }
        } else {
            Collect(found->second, {}, layers.emplace_back(), 0, shapes_, sprites_);
        }
        float x0 = 1e30F, y0 = 1e30F, x1 = -1e30F, y1 = -1e30F;
        for (const auto& layer : layers)
            for (const auto& draw : layer)
                for (const auto& e : draw.shape->edges) {
                    const float pad = e.line ? draw.shape->lines[static_cast<std::size_t>(e.line) - 1].width * Scale(draw.matrix) / 2 : 0.0F;
                    for (const auto p : {draw.matrix.Apply(e.a), draw.matrix.Apply(e.b)}) {
                        x0 = std::min(x0, p.x - pad);
                        y0 = std::min(y0, p.y - pad);
                        x1 = std::max(x1, p.x + pad);
                        y1 = std::max(y1, p.y + pad);
                    }
                }
        if (x1 <= x0 || y1 <= y0) return {};
        const float margin = static_cast<float>(size) / 32.0F, box = static_cast<float>(size) - 2 * margin;
        const float scale = box / std::max(x1 - x0, y1 - y0);
        const float dx = margin + (box - (x1 - x0) * scale) / 2 - x0 * scale, dy = margin + (box - (y1 - y0) * scale) / 2 - y0 * scale;
        const Matrix fit{scale, 0, 0, scale, dx, dy};
        std::vector<Bitmap> out;
        bool any = false;
        for (const auto& layer : layers) {
            Bitmap bitmap{size, std::vector<std::uint8_t>(static_cast<std::size_t>(size) * size)};
            std::vector<float> value(bitmap.alpha.size());
            for (const auto& draw : layer) Paint(value, size, draw, fit, images_);
            for (std::size_t i = 0; i < value.size(); ++i) {
                bitmap.alpha[i] = static_cast<std::uint8_t>(std::lround(std::clamp(value[i], 0.0F, 1.0F) * 255.0F));
                any = any || bitmap.alpha[i];
            }
            out.push_back(std::move(bitmap));
        }
        return any ? out : std::vector<Bitmap>{};
    }

    std::vector<Bitmap> WithSubIcon(std::vector<Bitmap> main, const std::vector<Bitmap>& sub) {
        if (main.empty() || sub.empty()) return main;
        // FallUI hangs the sub-icon 2 px of a 26 px icon past the corner, which a square icon can't hold; the black
        // copy keeps its 1 px up-left offset.
        const int size = main.front().size, half = size / 2, shift = std::max(1, static_cast<int>(std::lround(size / 26.0)));
        auto subAt = [&](int x, int y) {
            if (x < half || y < half || x >= size || y >= size) return 0;
            int clear = 255;
            for (const auto& layer : sub) {
                if (layer.size != size) continue;
                int box = 0;
                for (int k = 0; k < 4; ++k) box += layer.alpha[static_cast<std::size_t>((y - half) * 2 + k / 2) * size + (x - half) * 2 + k % 2];
                clear = clear * (255 - box / 4) / 255;
            }
            return 255 - clear;
        };
        Bitmap shadow{size, std::vector<std::uint8_t>(static_cast<std::size_t>(size) * size)}, placed = shadow;
        for (int y = 0; y < size; ++y)
            for (int x = 0; x < size; ++x) {
                const auto i = static_cast<std::size_t>(y) * size + x;
                placed.alpha[i] = static_cast<std::uint8_t>(subAt(x, y));
                shadow.alpha[i] = static_cast<std::uint8_t>(subAt(x + shift, y + shift));
            }
        main.push_back(std::move(shadow));
        main.push_back(std::move(placed));
        return main;
    }

    void AppendRuns(std::vector<fusionui::screens::hud::IconRun>& runs, const Bitmap& bitmap, int grid, std::uint32_t color) {
        namespace icons = fusionframework::icons;
        const auto append = [&](std::uint32_t ink, auto alphaOf) {
            icons::Icon icon;
            for (int y = 0; y < bitmap.size; ++y) {
                const auto* row = bitmap.alpha.data() + static_cast<std::size_t>(y) * bitmap.size;
                for (int x = 0, end; x < bitmap.size; x = end) {
                    const int alpha = alphaOf(row[x]);
                    for (end = x + 1; end < bitmap.size && alphaOf(row[end]) == alpha; ++end) {}
                    if (alpha > 0) icon.push_back({x, y, end - x, alpha});
                }
            }
            if (grid != bitmap.size) icon = icons::Downsample(icon, bitmap.size, grid);
            for (const auto& run : icon) runs.push_back({run.x, run.y, run.length, run.alpha, ink});
        };
        if (!color) return append(0, [](int alpha) { return alpha; });
        // Half the colour, solid from brightness 0.5 up, and the full colour over it: together the colour times the
        // brightness. A colour per shade would blend its own edges with the row.
        append(0xFF000000 | (color >> 1 & 0x7F7F7F), [](int alpha) { return std::min(255, 2 * alpha); });
        append(color, [](int alpha) { return 2 * alpha - 255; });
    }

    std::string Pack(const Bitmap& bitmap) {
        auto size = compressBound(static_cast<uLong>(bitmap.alpha.size()));
        std::vector<std::uint8_t> packed(size);
        if (compress2(packed.data(), &size, bitmap.alpha.data(), static_cast<uLong>(bitmap.alpha.size()), Z_BEST_COMPRESSION) != Z_OK) return {};
        static constexpr char kDigits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        std::string text;
        for (uLong i = 0; i < size; i += 3) {
            const std::uint32_t chunk = packed[i] << 16 | (i + 1 < size ? packed[i + 1] << 8 : 0) | (i + 2 < size ? packed[i + 2] : 0);
            text += kDigits[chunk >> 18 & 63];
            text += kDigits[chunk >> 12 & 63];
            text += i + 1 < size ? kDigits[chunk >> 6 & 63] : '=';
            text += i + 2 < size ? kDigits[chunk & 63] : '=';
        }
        return text;
    }

    Bitmap Unpack(std::string_view text, int size) {
        const auto packed = fusionframework::icons::Base64(text);
        Bitmap bitmap{size, std::vector<std::uint8_t>(static_cast<std::size_t>(size) * size)};
        auto length = static_cast<uLongf>(bitmap.alpha.size());
        if (size <= 0 || packed.empty() || uncompress(bitmap.alpha.data(), &length, packed.data(), static_cast<uLong>(packed.size())) != Z_OK ||
            length != bitmap.alpha.size())
            return {};
        return bitmap;
    }
}
