#pragma once
// Moves the vertices of a skinned mesh in the game's packed vertex format. No engine types.
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

namespace fusionhud::looks::body {
    struct Vec3 {
        float x = 0, y = 0, z = 0;
        friend Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
        friend Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
        friend Vec3 operator*(Vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
        bool operator==(const Vec3&) const = default;
    };
    inline float Dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    inline Vec3 Cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

    // Not _mm_cvtph_ps: the oldest processors the game runs on lack it.
    inline float FromHalf(std::uint16_t half) {
        const std::uint32_t sign = (half & 0x8000u) << 16, exponent = half >> 10 & 31u, mantissa = half & 0x3FFu;
        if (exponent == 31) return std::bit_cast<float>(sign | 0x7F800000u | mantissa << 13);
        if (exponent) return std::bit_cast<float>(sign | (exponent + 112) << 23 | mantissa << 13);
        const float value = static_cast<float>(mantissa) / 16777216.0F;
        return sign ? -value : value;
    }

    inline std::uint16_t ToHalf(float value) {
        const auto sign = static_cast<std::uint16_t>(std::signbit(value) ? 0x8000 : 0);
        const float size = std::min(std::abs(value), 65504.0F);
        if (size < 1.0F / 16384) return static_cast<std::uint16_t>(sign | std::lround(size * 16777216.0F));
        const auto rounded = std::bit_cast<std::uint32_t>(size) + 0x1000u;
        return static_cast<std::uint16_t>(sign | std::min(((rounded >> 23) - 112) << 10 | (rounded >> 13 & 0x3FFu), 0x7BFFu));
    }

    // BSGraphics::VertexDesc: four-bit offsets and sizes in dwords, then the flags from bit 44.
    struct VertexFormat {
        std::size_t stride, normal, tangent;
        bool hasNormal, hasTangent, full;

        explicit VertexFormat(std::uint64_t desc)
            : stride((desc & 0xF) * 4),
              normal((desc >> 16 & 0xF) * 4),
              tangent((desc >> 20 & 0xF) * 4),
              hasNormal(desc >> 44 & 1 << 3),
              hasTangent(desc >> 44 & 1 << 4),
              full(desc >> 44 & 1 << 10) {}

        bool Valid() const {
            const std::size_t position = full ? 16 : 8;
            return stride >= position && (!hasNormal || (normal >= position && normal + 4 <= stride)) &&
                   (!hasTangent || (hasNormal && tangent >= position && tangent + 4 <= stride));
        }
    };

    namespace detail {
        template <class T>
        T Get(const std::byte* at) {
            T value;
            std::memcpy(&value, at, sizeof(T));
            return value;
        }
        template <class T>
        void Put(std::byte* at, T value) {
            std::memcpy(at, &value, sizeof(T));
        }
        inline float FromByte(std::byte value) { return static_cast<float>(std::to_integer<int>(value)) / 127.5F - 1.0F; }
        inline std::byte ToByte(float value) { return static_cast<std::byte>(std::lround((std::clamp(value, -1.0F, 1.0F) + 1.0F) * 127.5F)); }
        inline Vec3 FromBytes(const std::byte* at) { return {FromByte(at[0]), FromByte(at[1]), FromByte(at[2])}; }
        inline void ToBytes(std::byte* at, Vec3 value) { at[0] = ToByte(value.x), at[1] = ToByte(value.y), at[2] = ToByte(value.z); }

        struct Weld {
            std::array<std::uint32_t, 4> key{};
            bool operator==(const Weld&) const = default;
        };
        struct WeldHash {
            std::size_t operator()(const Weld& weld) const {
                std::uint64_t hash = 14695981039346656037ull;
                for (const auto part : weld.key) hash = (hash ^ part) * 1099511628211ull;
                return static_cast<std::size_t>(hash ^ hash >> 29);
            }
        };
    }

    inline Vec3 Position(const std::byte* vertex, const VertexFormat& format) {
        if (format.full) return detail::Get<Vec3>(vertex);
        const auto half = detail::Get<std::array<std::uint16_t, 3>>(vertex);
        return {FromHalf(half[0]), FromHalf(half[1]), FromHalf(half[2])};
    }

    inline void SetPosition(std::byte* vertex, const VertexFormat& format, Vec3 position) {
        if (format.full) detail::Put(vertex, position);
        else detail::Put(vertex, std::array{ToHalf(position.x), ToHalf(position.y), ToHalf(position.z)});
    }

    // One offset to each vertex. Each vertex's authored normal and tangents turn as much as the surface around it does.
    // None: the mesh is not what it claims to be.
    inline std::optional<std::vector<std::byte>> Moved(std::span<const std::byte> vertices, std::uint64_t desc, std::span<const std::uint16_t> indices,
                                                       std::span<const Vec3> offsets) {
        const VertexFormat format(desc);
        const auto count = offsets.size();
        if (!format.Valid() || !count || vertices.size() < count * format.stride) return std::nullopt;
        if (std::ranges::any_of(indices, [&](auto index) { return index >= count; })) return std::nullopt;
        std::vector<std::byte> out(vertices.begin(), vertices.begin() + static_cast<std::ptrdiff_t>(count * format.stride));
        const auto at = [&](std::size_t i) { return out.data() + i * format.stride; };

        std::vector<Vec3> before(count), after(count);
        for (std::size_t i = 0; i < count; ++i) {
            before[i] = Position(at(i), format);
            if (offsets[i] != Vec3{}) SetPosition(at(i), format, before[i] + offsets[i]);
            after[i] = Position(at(i), format);
        }
        if (!format.hasNormal) return out;

        // Vertices split along a texture seam turn as one. Those of opposite sides of a cloth have other normals.
        std::vector<std::uint32_t> welded(count);
        std::unordered_map<detail::Weld, std::uint32_t, detail::WeldHash> welds;
        welds.reserve(count);
        for (std::size_t i = 0; i < count; ++i) {
            detail::Weld weld;
            std::memcpy(weld.key.data(), &before[i], sizeof(Vec3));
            std::memcpy(&weld.key[3], at(i) + format.normal, 3);
            welded[i] = welds.try_emplace(weld, static_cast<std::uint32_t>(i)).first->second;
        }
        std::vector<Vec3> was(count), is(count);
        for (std::size_t t = 0; t + 2 < indices.size(); t += 3) {
            const std::array corner{indices[t], indices[t + 1], indices[t + 2]};
            const auto normal = [&](const std::vector<Vec3>& points) { return Cross(points[corner[1]] - points[corner[0]], points[corner[2]] - points[corner[0]]); };
            const auto old = normal(before), now = normal(after);
            for (const auto i : corner) was[welded[i]] = was[welded[i]] + old, is[welded[i]] = is[welded[i]] + now;
        }
        for (std::size_t i = 0; i < count; ++i) {
            auto from = was[welded[i]], to = is[welded[i]];
            if (from == to) continue;
            const float lengths = std::sqrt(Dot(from, from)) * std::sqrt(Dot(to, to));
            if (!(lengths > 1e-12F) || !std::isfinite(lengths)) continue;
            from = from * (1 / std::sqrt(Dot(from, from))), to = to * (1 / std::sqrt(Dot(to, to)));
            const float cosine = Dot(from, to);
            if (cosine < -0.9F) continue;  // turned inside out: no direction to turn it in
            const auto axis = Cross(from, to);
            const auto turned = [&](Vec3 v) { return v * cosine + Cross(axis, v) + axis * (Dot(axis, v) / (1 + cosine)); };
            auto* vertex = at(i);
            detail::ToBytes(vertex + format.normal, turned(detail::FromBytes(vertex + format.normal)));
            if (!format.hasTangent) continue;
            detail::ToBytes(vertex + format.tangent, turned(detail::FromBytes(vertex + format.tangent)));
            // The bitangent fills the fourth place of the position, the normal and the tangent.
            auto *y = vertex + format.normal + 3, *z = vertex + format.tangent + 3;
            const auto bitangent = turned({format.full ? detail::Get<float>(vertex + 12) : FromHalf(detail::Get<std::uint16_t>(vertex + 6)), detail::FromByte(*y), detail::FromByte(*z)});
            if (format.full) detail::Put(vertex + 12, bitangent.x);
            else detail::Put(vertex + 6, ToHalf(bitangent.x));
            *y = detail::ToByte(bitangent.y), *z = detail::ToByte(bitangent.z);
        }
        return out;
    }
}
