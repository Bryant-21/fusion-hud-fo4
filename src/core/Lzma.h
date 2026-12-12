#pragma once
// The original LZMA format, as ZWS Flash files store it.

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace fusionhud::lzma {
    // `props` is the stream's 5-byte header (lc/lp/pb, dictionary size); nullopt when damaged or short of `size`.
    std::optional<std::vector<std::uint8_t>> Decode(std::span<const std::uint8_t> props, std::span<const std::uint8_t> data, std::size_t size);
}
