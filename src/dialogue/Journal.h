#pragma once
#include "dialogue/core/JournalRules.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace F4SE { class SerializationInterface; }
namespace RE {
    class TESObjectREFR;
    class TESTopicInfo;
}

// The playthrough's conversations, in Fusion HUD's co-save ('CONV'); any thread.
namespace fusionhud::dialogue::journal {
    inline constexpr std::uint32_t kRecord = 'CONV';

    // An info's spoken text: its responses, or those of the info holding its lines.
    std::string RawText(RE::TESTopicInfo* info);
    // The same with its <Global=...> and <Alias=...> tags filled in.
    std::string FullText(RE::TESTopicInfo* info);

    // A line said by `speaker` (the player or `partner`, whom the player talks to).
    void Add(RE::TESObjectREFR& speaker, RE::TESTopicInfo* info, bool player, RE::TESObjectREFR* partner);
    // The dialogue menu opened: the next line starts a new conversation.
    void Begin();

    struct Recent {
        std::vector<history::Entry> entries;
        std::size_t added{};
    };
    Recent RecentLines();
    // A copy of the journal when it changed since `seen`, which it then updates.
    std::optional<Journal> Changed(std::uint64_t& seen);

    void Save(const F4SE::SerializationInterface* serial);
    void Load(const F4SE::SerializationInterface* serial, std::uint32_t version, std::uint32_t length);
    void Revert();

    // The Conversations page in Fusion Settings (its body: JournalView.h).
    void RegisterPage();
}
