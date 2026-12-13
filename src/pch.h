#pragma once

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <F4SE/F4SE.h>
#include <RE/Fallout.h>
#include "fusionframework/PapyrusCompat.h"
#include <REL/Relocation.h>
#include <spdlog/sinks/basic_file_sink.h>
#include <spdlog/spdlog.h>

#include <Windows.h>
#include <ShlObj.h>
#include <combaseapi.h>

// CommonLib gives RE::Actor no TYPE_ID, so it inherits ObjectReference's and the VM rejects natives whose scripts
// declare Actor ("does not match existing signature").
namespace RE::BSScript {
    template <>
    [[nodiscard]] constexpr std::uint32_t GetVMTypeID<Actor>() noexcept { return static_cast<std::uint32_t>(ENUM_TYPE_ID::kActor); }
}

namespace fusionhud {
    // write_vfunc publishes the slot before it returns the original, and the main thread keeps running input and menus
    // while hooks install at kGameDataReady, so the original is stored from the slot first (crash: null call under
    // BSInputEventQueue::StartInputProcessing). Every vtable hook in src/ goes through here.
    template <class Original, class Hook>
    void ArmAndWrite(REL::Relocation<std::uintptr_t> table, std::size_t slot, Original& original, Hook hook) {
        const auto previous = reinterpret_cast<const std::uintptr_t*>(table.address())[slot];
        if constexpr (std::is_pointer_v<Original>)
            original = reinterpret_cast<Original>(previous);
        else
            original = previous;
        table.write_vfunc(slot, hook);
    }
}
