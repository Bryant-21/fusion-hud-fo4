#pragma once
#include "hud/Pull.h"
#include "fusionui/Keybindings.h"
#include <RE/C/ControlMap.h>

namespace fusionhud::inspect {
    inline std::atomic_bool benchActive{}, benchAlternate{};
    inline pull::BenchMode benchView; // ExamineMenu UI thread

    inline uint32_t ActivateCode() {
        const auto* map = RE::ControlMap::GetSingleton();
        const auto code = map ? map->GetMappedKey("Activate", RE::INPUT_DEVICE::kKeyboard) : RE::ControlMap::kInvalid;
        return code && code != RE::ControlMap::kInvalid ? code : 'E';
    }
    inline std::string ActivateLabel() {
        return fusionui::keys::KeyName(fusionui::keys::FromVirtualKey(ActivateCode()));
    }
}
