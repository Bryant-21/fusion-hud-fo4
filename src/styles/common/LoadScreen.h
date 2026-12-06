#pragma once
#include "loading/core/LoadRules.h"

#include <imgui.h>

#include <string>

namespace fusionhud::loadscreen {
    using loading::Look;

    struct View {
        Look look = Look::Full;
        std::string tip;
        std::string slide;  // FO4's data slide line ("$VDSGPrepend" + the slide number), drawn by FO4 and FO3 / New Vegas
        loading::Level level;
        float progress = 0;
        std::string playerName;
        float seconds = 0;
        float tipSeconds = 99;
        ImTextureID backdrop{};
        float backdropWidth = 0, backdropHeight = 0;
    };

    void Draw(const View& view);
}
