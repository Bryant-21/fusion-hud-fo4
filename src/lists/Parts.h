#pragma once
#include "core/ItemLockRules.h"

#include <cstdint>
#include <optional>
#include <string>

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
    bool Installed();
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
}

namespace fusionhud::pipboylist {
    void Install();
    void BeforeLoad();
    void Bind(Scaleform::GFx::Movie& movie, Scaleform::GFx::Value& code);
    void Touch();
    bool SearchAvailable();
    bool HasQuery();
    // UI thread.
    void Search(bool pad);
}
