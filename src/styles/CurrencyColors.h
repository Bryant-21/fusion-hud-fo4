#pragma once
#include "fusionui/GameIcons.h"

#include <imgui.h>

#include <atomic>
#include <optional>
#include <string_view>

namespace fusionui::styles::currency {
    // [Notifications] bCurrencyColors.
    inline std::atomic_bool g_ownColors{};

    // `logo` 0: the whole icon in `body`.
    struct OwnColors {
        ImU32 body, logo;
    };
    // Our currency icons are single masks, so a currency's colours are layered here, not in the art.
    // shortcut: a pack with full-colour art for a key still gets the disc under it; give OwnColors the pack's mask flag if one ships.
    inline std::optional<OwnColors> ColorsOf(std::string_view icon) {
        const auto at = icon.rfind("currency.");
        if (at == std::string_view::npos) return std::nullopt;
        auto name = icon.substr(at + 9);
        if (name.ends_with(".hud")) name.remove_suffix(4);
        if (name == "caps") return OwnColors{IM_COL32(196, 30, 36, 255), IM_COL32_WHITE};
        if (name == "perkcoin") return OwnColors{IM_COL32(230, 180, 60, 255), IM_COL32_WHITE};
        constexpr struct {
            std::string_view name;
            ImU32 ink;
        } kInks[]{
            {"scrip", IM_COL32(240, 170, 50, 255)},     {"bullion", IM_COL32(245, 203, 91, 255)}, {"atoms", IM_COL32(90, 200, 235, 255)},
            {"perkpack", IM_COL32(235, 195, 85, 255)},  {"stamps", IM_COL32(120, 170, 225, 255)}, {"supplies", IM_COL32(175, 195, 120, 255)},
            {"tadpole", IM_COL32(120, 205, 95, 255)},   {"badge", IM_COL32(225, 150, 60, 255)},   {"treasurynote", IM_COL32(150, 200, 125, 255)},
            {"credits", IM_COL32(235, 235, 235, 255)},
        };
        for (const auto& entry : kInks)
            if (entry.name == name) return OwnColors{entry.ink, 0};
        return std::nullopt;
    }
    // A logo'd icon is two layers: a disc under the mask, the mask over it. Outline art (the rim and logo drawn, the face
    // empty) gets a body-coloured disc just inside the rim and the mask in the logo colour; solid art (the face drawn, the
    // logo cut out of it, SolidDisc) gets a logo-coloured disc under the face and the mask in the body colour.
    struct Layers {
        ImU32 disc, mask;
        float radius;  // of the disc, a fraction of the icon's size; 0: no disc
    };
    // Each style's pack draws its own art for a key (fusionui/GameIcons.h); `pack` empty: the key's own art.
    inline std::string_view ArtOf(std::string_view icon, std::string_view pack) {
        for (const auto& game : fusionui::icons::GameIcons)
            if (game.key == icon)
                for (std::size_t i = 0; i < fusionui::icons::GamePacks.size(); ++i)
                    if (fusionui::icons::GamePacks[i] == pack) return game.art[i];
        return icon;
    }
    // Solid art: the disc's radius, inside the face so it shows only through the logo; 0: outline art. Skyrim's coins
    // are drawn smaller in their box.
    inline float SolidDisc(std::string_view art) {
        if (art == "fo4.pipboy.caps" || art == "currency.perkcoin" || art == "fo3.tales.coin") return 0.36F;
        if (art == "skyrim.tales.cap" || art == "skyrim.tales.coin") return 0.24F;
        return 0;
    }
    inline Layers LayersOf(const OwnColors& own, float solidDisc) {
        if (!own.logo) return {0, own.body, 0};
        return solidDisc > 0 ? Layers{own.logo, own.body, solidDisc} : Layers{own.body, own.logo, 0.47F};
    }
}
