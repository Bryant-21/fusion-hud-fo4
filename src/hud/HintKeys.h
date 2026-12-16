#pragma once
#include "core/HintKeys.h"
#include <bitset>

namespace fusionhud::hintkeys {
    class MenuLetters {
    public:
        using Keys = std::bitset<128>;
        static bool Allowed();
        bool Event(std::uint32_t key);
        Keys Sample(Keys assigned);
    private:
        Keys tracked_, held_, pending_;
    };

    // The keyboard keys the open menus read through the control map.
    std::vector<std::uint32_t> MenuKeys();
    bool Typing();
    // FO4's menus accept with the player's keyboard Activate key (and Enter): Fusion's menus and their hints follow it.
    void InstallAcceptKey();
    // UI thread. Once per hint and key, for the player to pass on to the mod's author.
    void LogClash(const std::string& mod, const std::string& id, std::string_view key, std::string_view winner);
}
