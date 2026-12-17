#include "core/Images.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <utility>

namespace fusionhud::images {
    namespace {
        constexpr int kMaxSide = 16384;

        std::uint32_t U32(std::span<const std::uint8_t> data, std::size_t at) {
            std::uint32_t value = 0;
            std::memcpy(&value, data.data() + at, 4);
            return value;
        }

        constexpr std::uint32_t FourCC(const char (&text)[5]) {
            return static_cast<std::uint8_t>(text[0]) | static_cast<std::uint8_t>(text[1]) << 8 | static_cast<std::uint8_t>(text[2]) << 16 |
                   static_cast<std::uint32_t>(static_cast<std::uint8_t>(text[3])) << 24;
        }

        enum class Format { Unknown, Bc1, Bc2, Bc3, Bc4, Bc5, Bc7, Masks };

        struct Masks {
            std::uint32_t bits = 0, r = 0, g = 0, b = 0, a = 0;
            bool luminance = false;
        };

        void Expand565(std::uint16_t color, std::uint8_t* out) {
            const int r = color >> 11 & 31, g = color >> 5 & 63, b = color & 31;
            out[0] = static_cast<std::uint8_t>(r << 3 | r >> 2);
            out[1] = static_cast<std::uint8_t>(g << 2 | g >> 4);
            out[2] = static_cast<std::uint8_t>(b << 3 | b >> 2);
        }

        // BC1's colours; BC2's and BC3's colour half always has four colours.
        void Bc1(const std::uint8_t* block, std::uint8_t* out, bool punchThrough) {
            const auto c0 = static_cast<std::uint16_t>(block[0] | block[1] << 8), c1 = static_cast<std::uint16_t>(block[2] | block[3] << 8);
            std::uint8_t palette[4][4]{};
            Expand565(c0, palette[0]);
            Expand565(c1, palette[1]);
            palette[0][3] = palette[1][3] = palette[2][3] = 255;
            if (c0 > c1 || !punchThrough) {
                for (int c = 0; c < 3; ++c) {
                    palette[2][c] = static_cast<std::uint8_t>((2 * palette[0][c] + palette[1][c] + 1) / 3);
                    palette[3][c] = static_cast<std::uint8_t>((palette[0][c] + 2 * palette[1][c] + 1) / 3);
                }
                palette[3][3] = 255;
            } else {
                for (int c = 0; c < 3; ++c) palette[2][c] = static_cast<std::uint8_t>((palette[0][c] + palette[1][c] + 1) / 2);
            }
            const std::uint32_t indices = block[4] | block[5] << 8 | block[6] << 16 | static_cast<std::uint32_t>(block[7]) << 24;
            for (int i = 0; i < 16; ++i) std::memcpy(out + i * 4, palette[indices >> (2 * i) & 3], 4);
        }

        void Bc4(const std::uint8_t* block, std::uint8_t* out, int channel) {
            const int a0 = block[0], a1 = block[1];
            int palette[8]{a0, a1};
            if (a0 > a1) {
                for (int i = 1; i < 7; ++i) palette[i + 1] = ((7 - i) * a0 + i * a1 + 3) / 7;
            } else {
                for (int i = 1; i < 5; ++i) palette[i + 1] = ((5 - i) * a0 + i * a1 + 2) / 5;
                palette[6] = 0;
                palette[7] = 255;
            }
            std::uint64_t indices = 0;
            for (int i = 0; i < 6; ++i) indices |= static_cast<std::uint64_t>(block[2 + i]) << (8 * i);
            for (int i = 0; i < 16; ++i) out[i * 4 + channel] = static_cast<std::uint8_t>(palette[indices >> (3 * i) & 7]);
        }

        // BC7's tables, as the format defines them: each 2-subset partition as a mask (bit i set: pixel i is in subset 1),
        // each 3-subset partition pixel by pixel, and the pixel that anchors each subset after the first.
        constexpr std::uint16_t kPartition2[64]{
            0xCCCC, 0x8888, 0xEEEE, 0xECC8, 0xC880, 0xFEEC, 0xFEC8, 0xEC80, 0xC800, 0xFFEC, 0xFE80, 0xE800, 0xFFE8, 0xFF00, 0xFFF0, 0xF000,
            0xF710, 0x008E, 0x7100, 0x08CE, 0x008C, 0x7310, 0x3100, 0x8CCE, 0x088C, 0x3110, 0x6666, 0x366C, 0x17E8, 0x0FF0, 0x718E, 0x399C,
            0xAAAA, 0xF0F0, 0x5A5A, 0x33CC, 0x3C3C, 0x55AA, 0x9696, 0xA55A, 0x73CE, 0x13C8, 0x324C, 0x3BDC, 0x6996, 0xC33C, 0x9966, 0x0660,
            0x0272, 0x04E4, 0x4E40, 0x2720, 0xC936, 0x936C, 0x39C6, 0x639C, 0x9336, 0x9CC6, 0x817E, 0xE718, 0xCCF0, 0x0FCC, 0x7744, 0xEE22};
        constexpr std::uint8_t kPartition3[64][16]{
            {0, 0, 1, 1, 0, 0, 1, 1, 0, 2, 2, 1, 2, 2, 2, 2}, {0, 0, 0, 1, 0, 0, 1, 1, 2, 2, 1, 1, 2, 2, 2, 1},
            {0, 0, 0, 0, 2, 0, 0, 1, 2, 2, 1, 1, 2, 2, 1, 1}, {0, 2, 2, 2, 0, 0, 2, 2, 0, 0, 1, 1, 0, 1, 1, 1},
            {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 2, 2, 1, 1, 2, 2}, {0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 2, 2, 0, 0, 2, 2},
            {0, 0, 2, 2, 0, 0, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1}, {0, 0, 1, 1, 0, 0, 1, 1, 2, 2, 1, 1, 2, 2, 1, 1},
            {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2}, {0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2},
            {0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2}, {0, 0, 1, 2, 0, 0, 1, 2, 0, 0, 1, 2, 0, 0, 1, 2},
            {0, 1, 1, 2, 0, 1, 1, 2, 0, 1, 1, 2, 0, 1, 1, 2}, {0, 1, 2, 2, 0, 1, 2, 2, 0, 1, 2, 2, 0, 1, 2, 2},
            {0, 0, 1, 1, 0, 1, 1, 2, 1, 1, 2, 2, 1, 2, 2, 2}, {0, 0, 1, 1, 2, 0, 0, 1, 2, 2, 0, 0, 2, 2, 2, 0},
            {0, 0, 0, 1, 0, 0, 1, 1, 0, 1, 1, 2, 1, 1, 2, 2}, {0, 1, 1, 1, 0, 0, 1, 1, 2, 0, 0, 1, 2, 2, 0, 0},
            {0, 0, 0, 0, 1, 1, 2, 2, 1, 1, 2, 2, 1, 1, 2, 2}, {0, 0, 2, 2, 0, 0, 2, 2, 0, 0, 2, 2, 1, 1, 1, 1},
            {0, 1, 1, 1, 0, 1, 1, 1, 0, 2, 2, 2, 0, 2, 2, 2}, {0, 0, 0, 1, 0, 0, 0, 1, 2, 2, 2, 1, 2, 2, 2, 1},
            {0, 0, 0, 0, 0, 0, 1, 1, 0, 1, 2, 2, 0, 1, 2, 2}, {0, 0, 0, 0, 1, 1, 0, 0, 2, 2, 1, 0, 2, 2, 1, 0},
            {0, 1, 2, 2, 0, 1, 2, 2, 0, 0, 1, 1, 0, 0, 0, 0}, {0, 0, 1, 2, 0, 0, 1, 2, 1, 1, 2, 2, 2, 2, 2, 2},
            {0, 1, 1, 0, 1, 2, 2, 1, 1, 2, 2, 1, 0, 1, 1, 0}, {0, 0, 0, 0, 0, 1, 1, 0, 1, 2, 2, 1, 1, 2, 2, 1},
            {0, 0, 2, 2, 1, 1, 0, 2, 1, 1, 0, 2, 0, 0, 2, 2}, {0, 1, 1, 0, 0, 1, 1, 0, 2, 0, 0, 2, 2, 2, 2, 2},
            {0, 0, 1, 1, 0, 1, 2, 2, 0, 1, 2, 2, 0, 0, 1, 1}, {0, 0, 0, 0, 2, 0, 0, 0, 2, 2, 1, 1, 2, 2, 2, 1},
            {0, 0, 0, 0, 0, 0, 0, 2, 1, 1, 2, 2, 1, 2, 2, 2}, {0, 2, 2, 2, 0, 0, 2, 2, 0, 0, 1, 2, 0, 0, 1, 1},
            {0, 0, 1, 1, 0, 0, 1, 2, 0, 0, 2, 2, 0, 2, 2, 2}, {0, 1, 2, 0, 0, 1, 2, 0, 0, 1, 2, 0, 0, 1, 2, 0},
            {0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 0, 0, 0, 0}, {0, 1, 2, 0, 1, 2, 0, 1, 2, 0, 1, 2, 0, 1, 2, 0},
            {0, 1, 2, 0, 2, 0, 1, 2, 1, 2, 0, 1, 0, 1, 2, 0}, {0, 0, 1, 1, 2, 2, 0, 0, 1, 1, 2, 2, 0, 0, 1, 1},
            {0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 0, 0, 0, 0, 1, 1}, {0, 1, 0, 1, 0, 1, 0, 1, 2, 2, 2, 2, 2, 2, 2, 2},
            {0, 0, 0, 0, 0, 0, 0, 0, 2, 1, 2, 1, 2, 1, 2, 1}, {0, 0, 2, 2, 1, 1, 2, 2, 0, 0, 2, 2, 1, 1, 2, 2},
            {0, 0, 2, 2, 0, 0, 1, 1, 0, 0, 2, 2, 0, 0, 1, 1}, {0, 2, 2, 0, 1, 2, 2, 1, 0, 2, 2, 0, 1, 2, 2, 1},
            {0, 1, 0, 1, 2, 2, 2, 2, 2, 2, 2, 2, 0, 1, 0, 1}, {0, 0, 0, 0, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1},
            {0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 2, 2, 2, 2}, {0, 2, 2, 2, 0, 1, 1, 1, 0, 2, 2, 2, 0, 1, 1, 1},
            {0, 0, 0, 2, 1, 1, 1, 2, 0, 0, 0, 2, 1, 1, 1, 2}, {0, 0, 0, 0, 2, 1, 1, 2, 2, 1, 1, 2, 2, 1, 1, 2},
            {0, 2, 2, 2, 0, 1, 1, 1, 0, 1, 1, 1, 0, 2, 2, 2}, {0, 0, 0, 2, 1, 1, 1, 2, 1, 1, 1, 2, 0, 0, 0, 2},
            {0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 2, 2, 2, 2}, {0, 0, 0, 0, 0, 0, 0, 0, 2, 1, 1, 2, 2, 1, 1, 2},
            {0, 1, 1, 0, 0, 1, 1, 0, 2, 2, 2, 2, 2, 2, 2, 2}, {0, 0, 2, 2, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 2, 2},
            {0, 0, 2, 2, 1, 1, 2, 2, 1, 1, 2, 2, 0, 0, 2, 2}, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 1, 1, 2},
            {0, 0, 0, 2, 0, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0, 1}, {0, 2, 2, 2, 1, 2, 2, 2, 0, 2, 2, 2, 1, 2, 2, 2},
            {0, 1, 0, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2}, {0, 1, 1, 1, 2, 0, 1, 1, 2, 2, 0, 1, 2, 2, 2, 0}};
        constexpr std::uint8_t kAnchor2[64]{15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 2,  8, 2,  2, 8,
                                            8,  15, 2,  8,  2,  2,  8,  8,  2,  2,  15, 15, 6,  8,  2,  8,  15, 15, 2,  8, 2,  2,
                                            2,  15, 15, 6,  6,  2,  6,  8,  15, 15, 2,  2,  15, 15, 15, 15, 15, 2,  2,  15};
        constexpr std::uint8_t kAnchor3a[64]{3,  3,  15, 15, 8,  3,  15, 15, 8,  8, 6, 6, 6, 5,  3,  3,  3, 3,  8, 15, 3, 3,
                                             6,  10, 5,  8,  8,  6,  8,  5,  15, 15, 8, 15, 3, 5, 6,  10, 8, 15, 15, 3, 15, 5,
                                             15, 15, 15, 15, 3,  15, 5,  5,  5,  8, 5, 10, 5, 10, 8, 13, 15, 12, 3, 3};
        constexpr std::uint8_t kAnchor3b[64]{15, 8,  8, 3,  15, 15, 3,  8,  15, 15, 15, 15, 15, 15, 15, 8,  15, 8,  15, 3,  15, 8,
                                             15, 8,  3, 15, 6,  10, 15, 15, 10, 8,  15, 3,  15, 10, 10, 8,  9,  10, 6,  15, 8,  15,
                                             3,  6,  6, 8,  15, 3,  15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 3,  15, 15, 8};
        constexpr int kWeights2[4]{0, 21, 43, 64};
        constexpr int kWeights3[8]{0, 9, 18, 27, 37, 46, 55, 64};
        constexpr int kWeights4[16]{0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64};

        struct Bc7Mode {
            int subsets, partitionBits, rotationBits, selectorBits, colorBits, alphaBits, endpointPBits, sharedPBits, indexBits, indexBits2;
        };
        constexpr Bc7Mode kModes[8]{
            {3, 4, 0, 0, 4, 0, 1, 0, 3, 0}, {2, 6, 0, 0, 6, 0, 0, 1, 3, 0}, {3, 6, 0, 0, 5, 0, 0, 0, 2, 0}, {2, 6, 0, 0, 7, 0, 1, 0, 2, 0},
            {1, 0, 2, 1, 5, 6, 0, 0, 2, 3}, {1, 0, 2, 0, 7, 8, 0, 0, 2, 2}, {1, 0, 0, 0, 7, 7, 1, 0, 4, 0}, {2, 6, 0, 0, 5, 5, 1, 0, 2, 0}};

        int Weight(int bits, int index) { return bits == 2 ? kWeights2[index] : bits == 3 ? kWeights3[index] : kWeights4[index]; }

        void Bc7(const std::uint8_t* block, std::uint8_t* out) {
            int mode = 0;
            while (mode < 8 && !(block[0] >> mode & 1)) ++mode;
            if (mode == 8) {
                std::memset(out, 0, 64);
                return;
            }
            int position = 0;
            auto read = [&](int count) {
                int value = 0;
                for (int i = 0; i < count; ++i, ++position) value |= (block[position >> 3] >> (position & 7) & 1) << i;
                return value;
            };
            const auto& m = kModes[mode];
            read(mode + 1);
            const int partition = read(m.partitionBits), rotation = read(m.rotationBits), selector = read(m.selectorBits);
            const int endpoints = m.subsets * 2;
            int endpoint[6][4]{};
            for (int c = 0; c < 3; ++c)
                for (int e = 0; e < endpoints; ++e) endpoint[e][c] = read(m.colorBits);
            for (int e = 0; m.alphaBits && e < endpoints; ++e) endpoint[e][3] = read(m.alphaBits);
            int colorBits = m.colorBits, alphaBits = m.alphaBits;
            if (m.endpointPBits || m.sharedPBits) {
                int bit[6]{};
                if (m.endpointPBits) {
                    for (int e = 0; e < endpoints; ++e) bit[e] = read(1);
                } else {
                    for (int s = 0; s < m.subsets; ++s) bit[2 * s] = bit[2 * s + 1] = read(1);
                }
                for (int e = 0; e < endpoints; ++e)
                    for (int c = 0; c < 4; ++c) endpoint[e][c] = endpoint[e][c] << 1 | bit[e];
                ++colorBits;
                if (alphaBits) ++alphaBits;
            }
            auto expand = [](int value, int bits) {
                value <<= 8 - bits;
                return value | value >> bits;
            };
            for (int e = 0; e < endpoints; ++e) {
                for (int c = 0; c < 3; ++c) endpoint[e][c] = expand(endpoint[e][c], colorBits);
                endpoint[e][3] = alphaBits ? expand(endpoint[e][3], alphaBits) : 255;
            }
            auto subsetOf = [&](int i) {
                return m.subsets == 1 ? 0 : m.subsets == 2 ? kPartition2[partition] >> i & 1 : kPartition3[partition][i];
            };
            auto anchor = [&](int i) {
                return i == 0 || (m.subsets == 2 && i == kAnchor2[partition]) || (m.subsets == 3 && (i == kAnchor3a[partition] || i == kAnchor3b[partition]));
            };
            int primary[16]{}, secondary[16]{};
            for (int i = 0; i < 16; ++i) primary[i] = read(m.indexBits - (anchor(i) ? 1 : 0));
            for (int i = 0; m.indexBits2 && i < 16; ++i) secondary[i] = read(m.indexBits2 - (i == 0 ? 1 : 0));
            for (int i = 0; i < 16; ++i) {
                const int s = subsetOf(i);
                const auto& e0 = endpoint[2 * s];
                const auto& e1 = endpoint[2 * s + 1];
                int colorIndex = primary[i], colorIndexBits = m.indexBits, alphaIndex = primary[i], alphaIndexBits = m.indexBits;
                if (m.indexBits2) {
                    alphaIndex = secondary[i];
                    alphaIndexBits = m.indexBits2;
                    if (selector) {
                        std::swap(colorIndex, alphaIndex);
                        std::swap(colorIndexBits, alphaIndexBits);
                    }
                }
                auto* pixel = out + i * 4;
                const int colorWeight = Weight(colorIndexBits, colorIndex), alphaWeight = Weight(alphaIndexBits, alphaIndex);
                for (int c = 0; c < 3; ++c) pixel[c] = static_cast<std::uint8_t>(((64 - colorWeight) * e0[c] + colorWeight * e1[c] + 32) >> 6);
                pixel[3] = static_cast<std::uint8_t>(((64 - alphaWeight) * e0[3] + alphaWeight * e1[3] + 32) >> 6);
                if (rotation) std::swap(pixel[3], pixel[rotation - 1]);
            }
        }

        int Channel(std::uint32_t pixel, std::uint32_t mask) {
            const int shift = std::countr_zero(mask);
            const std::uint64_t max = mask >> shift;
            return static_cast<int>((std::uint64_t{(pixel & mask) >> shift} * 255 + max / 2) / max);
        }
    }

    std::optional<Rgba> DecodeDds(std::span<const std::uint8_t> file) {
        if (file.size() < 128) return std::nullopt;
        return DecodeDdsRegion(file, 0, 0, U32(file, 16), U32(file, 12));
    }

    std::optional<Rgba> DecodeDdsRegion(std::span<const std::uint8_t> file, unsigned x0, unsigned y0, unsigned w, unsigned h) {
        if (file.size() < 128 || std::memcmp(file.data(), "DDS ", 4) != 0) return std::nullopt;
        const auto height = U32(file, 12), width = U32(file, 16), flags = U32(file, 80), fourCC = U32(file, 84);
        if (!width || !height || width > kMaxSide || height > kMaxSide) return std::nullopt;
        std::size_t offset = 128;
        auto format = Format::Unknown;
        Masks masks;
        if ((flags & 0x4) && fourCC == FourCC("DX10")) {
            if (file.size() < 148) return std::nullopt;
            offset = 148;
            switch (U32(file, 128)) {
                case 71: case 72: format = Format::Bc1; break;
                case 74: case 75: format = Format::Bc2; break;
                case 77: case 78: format = Format::Bc3; break;
                case 80: format = Format::Bc4; break;
                case 83: format = Format::Bc5; break;
                case 98: case 99: format = Format::Bc7; break;
                case 28: case 29: masks = {32, 0xFF, 0xFF00, 0xFF0000, 0xFF000000}; break;
                case 87: case 91: masks = {32, 0xFF0000, 0xFF00, 0xFF, 0xFF000000}; break;
                case 88: case 93: masks = {32, 0xFF0000, 0xFF00, 0xFF, 0}; break;
                case 61: masks = {8, 0xFF, 0, 0, 0, true}; break;
                case 65: masks = {8, 0, 0, 0, 0xFF}; break;
                default: return std::nullopt;
            }
            if (masks.bits) format = Format::Masks;
        } else if (flags & 0x4) {
            if (fourCC == FourCC("DXT1")) format = Format::Bc1;
            else if (fourCC == FourCC("DXT2") || fourCC == FourCC("DXT3")) format = Format::Bc2;
            else if (fourCC == FourCC("DXT4") || fourCC == FourCC("DXT5")) format = Format::Bc3;
            else if (fourCC == FourCC("ATI1") || fourCC == FourCC("BC4U")) format = Format::Bc4;
            else if (fourCC == FourCC("ATI2") || fourCC == FourCC("BC5U")) format = Format::Bc5;
            else return std::nullopt;
        } else if (flags & (0x40 | 0x20000 | 0x2)) {
            masks = {U32(file, 88), U32(file, 92), U32(file, 96), U32(file, 100), (flags & 0x3) ? U32(file, 104) : 0u, (flags & 0x20000) != 0};
            if (masks.bits != 8 && masks.bits != 16 && masks.bits != 24 && masks.bits != 32) return std::nullopt;
            format = Format::Masks;
        } else {
            return std::nullopt;
        }

        const std::size_t bytes = masks.bits / 8;
        const std::size_t blocksWide = (width + 3) / 4, blocksHigh = (height + 3) / 4;
        const std::size_t blockBytes = format == Format::Bc1 || format == Format::Bc4 ? 8 : 16;
        // Before the image is allocated: a header alone could ask for a gigabyte.
        if (format == Format::Masks ? file.size() - offset < bytes * width * height : (file.size() - offset) / blockBytes < blocksWide * blocksHigh)
            return std::nullopt;
        if (!w || !h || x0 >= width || y0 >= height || w > width - x0 || h > height - y0) return std::nullopt;
        Rgba image{static_cast<int>(w), static_cast<int>(h), std::vector<std::uint8_t>(static_cast<std::size_t>(w) * h * 4)};
        if (format == Format::Masks) {
            for (std::size_t i = 0; i < static_cast<std::size_t>(w) * h; ++i) {
                std::uint32_t pixel = 0;
                const auto source = (y0 + i / w) * width + x0 + i % w;
                std::memcpy(&pixel, file.data() + offset + source * bytes, bytes);
                auto* out = image.pixels.data() + i * 4;
                const bool rgb = masks.r || masks.g || masks.b;
                out[0] = static_cast<std::uint8_t>(masks.r ? Channel(pixel, masks.r) : rgb ? 0 : 255);
                out[1] = masks.luminance ? out[0] : static_cast<std::uint8_t>(masks.g ? Channel(pixel, masks.g) : rgb ? 0 : 255);
                out[2] = masks.luminance ? out[0] : static_cast<std::uint8_t>(masks.b ? Channel(pixel, masks.b) : rgb ? 0 : 255);
                out[3] = static_cast<std::uint8_t>(masks.a ? Channel(pixel, masks.a) : 255);
            }
            return image;
        }
        std::uint8_t pixels[64];
        for (std::size_t by = y0 / 4; by < (y0 + h + 3) / 4; ++by)
            for (std::size_t bx = x0 / 4; bx < (x0 + w + 3) / 4; ++bx) {
                const auto* block = file.data() + offset + (by * blocksWide + bx) * blockBytes;
                switch (format) {
                    case Format::Bc1: Bc1(block, pixels, true); break;
                    case Format::Bc2:
                        Bc1(block + 8, pixels, false);
                        for (int i = 0; i < 16; ++i) pixels[i * 4 + 3] = static_cast<std::uint8_t>((block[i / 2] >> (4 * (i & 1)) & 15) * 17);
                        break;
                    case Format::Bc3:
                        Bc1(block + 8, pixels, false);
                        Bc4(block, pixels, 3);
                        break;
                    case Format::Bc4:
                        Bc4(block, pixels, 0);
                        for (int i = 0; i < 16; ++i) {
                            pixels[i * 4 + 1] = pixels[i * 4 + 2] = pixels[i * 4];
                            pixels[i * 4 + 3] = 255;
                        }
                        break;
                    case Format::Bc5:
                        Bc4(block, pixels, 0);
                        Bc4(block + 8, pixels, 1);
                        for (int i = 0; i < 16; ++i) {
                            pixels[i * 4 + 2] = 0;
                            pixels[i * 4 + 3] = 255;
                        }
                        break;
                    default: Bc7(block, pixels); break;
                }
                for (int y = 0; y < 4; ++y)
                    for (int x = 0; x < 4; ++x) {
                        const std::size_t px = bx * 4 + x, py = by * 4 + y;
                        if (px - x0 < w && py - y0 < h)
                            std::memcpy(image.pixels.data() + ((py - y0) * w + px - x0) * 4, pixels + (y * 4 + x) * 4, 4);
                    }
            }
        return image;
    }
}
