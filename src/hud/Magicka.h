#pragma once
#include "fusionhud/Hud.h"

#include <optional>
#include <string_view>

namespace RE {
    class PlayerCharacter;
}

namespace fusionhud::magicka {
    void Sample(RE::PlayerCharacter* player, std::string_view setting);
    std::optional<fusionui::screens::hud::Magicka> FrameBar(float delta);
    void Clear();
}
