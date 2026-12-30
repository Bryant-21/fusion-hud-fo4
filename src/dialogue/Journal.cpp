#include "pch.h"
#include "dialogue/Journal.h"
#include "dialogue/JournalView.h"
#include "fusionui/FusionUI.h"
#include "fusionui/fo4/MenuRefs.h"

#include <RE/B/BGSQuestInstanceText.h>

#include <chrono>
#include <mutex>

namespace fusionhud::dialogue::journal {
    namespace {
        constexpr std::uint32_t kVersion = 1;

        std::mutex g_mutex;
        Journal g_journal;
        std::uint64_t g_changes = 1;  // under g_mutex; bumped by every change, so the page copies only then

        RE::TESTopicInfo* Holder(RE::TESTopicInfo* info) {
            while (info && info->dataInfo) info = info->dataInfo;
            return info;
        }

        std::string NameOf(const RE::TESForm* form) {
            return form ? std::string(RE::TESFullName::GetFullName(*form)) : std::string{};
        }

        // The player's location, else their cell, else its worldspace: the first with a name.
        std::pair<std::uint32_t, std::string> Place() {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) return {};
            const RE::TESForm* places[]{player->GetCurrentLocation(), player->parentCell, player->GetWorldSpace()};
            for (const auto* place : places)
                if (auto name = NameOf(place); !name.empty()) return {place->formID, std::move(name)};
            return {};
        }

        std::uint32_t Today() {
            const auto* calendar = RE::Calendar::GetSingleton();
            if (!calendar || !calendar->gameYear || !calendar->gameMonth || !calendar->gameDay) return 0;
            // GameYear holds 287; the Pip-Boy counts it from 2000.
            const auto year = static_cast<std::uint32_t>(calendar->gameYear->GetValue()) + 2000;
            const auto month = static_cast<std::uint32_t>(calendar->gameMonth->GetValue()) + 1;
            const auto day = static_cast<std::uint32_t>(calendar->gameDay->GetValue());
            return year * 10000 + month * 100 + day;
        }

        // Drawn on the render thread from the copy Changed hands it, never from the game's forms.
        class Page final : public fusionui::Client {
        public:
            void Draw(const fusionui::FrameContext&) override {
                if (auto changed = Changed(seen_)) view_.Set(std::move(*changed));
                view_.Draw(!fusionui::fo4::menurefs::IsOpen<RE::MainMenu>());
            }

        private:
            std::uint64_t seen_{};
            View view_;
        };
        Page g_page;
    }

    std::string RawText(RE::TESTopicInfo* info) {
        info = Holder(info);
        std::string text;
        for (auto* response = info ? info->responses.head : nullptr; response; response = response->pNext)
            if (const char* line = response->GetResponseText(); line && *line) {
                if (!text.empty()) text += ' ';
                text += line;
            }
        return text;
    }

    std::string FullText(RE::TESTopicInfo* info) {
        auto text = RawText(info);
        const auto* quest = info && info->parentTopic ? info->parentTopic->ownerQuest : nullptr;
        if (!quest || text.find('<') == std::string::npos) return text;
        // <Global=...> and <Alias=...>, as the game fills them in the wheel's short line; it leaves other tags like <Lie> alone.
        RE::BSString resolved;
        resolved.Set(text.c_str(), 0);
        RE::BGSQuestInstanceText::ParseString(&resolved, quest, quest->currentInstanceID);
        return std::string(std::string_view(resolved));
    }

    void Add(RE::TESObjectREFR& speaker, RE::TESTopicInfo* info, bool player, RE::TESObjectREFR* partner) {
        info = Holder(info);
        const auto text = FullText(info);
        if (Trimmed(text).empty()) return;
        const char* name = speaker.GetDisplayFullName();
        const char* npc = partner ? partner->GetDisplayFullName() : nullptr;
        const auto [place, placeName] = Place();
        const Spoken spoken{.speaker = name ? name : "", .text = text, .player = player, .info = info ? info->formID : 0};
        std::lock_guard lock(g_mutex);
        if (g_journal.Add(spoken, {.npc = npc && *npc ? npc : spoken.speaker, .place = place, .placeName = placeName, .date = Today()})) ++g_changes;
    }

    void Begin() {
        std::lock_guard lock(g_mutex);
        g_journal.Begin();
    }

    Recent RecentLines() {
        std::lock_guard lock(g_mutex);
        return {g_journal.Recent(), g_journal.Added()};
    }

    std::optional<Journal> Changed(std::uint64_t& seen) {
        std::lock_guard lock(g_mutex);
        if (seen == g_changes) return std::nullopt;
        seen = g_changes;
        return g_journal;
    }

    void Save(const F4SE::SerializationInterface* serial) {
        std::vector<std::uint8_t> bytes;
        {
            std::lock_guard lock(g_mutex);
            bytes = Encode(g_journal);
        }
        if (!serial->OpenRecord(kRecord, kVersion) || !serial->WriteRecordData(bytes.data(), static_cast<std::uint32_t>(bytes.size())))
            spdlog::error("conversations: could not save the conversation journal");
    }

    void Load(const F4SE::SerializationInterface* serial, std::uint32_t version, std::uint32_t length) {
        // Far past any real record: a damaged length is refused before it allocates.
        const bool fits = version == kVersion && length <= 64u << 20;
        std::vector<std::uint8_t> bytes(fits ? length : 0);
        if (!fits || (length && serial->ReadRecordData(bytes.data(), length) != length)) {
            spdlog::error("conversations: invalid co-save record; this save's conversations start empty");
            return;
        }
        auto loaded = Decode(bytes);
        if (!loaded) {
            spdlog::error("conversations: corrupt co-save record; this save's conversations start empty");
            return;
        }
        const auto start = std::chrono::steady_clock::now();
        const auto saved = loaded->LineCount();
        // A line whose plugin is gone, or whose INFO no longer says anything, is left out.
        loaded->Resolve(
            [&](Line& line) {
                if (Runtime(line.info)) return !line.text.empty();
                const auto current = serial->ResolveFormID(line.info);
                if (!current) return false;
                line.info = *current;
                line.text = Trimmed(FullText(RE::TESForm::GetFormByID<RE::TESTopicInfo>(*current)));
                return !line.text.empty();
            },
            [&](Conversation& conversation) {
                const auto current = conversation.place ? serial->ResolveFormID(conversation.place) : std::nullopt;
                const auto* form = current ? RE::TESForm::GetFormByID(*current) : nullptr;
                conversation.place = form ? *current : 0;
                conversation.placeName = NameOf(form);
            });
        const auto took = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        spdlog::info("conversations: loaded {} of {} lines in {} conversations ({} bytes, {:.1f} ms)", loaded->LineCount(), saved,
                     loaded->Conversations().size(), length, took);
        std::lock_guard lock(g_mutex);
        g_journal = std::move(*loaded);
        ++g_changes;
    }

    void Revert() {
        std::lock_guard lock(g_mutex);
        g_journal.Clear();
        ++g_changes;
    }

    void RegisterPage() {
        fusionui::Register(g_page, {.name = "FusionHUDConversations", .settings = true, .settingsLabel = "Conversations",
                                    .settingsIcon = "\xEF\x82\x86" /* f086 comments */, .settingsCategory = "Fusion"});
    }
}
