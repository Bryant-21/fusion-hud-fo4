#include "core/Lzma.h"

#include <algorithm>
#include <array>

namespace fusionhud::lzma {
    namespace {
        using Prob = std::uint16_t;
        constexpr Prob kInitial = 1024;

        class Range {
        public:
            explicit Range(std::span<const std::uint8_t> data) : data_(data) {
                ok_ = Next() == 0;
                for (int i = 0; i < 4; ++i) code_ = code_ << 8 | Next();
            }
            bool Ok() const { return ok_; }
            int Bit(Prob& prob) {
                const std::uint32_t bound = (range_ >> 11) * prob;
                int bit;
                if (code_ < bound) {
                    range_ = bound;
                    prob = static_cast<Prob>(prob + ((2048 - prob) >> 5));
                    bit = 0;
                } else {
                    code_ -= bound;
                    range_ -= bound;
                    prob = static_cast<Prob>(prob - (prob >> 5));
                    bit = 1;
                }
                Normalize();
                return bit;
            }
            std::uint32_t Direct(int bits) {
                std::uint32_t value = 0;
                for (int i = 0; i < bits; ++i) {
                    range_ >>= 1;
                    const std::uint32_t bit = code_ >= range_ ? 1 : 0;
                    if (bit) code_ -= range_;
                    value = value << 1 | bit;
                    Normalize();
                }
                return value;
            }
            std::uint32_t Tree(Prob* probs, int bits) {
                std::uint32_t m = 1;
                for (int i = 0; i < bits; ++i) m = m << 1 | Bit(probs[m]);
                return m - (1u << bits);
            }
            std::uint32_t Reverse(Prob* probs, int bits) {
                std::uint32_t m = 1, value = 0;
                for (int i = 0; i < bits; ++i) {
                    const auto bit = static_cast<std::uint32_t>(Bit(probs[m]));
                    m = m << 1 | bit;
                    value |= bit << i;
                }
                return value;
            }

        private:
            std::uint8_t Next() {
                if (pos_ < data_.size()) return data_[pos_++];
                ok_ = false;
                return 0;
            }
            void Normalize() {
                if (range_ < (1u << 24)) {
                    range_ <<= 8;
                    code_ = code_ << 8 | Next();
                }
            }
            std::span<const std::uint8_t> data_;
            std::size_t pos_ = 0;
            std::uint32_t range_ = 0xFFFFFFFF, code_ = 0;
            bool ok_ = true;
        };

        struct Length {
            Prob choice = kInitial, choice2 = kInitial;
            std::array<std::array<Prob, 8>, 16> low, mid;
            std::array<Prob, 256> high;
            Length() {
                for (auto& probs : low) probs.fill(kInitial);
                for (auto& probs : mid) probs.fill(kInitial);
                high.fill(kInitial);
            }
            std::uint32_t Decode(Range& range, std::uint32_t posState) {
                if (!range.Bit(choice)) return range.Tree(low[posState].data(), 3);
                if (!range.Bit(choice2)) return 8 + range.Tree(mid[posState].data(), 3);
                return 16 + range.Tree(high.data(), 8);
            }
        };
    }

    std::optional<std::vector<std::uint8_t>> Decode(std::span<const std::uint8_t> props, std::span<const std::uint8_t> data, std::size_t size) {
        if (props.size() < 5 || props[0] >= 9 * 5 * 5) return std::nullopt;
        const int lc = props[0] % 9, lp = props[0] / 9 % 5, pb = props[0] / 45;
        std::vector<Prob> literals(static_cast<std::size_t>(0x300) << (lc + lp), kInitial);
        std::array<Prob, 192> isMatch, isRep0Long;
        std::array<Prob, 12> isRep, isRepG0, isRepG1, isRepG2;
        std::array<std::array<Prob, 64>, 4> slots;
        std::array<Prob, 115> special;
        std::array<Prob, 16> align;
        for (auto* probs : {isMatch.data(), isRep0Long.data()}) std::fill_n(probs, 192, kInitial);
        for (auto* probs : {isRep.data(), isRepG0.data(), isRepG1.data(), isRepG2.data()}) std::fill_n(probs, 12, kInitial);
        for (auto& probs : slots) probs.fill(kInitial);
        special.fill(kInitial);
        align.fill(kInitial);
        Length lengths, repLengths;
        Range range(data);
        std::vector<std::uint8_t> out;
        out.reserve(size);
        std::uint32_t rep0 = 0, rep1 = 0, rep2 = 0, rep3 = 0, state = 0;
        while (range.Ok() && out.size() < size) {
            const auto pos = static_cast<std::uint32_t>(out.size());
            const std::uint32_t posState = pos & ((1u << pb) - 1);
            if (!range.Bit(isMatch[(state << 4) + posState])) {
                const std::uint32_t previous = pos ? out.back() : 0;
                Prob* probs = &literals[0x300 * (((pos & ((1u << lp) - 1)) << lc) + (previous >> (8 - lc)))];
                std::uint32_t symbol = 1;
                if (state >= 7) {
                    if (rep0 >= pos) return std::nullopt;
                    std::uint32_t match = out[pos - rep0 - 1];
                    while (symbol < 0x100) {
                        const std::uint32_t matchBit = match >> 7 & 1;
                        match <<= 1;
                        const auto bit = static_cast<std::uint32_t>(range.Bit(probs[((1 + matchBit) << 8) + symbol]));
                        symbol = symbol << 1 | bit;
                        if (matchBit != bit) break;
                    }
                }
                while (symbol < 0x100) symbol = symbol << 1 | static_cast<std::uint32_t>(range.Bit(probs[symbol]));
                out.push_back(static_cast<std::uint8_t>(symbol));
                state = state < 4 ? 0 : state < 10 ? state - 3 : state - 6;
                continue;
            }
            std::uint32_t length;
            if (range.Bit(isRep[state])) {
                if (!pos) return std::nullopt;
                if (!range.Bit(isRepG0[state])) {
                    if (!range.Bit(isRep0Long[(state << 4) + posState])) {
                        if (rep0 >= pos) return std::nullopt;
                        state = state < 7 ? 9 : 11;
                        out.push_back(out[pos - rep0 - 1]);
                        continue;
                    }
                } else {
                    std::uint32_t distance;
                    if (!range.Bit(isRepG1[state])) {
                        distance = rep1;
                    } else {
                        if (!range.Bit(isRepG2[state])) {
                            distance = rep2;
                        } else {
                            distance = rep3;
                            rep3 = rep2;
                        }
                        rep2 = rep1;
                    }
                    rep1 = rep0;
                    rep0 = distance;
                }
                length = repLengths.Decode(range, posState);
                state = state < 7 ? 8 : 11;
            } else {
                rep3 = rep2;
                rep2 = rep1;
                rep1 = rep0;
                length = lengths.Decode(range, posState);
                state = state < 7 ? 7 : 10;
                const std::uint32_t slot = range.Tree(slots[std::min<std::uint32_t>(length, 3)].data(), 6);
                if (slot < 4) {
                    rep0 = slot;
                } else {
                    const int bits = static_cast<int>(slot >> 1) - 1;
                    rep0 = (2 | (slot & 1)) << bits;
                    if (slot < 14) {
                        rep0 += range.Reverse(special.data() + rep0 - slot, bits);
                    } else {
                        rep0 += range.Direct(bits - 4) << 4;
                        rep0 += range.Reverse(align.data(), 4);
                    }
                    if (rep0 == 0xFFFFFFFF) break;  // the end marker
                }
            }
            length += 2;
            if (rep0 >= pos || out.size() + length > size) return std::nullopt;
            for (std::uint32_t i = 0; i < length; ++i) out.push_back(out[out.size() - rep0 - 1]);
        }
        if (!range.Ok() || out.size() != size) return std::nullopt;
        return out;
    }
}
