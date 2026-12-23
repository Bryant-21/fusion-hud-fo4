#pragma once
#include "core/ListRules.h"
#include "dialogue/core/HistoryRules.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Every conversation of the playthrough, for the Conversations page and the dialogue history panel. The co-save keeps
// each line's INFO and reads its text again on load, so a long playthrough stays small.
namespace fusionhud::dialogue::journal {
    struct Line {
        std::uint32_t info{};     // the INFO holding the text; 0 or a runtime ID saves `text` instead
        std::uint32_t speaker{};  // into Journal::Names
        bool player{};
        std::string text;
        friend bool operator==(const Line&, const Line&) = default;
    };

    struct Conversation {
        std::uint32_t npc{};    // into Journal::Names
        std::uint32_t place{};  // a location, cell or worldspace; 0: none
        std::string placeName;  // read from `place` again on load
        std::uint32_t date{};   // the game's YYYYMMDD; 0: unknown
        std::vector<Line> lines;
        friend bool operator==(const Conversation&, const Conversation&) = default;
    };

    inline constexpr bool Runtime(std::uint32_t formID) { return formID == 0 || formID >> 24 == 0xFF; }

    inline std::string_view Trimmed(std::string_view text) {
        const auto first = text.find_first_not_of(" \t\r\n");
        if (first == std::string_view::npos) return {};
        return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
    }

    // As the Pip-Boy writes it: 10.23.2287.
    inline std::string DateText(std::uint32_t date) {
        if (!date) return {};
        const auto two = [](std::uint32_t value) { return std::string(1, static_cast<char>('0' + value / 10 % 10)) + static_cast<char>('0' + value % 10); };
        return two(date / 100 % 100) + '.' + two(date % 100) + '.' + std::to_string(date / 10000);
    }

    struct Spoken {
        std::string_view speaker, text;
        bool player{};
        std::uint32_t info{};
    };
    struct Where {
        std::string_view npc;  // the one the player talks to
        std::uint32_t place{};
        std::string_view placeName;
        std::uint32_t date{};
    };

    class Journal {
    public:
        // The next line starts a new conversation.
        void Begin() { open_ = false; }

        // Blank text is skipped, and so is the line just logged: the engine sends a shared response's begin twice (for
        // the info and for the info holding its lines). `where` starts a conversation when none is open.
        bool Add(const Spoken& spoken, const Where& where) {
            const auto text = Trimmed(spoken.text);
            if (text.empty()) return false;
            const auto speaker = Name(spoken.speaker);
            if (open_ && !conversations_.empty()) {
                const auto& lines = conversations_.back().lines;
                if (!lines.empty() && lines.back().text == text && lines.back().speaker == speaker) return false;
            } else {
                conversations_.push_back({.npc = Name(where.npc), .place = where.place, .placeName = std::string(where.placeName), .date = where.date});
                open_ = true;
            }
            conversations_.back().lines.push_back({.info = spoken.info, .speaker = speaker, .player = spoken.player, .text = std::string(text)});
            ++lines_;
            return true;
        }

        std::uint32_t Name(std::string_view name) {
            const auto found = std::ranges::find_if(names_, [&](const std::string& each) { return each == name; });
            if (found != names_.end()) return static_cast<std::uint32_t>(found - names_.begin());
            names_.emplace_back(name);
            return static_cast<std::uint32_t>(names_.size() - 1);
        }
        std::string_view NameOf(std::uint32_t index) const { return index < names_.size() ? std::string_view(names_[index]) : std::string_view{}; }

        const std::vector<std::string>& Names() const { return names_; }
        const std::vector<Conversation>& Conversations() const { return conversations_; }
        std::size_t LineCount() const { return lines_; }

        // The dialogue panel's lines: the newest `cap` entries, oldest first, a divider between conversations, never a
        // divider first.
        std::vector<history::Entry> Recent(std::size_t cap = history::kCap) const {
            std::vector<history::Entry> newestFirst;
            for (auto conversation = conversations_.rbegin(); conversation != conversations_.rend() && newestFirst.size() < cap; ++conversation) {
                if (!newestFirst.empty()) newestFirst.push_back({});
                for (auto line = conversation->lines.rbegin(); line != conversation->lines.rend() && newestFirst.size() < cap; ++line)
                    newestFirst.push_back({std::string(NameOf(line->speaker)), line->text, line->player});
            }
            while (!newestFirst.empty() && newestFirst.back().Divider()) newestFirst.pop_back();
            std::ranges::reverse(newestFirst);
            return newestFirst;
        }
        // Entries Recent has ever gained, dividers too: what history::Scroll counts.
        std::size_t Added() const { return lines_ + (conversations_.empty() ? 0 : conversations_.size() - 1); }

        void Clear() { Restore({}, {}); }

        // A decoded record, open to no more lines.
        void Restore(std::vector<std::string> names, std::vector<Conversation> conversations) {
            names_ = std::move(names);
            conversations_ = std::move(conversations);
            lines_ = 0;
            for (const auto& conversation : conversations_) lines_ += conversation.lines.size();
            open_ = false;
        }

        // For a loaded record: `line(Line&)` fills a line's text (and may renumber its INFO), false drops it;
        // `place(Conversation&)` names its place. Conversations left without lines go.
        template <class LineFn, class PlaceFn>
        void Resolve(LineFn&& line, PlaceFn&& place) {
            lines_ = 0;
            std::erase_if(conversations_, [&](Conversation& conversation) {
                place(conversation);
                std::erase_if(conversation.lines, [&](Line& each) { return !line(each); });
                lines_ += conversation.lines.size();
                return conversation.lines.empty();
            });
            open_ = false;
        }

    private:
        std::vector<std::string> names_;
        std::vector<Conversation> conversations_;
        std::size_t lines_{};
        bool open_{};
    };

    // Someone the player talked to, and the conversations with them that match the search, newest first.
    struct Contact {
        std::uint32_t name{};
        std::vector<std::size_t> conversations;  // into Journal::Conversations
        friend bool operator==(const Contact&, const Contact&) = default;
    };

    // The one talked to most recently first. A name that matches brings all its conversations; otherwise only those
    // whose place or a line matches.
    inline std::vector<Contact> Contacts(const Journal& journal, std::string_view query) {
        std::vector<Contact> contacts;
        const auto& conversations = journal.Conversations();
        const bool all = Trimmed(query).empty();
        for (std::size_t i = conversations.size(); i-- > 0;) {
            const auto& conversation = conversations[i];
            const bool shown = all || lists::Matches(journal.NameOf(conversation.npc), query) || lists::Matches(conversation.placeName, query) ||
                               std::ranges::any_of(conversation.lines, [&](const Line& line) { return lists::Matches(line.text, query); });
            if (!shown) continue;
            auto contact = std::ranges::find(contacts, conversation.npc, &Contact::name);
            if (contact == contacts.end()) {
                contacts.push_back({.name = conversation.npc});
                contact = contacts.end() - 1;
            }
            contact->conversations.push_back(i);
        }
        return contacts;
    }

    // The co-save record, little-endian: the names (count, then each as length and UTF-8), then the conversations
    // (count; each: npc name, place form ID, date, line count; each line: speaker name << 2 | player << 1 | has text,
    // then its INFO form ID and, with text, the text). Counts, names and lengths are LEB128.
    namespace codec {
        inline void Varint(std::vector<std::uint8_t>& out, std::uint64_t value) {
            do {
                out.push_back(static_cast<std::uint8_t>((value & 0x7F) | (value > 0x7F ? 0x80 : 0)));
                value >>= 7;
            } while (value);
        }
        inline void U32(std::vector<std::uint8_t>& out, std::uint32_t value) {
            for (int shift = 0; shift < 32; shift += 8) out.push_back(static_cast<std::uint8_t>(value >> shift));
        }
        inline void Text(std::vector<std::uint8_t>& out, std::string_view text) {
            Varint(out, text.size());
            out.insert(out.end(), text.begin(), text.end());
        }

        struct Reader {
            std::span<const std::uint8_t> bytes;
            std::size_t at{};
            bool ok = true;

            std::size_t Left() const { return bytes.size() - at; }
            std::uint64_t Varint() {
                std::uint64_t value{};
                for (int shift = 0; ok; shift += 7) {
                    if (at >= bytes.size() || shift > 63) return ok = false, 0;
                    const auto byte = bytes[at++];
                    value |= static_cast<std::uint64_t>(byte & 0x7F) << shift;
                    if (!(byte & 0x80)) return value;
                }
                return 0;
            }
            std::uint32_t U32() {
                if (Left() < 4) return ok = false, 0;
                std::uint32_t value{};
                for (int shift = 0; shift < 32; shift += 8) value |= static_cast<std::uint32_t>(bytes[at++]) << shift;
                return value;
            }
            // A count of items at least `least` bytes each, refused past what is left: a damaged record never allocates
            // or loops for billions.
            std::size_t Count(std::size_t least) {
                const auto count = Varint();
                if (count > Left() / least) ok = false;
                return ok ? static_cast<std::size_t>(count) : 0;
            }
            std::string Text() {
                const auto size = Count(1);
                if (!ok) return {};
                std::string text(reinterpret_cast<const char*>(bytes.data() + at), size);
                at += size;
                return text;
            }
        };
    }

    inline std::vector<std::uint8_t> Encode(const Journal& journal) {
        std::vector<std::uint8_t> out;
        out.reserve(64 + journal.LineCount() * 6);
        codec::Varint(out, journal.Names().size());
        for (const auto& name : journal.Names()) codec::Text(out, name);
        codec::Varint(out, journal.Conversations().size());
        for (const auto& conversation : journal.Conversations()) {
            codec::Varint(out, conversation.npc);
            codec::U32(out, conversation.place);
            codec::U32(out, conversation.date);
            codec::Varint(out, conversation.lines.size());
            for (const auto& line : conversation.lines) {
                const bool text = Runtime(line.info);
                codec::Varint(out, std::uint64_t{line.speaker} << 2 | (line.player ? 2u : 0u) | (text ? 1u : 0u));
                codec::U32(out, line.info);
                if (text) codec::Text(out, line.text);
            }
        }
        return out;
    }

    // Lines saved by INFO come back without text: Journal::Resolve fills them. Anything malformed: nullopt.
    inline std::optional<Journal> Decode(std::span<const std::uint8_t> bytes) {
        codec::Reader in{bytes};
        std::vector<std::string> names(in.Count(1));
        for (auto& name : names) name = in.Text();
        constexpr std::size_t kConversationBytes = 1 + 4 + 4 + 1, kLineBytes = 1 + 4;
        std::vector<Conversation> conversations(in.Count(kConversationBytes));
        const auto named = [&](std::uint64_t index) {
            if (index >= names.size()) in.ok = false;
            return static_cast<std::uint32_t>(index);
        };
        for (auto& conversation : conversations) {
            conversation.npc = named(in.Varint());
            conversation.place = in.U32();
            conversation.date = in.U32();
            conversation.lines.resize(in.Count(kLineBytes));
            for (auto& line : conversation.lines) {
                const auto head = in.Varint();
                line.speaker = named(head >> 2);
                line.player = (head & 2) != 0;
                line.info = in.U32();
                if (head & 1) line.text = in.Text();
                if (!in.ok) return std::nullopt;
            }
            if (!in.ok) return std::nullopt;
        }
        if (!in.ok || in.Left()) return std::nullopt;
        Journal journal;
        journal.Restore(std::move(names), std::move(conversations));
        return journal;
    }
}
