#pragma once
// Evidence: docs/re/workshop-lock.md.

#include "hud/UiText.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>

namespace fusionhud::workshop::modify {
inline constexpr int kNoLock = -1;

inline constexpr std::array<int, 5> kLockLevels{kNoLock, 0, 1, 2, 3};

inline std::string LockStateText(bool locked, int level, bool keyed, std::string_view levelName, std::string_view unlocked)
{
    if (!locked) return std::string(unlocked);
    if (keyed || level == 4) return fusionhud::i18n::Text("$FusionHUD_LockedKey", "Locked: requires a key");
    return levelName.empty() ? fusionhud::i18n::Text("$FusionHUD_Locked", "Locked")
                             : std::vformat(fusionhud::i18n::Text("$FusionHUD_LockedLevel", "Locked: {}"), std::make_format_args(levelName));
}

// What the engine reports about a Lock target. Load and automatic doors ignore locks, and a door without an
// open animation never closes to lock again.
struct LockFacts {
    bool container{}, door{}, teleport{}, automatic{};
    bool openable{true};
    bool workbench{}, sharedStorage{}, foreignLock{};
};

inline std::string LockRefusal(const LockFacts& facts)
{
    if (!facts.container && !facts.door) return fusionhud::i18n::Text("$FusionHUD_CantBeLocked", "can't be locked");
    if (facts.door && (facts.teleport || facts.automatic || !facts.openable)) return fusionhud::i18n::Text("$FusionHUD_CantBeLocked", "can't be locked");
    if (facts.workbench) return fusionhud::i18n::Text("$FusionHUD_TheWorkbench", "the workbench");
    if (facts.sharedStorage) return fusionhud::i18n::Text("$FusionHUD_SharedStorage", "shared storage");
    if (facts.foreignLock) return fusionhud::i18n::Text("$FusionHUD_AlreadyHasLock", "already has a lock");
    return {};
}

// Fusion HUD installs keyless, unleveled Novice to Master locks; any other lock belongs to someone else.
inline bool IsWorkshopLock(int level, bool leveled, bool keyed)
{
    return !leveled && !keyed && level >= 0 && level <= 3;
}

// The current level counts as unbuildable; Remove has the "no lock" level, so it needs a lock.
inline bool LockOptionApplies(std::size_t option, int current)
{
    return option < kLockLevels.size() && kLockLevels[option] != current;
}

inline std::size_t InitialLockOption(int current)
{
    for (std::size_t i = 0; i < kLockLevels.size(); ++i)
        if (current != kNoLock && kLockLevels[i] == current) return i;
    return 1;
}

enum class LockAccess { Stock, Owner, Refuse };

inline LockAccess OwnerLockAccess(bool workshopLock, bool locked, bool player)
{
    if (!workshopLock || !locked) return LockAccess::Stock;
    return player ? LockAccess::Owner : LockAccess::Refuse;
}

// BGSOpenCloseForm::OPEN_STATE kClosed and kClosing.
inline bool DoorShut(int openState) { return openState == 3 || openState == 4; }
}
