#pragma once
// FusionPapyrus' Fusion:NVSE, Fusion:JIP and Fusion:UI natives reach it through its "MenuXml" provider
// (fusionpapyrus/Providers.h).
#include <imgui.h>

#include <optional>
#include <string>
#include <string_view>

struct ID3D11Device;

namespace fusionhud::fnvui {
    // kGameDataReady: loads the UIO prefabs, registers the clients and the provider.
    void Install();
    // A script shows its own ComputersMenu tiles (Nova Arizona's bulletin board and video player): Fusion HUD's
    // terminal screen steps aside for the stock terminal, so the script's key handlers get the keys.
    bool TerminalShown();
    // What a converted mod set for an FNV string setting the barter menu shows (sInventoryCaps, sNotEnoughCaps,
    // sMerchantNoGold) since this barter opened; sInventoryCaps also follows the barter menu's caps label tile.
    std::optional<std::string> BarterText(std::string_view setting);
    // Render thread: a DDS under Textures\ (a converted plugin's ICON path) read through the game's archives and cached;
    // null when it is missing.
    ImTextureID Texture(ID3D11Device* d3d, const std::string& file);
}
