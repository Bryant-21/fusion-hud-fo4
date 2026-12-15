#pragma once
#include "core/ItemLockRules.h"
#include "hud/HudCapture.h"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace F4SE { class SerializationInterface; }
namespace Scaleform::GFx { class Movie; class Value; }
namespace RE {
    class BGSInventoryItem;
    class ExamineMenu;
    class ExtraDataList;
    class TESBoundObject;
    class TESObjectREFR;
}

namespace fusionhud::itemlocks {
    // Record 'ILCK' version 1 in Fusion HUD's co-save ('FHUD'): Locks::Encode's words (core/ItemLockRules.h).
    inline constexpr std::uint32_t kRecord = 'ILCK';
    inline constexpr std::uint32_t kVersion = 1;

    bool Locked(const RE::TESBoundObject* object, const RE::ExtraDataList* extra);
    // Hooked and switched on ([ItemLists] bItemLocks). Off, nothing reads as locked and no lock hint shows.
    bool Installed();
    // The keyboard lock key from the Keybindings page: its virtual key (0 when unbound) and modifier bits (1 Shift, 2 Ctrl, 4 Alt).
    std::pair<int, int> LockKey();
    std::string LockKeyName();
    // Runs on the game's task queue.
    void ToggleStack(RE::TESObjectREFR& owner, RE::TESBoundObject* object, std::uint32_t stackIndex);
    struct Stack {
        RE::TESBoundObject* object{};
        const RE::ExtraDataList* extra{};
        std::uint32_t stackIndex{};
    };
    std::optional<Stack> ExamineStack(RE::ExamineMenu& menu);
    std::optional<Stack> PipboyStack();
    void Import(const std::uint32_t* triples, std::uint32_t count);
    void Install();
    void Save(const F4SE::SerializationInterface* serial);
    void Load(const F4SE::SerializationInterface* serial, std::uint32_t version, std::uint32_t length);
    void Revert();
}

namespace fusionhud::quickloot {
    void Install();
    void BeforeLoad();
    void TakeSelected(void* model);
    std::string SearchText();
    bool Searching();
    int Mode();
    // nullopt before the PopulateItemList hook runs.
    std::optional<std::vector<hudcapture::LootRow>> Rows();
}

namespace fusionhud::pipboylist {
    void Install();
    void BeforeLoad();
    void Bind(Scaleform::GFx::Movie& movie, Scaleform::GFx::Value& code);
    void Touch();
    bool SearchAvailable();
    bool HasQuery();
    // UI thread. Whether the list's columns take more than one page; NextColumns turns it (any thread).
    bool HasColumnPages();
    void NextColumns();
    // UI thread.
    void Search(bool pad);
    // Input thread: false when the INV page's list is not in front.
    bool Jump(bool toEnd);
}
