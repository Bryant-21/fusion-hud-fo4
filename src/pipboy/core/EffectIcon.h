#pragma once
#include <array>
#include <cstdint>
#include <span>

namespace fusionhud::pipboy::core {

inline constexpr std::uint8_t kSpelFormType = 0x19;  // RE::ENUM_FORM_ID::kSPEL

inline constexpr std::size_t kGetItemIconIDSignatureLength = 0x27;

// Wildcarded everywhere except the offsets verified against the OG and AE 1.11.221/240 bytes; keeps the MinHook entry detour from
// patching an unverified runtime blind.
inline bool MatchesGetItemIconIDEntry(std::span<const std::uint8_t> a_bytes)
{
    if (a_bytes.size() < kGetItemIconIDSignatureLength) return false;
    constexpr std::array<std::uint8_t, 5> kPrologue{ 0x48, 0x89, 0x5C, 0x24, 0x10 };
    constexpr std::array<std::uint8_t, 4> kCompareUnknown{ 0x3B, 0x00, 0x00, 0x00 };
    constexpr std::array<std::uint8_t, 3> kTestForm{ 0x48, 0x85, 0xC9 };
    constexpr std::array<std::uint8_t, 3> kMovzxFlags{ 0x44, 0x0F, 0xB6 };
    constexpr std::array<std::uint8_t, 3> kRangeCheck{ 0x83, 0xF8, 0x27 };
    auto matchesAt = [&](std::size_t a_offset, const auto& a_pattern) {
        for (std::size_t i = 0; i < a_pattern.size(); ++i) {
            if (a_bytes[a_offset + i] != a_pattern[i]) return false;
        }
        return true;
    };
    return matchesAt(0x00, kPrologue) && matchesAt(0x0E, kCompareUnknown) && matchesAt(0x12, kTestForm) &&
           matchesAt(0x1B, kMovzxFlags) && a_bytes[0x1F] == 0x1A && matchesAt(0x24, kRangeCheck);
}
}
