#pragma once
#include "fusionhud/Hud.h"

#include <optional>
#include <string>
#include <string_view>

namespace RE {
    class PlayerCharacter;
}

namespace fusionhud::magicka {
    void Sample(RE::PlayerCharacter* player, std::string_view setting);
    std::optional<fusionui::screens::hud::Magicka> FrameBar(float delta);
    // "MP  60/120" for the Pip-Boy while a provider turns the bar on, whatever [Status] sMagickaBar shows on the HUD.
    std::optional<std::string> Readout(RE::PlayerCharacter* player);
    void Clear();
}
