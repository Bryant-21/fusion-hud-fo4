#include "pch.h"
#include "hud/ProviderApi.h"

namespace fusionhud::providerapi {
const void* Resolve(const char* dll, const char* getter, std::uint32_t version, std::size_t size)
{
    const auto module = ::GetModuleHandleA(dll);
    if (!module) return nullptr;
    using Get = const void* (*)();
    const auto get = reinterpret_cast<Get>(::GetProcAddress(module, getter));
    const auto* api = static_cast<const std::uint32_t*>(get ? get() : nullptr);
    if (!api) {
        spdlog::warn("{} is loaded but {} gives no API: its Fusion HUD screens stay off", dll, getter);
        return nullptr;
    }
    if (!Usable(api[1], api[0], version, size)) {
        spdlog::warn("{}: API version {} ({} bytes) is older than Fusion HUD's (version {}, {} bytes): its Fusion HUD screens "
                     "stay off until the mod is updated", dll, api[1], api[0], version, size);
        return nullptr;
    }
    return api;
}
}
