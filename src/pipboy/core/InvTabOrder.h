#pragma once
#include <array>
#include <cstdint>
#include <vector>

namespace fusionhud::pipboy::core {
inline constexpr std::uint32_t kOnNewTabFunctionID = 4;              // PipboyMenu::Call switch value for onNewTab
inline constexpr std::uint32_t kItemPage = 1;
inline constexpr std::uint32_t kVanillaMiscTab = 3;
inline constexpr std::uint32_t kVanillaInvTabCount = 7;
inline constexpr std::uint32_t kMinLayoutRows = kVanillaInvTabCount;
inline constexpr std::uint32_t kMaxLayoutRows = 16;
// sel[]/sort[] size and registerInvLayout's id bound.
inline constexpr std::uint32_t kMaxTabId = 32;
inline constexpr std::uint32_t kForeignId = 0xFFFFFFFFu;

enum class Direction { Left, Right };

struct InvLayout {
    std::vector<std::uint32_t> ids;
    std::vector<std::uint32_t> engineTabs;
    std::size_t Size() const { return ids.size(); }
};

inline bool ValidateLayout(const InvLayout& layout)
{
    const auto n = layout.ids.size();
    if (layout.engineTabs.size() != n) return false;
    if (n < kMinLayoutRows || n > kMaxLayoutRows) return false;
    bool vanillaSeen[kVanillaInvTabCount] = {};
    for (std::size_t d = 0; d < n; ++d) {
        const auto id = layout.ids[d];
        const auto e = layout.engineTabs[d];
        if (e >= kVanillaInvTabCount) return false;
        if (id >= kMaxTabId) return false;
        for (std::size_t j = 0; j < d; ++j)
            if (layout.ids[j] == id) return false;  // duplicate id
        if (id < kVanillaInvTabCount) {
            if (e != id) return false;  // a vanilla row's engine tab must equal its own id
            vanillaSeen[id] = true;
        }
    }
    for (bool seen : vanillaSeen)
        if (!seen) return false;  // every vanilla id 0..6 must appear exactly once
    return true;
}

inline std::uint32_t EngineTabFor(const InvLayout* layout, std::uint32_t d)
{
    if (layout) return d < layout->Size() ? layout->engineTabs[d] : kVanillaMiscTab;
    return d < kVanillaInvTabCount ? d : kVanillaMiscTab;
}

// `d` is kept alongside `id` because DisplayFor's foreign-reconcile branch needs it back.
struct TabRef {
    std::uint32_t id{kForeignId};
    std::uint32_t d{};
    bool IsForeign() const { return id == kForeignId; }
};

inline TabRef TabRefFor(const InvLayout* layout, std::uint32_t d)
{
    if (layout) return d < layout->Size() ? TabRef{layout->ids[d], d} : TabRef{kForeignId, d};
    return d < kVanillaInvTabCount ? TabRef{d, d} : TabRef{kForeignId, d};
}

// Reconciles a live engine tab back to a display index (every engine-only change: open, page switch, kShow, a load).
inline std::uint32_t DisplayFor(const InvLayout* layout, const TabRef& current, std::uint32_t engineTab)
{
    if (!layout) return engineTab == kVanillaMiscTab ? current.d : engineTab;
    if (!current.IsForeign())
        for (std::size_t d = 0; d < layout->Size(); ++d)
            if (layout->ids[d] == current.id && layout->engineTabs[d] == engineTab)
                return static_cast<std::uint32_t>(d);
    if (engineTab == kVanillaMiscTab && current.IsForeign() && current.d >= layout->Size())
        return current.d;
    for (std::size_t d = 0; d < layout->Size(); ++d)
        if (layout->ids[d] == engineTab) return static_cast<std::uint32_t>(d);
    return engineTab;  // unreachable for a validated layout: the canonical row always exists
}

inline Direction DirectionOf(std::uint32_t previousD, std::uint32_t newD)
{
    return newD > previousD ? Direction::Right : Direction::Left;
}

// Per-id selection/sort, keyed by tab id rather than engine tab, so ARMOR and APPAREL (which share E=1) remember
// independently. Only written by ClaimSlot's eviction and read back on claim; `sel` starts at -1 and BeforeLoad clears
// it back to -1 (mirrors ClearStoredSelections); `sort` starts at 0 like the engine's own table and is never cleared.
struct TabMemory {
    std::array<std::int32_t, kMaxTabId> sel;
    std::array<std::uint32_t, kMaxTabId> sort{};
    TabMemory() { sel.fill(-1); }
    void ClearSelections() { sel.fill(-1); }
};

// One tab id per engine slot (E < 7): whichever id currently owns the engine's live
// s_StoredSelections[E]/s_SortModePerTab[E] entries. Identity at construction (slot E starts out belonging to vanilla
// tab E) and after detail::ResetForTests; BeforeLoad leaves it alone.
struct TabOwners {
    std::array<std::uint32_t, kVanillaInvTabCount> id;
    TabOwners() { for (std::uint32_t e = 0; e < kVanillaInvTabCount; ++e) id[e] = e; }
    std::uint32_t& operator[](std::uint32_t e) { return id[e]; }
    std::uint32_t operator[](std::uint32_t e) const { return id[e]; }
};

// A slot `n` already owns is left untouched, with any adjustment the engine made meanwhile, as vanilla does.
// Otherwise the outgoing owner's live values go to `memory` before `n`'s remembered ones are written.
inline void ClaimSlot(TabMemory& memory, TabOwners& owners, std::uint32_t e, std::uint32_t n,
                       std::int32_t* storedSelection, std::uint32_t* sortMode)
{
    if (owners[e] == n) return;
    memory.sel[owners[e]] = *storedSelection;
    memory.sort[owners[e]] = *sortMode;
    *storedSelection = memory.sel[n];
    *sortMode = memory.sort[n];
    owners[e] = n;
}
}
