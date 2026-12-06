#pragma once
#include <cstddef>
#include <cstdint>

// Provider mods' API headers (Legends skills and minigames, Northern Fables and Imperial City progression) are copied
// into Fusion HUD. A mod only appends members and bumps `version`, so its API is usable when it is at least as new and
// as large as the copy; an older one is refused instead of being read past its end.
namespace fusionhud::providerapi {
constexpr bool Usable(std::uint32_t version, std::uint32_t size, std::uint32_t ourVersion, std::size_t ourSize)
{
    return version >= ourVersion && size >= ourSize;
}

// A DLL loaded without the API, or older than Fusion HUD's copy, logs a warning; an absent DLL is a mod not installed.
const void* Resolve(const char* dll, const char* getter, std::uint32_t version, std::size_t size);

template <class Api>
const Api* Resolve(const char* dll, const char* getter, std::uint32_t version)
{
    return static_cast<const Api*>(Resolve(dll, getter, version, sizeof(Api)));
}
}
