#pragma once
// The HUD's message list. Fallout 4 lets one message in per fade-out (about 2.5 seconds) and keeps an endless queue, so a
// fight's messages went on for minutes after it. Here up to four rows show, a row leaves sooner while others wait, equal
// messages share a row with a count, and one that waited too long is dropped unless it names an item.
#include <algorithm>
#include <deque>
#include <string>
#include <string_view>
#include <vector>

namespace fusionhud::messages {
    // hudmenu.swf's HUDMessageItem at 30 frames a second: 7 to fade in, up until 66, 6 to fade out.
    inline constexpr float kFadeIn = 7 / 30.0F, kStay = 66 / 30.0F, kFadeOut = 6 / 30.0F;
    inline constexpr std::size_t kRows = 4;
    inline constexpr float kStayBusy = 1.0F;   // the least a row stays while others wait for its place
    inline constexpr float kHurry = 0.2F;      // how much sooner it leaves for each of them
    inline constexpr float kStep = 0.2F;       // between two new rows
    inline constexpr float kOutdated = 10.0F;  // time on the HUD a message may wait

    struct Message {
        std::string text, sound;
        bool radio{};
        bool keep{};  // never dropped
        int count{1};
    };

    struct Row {
        Message message;
        float age{};
        float leaving{-1};  // since its fade-out began, -1 before

        float Alpha() const {
            if (leaving >= 0) return std::max(0.0F, 1 - leaving / kFadeOut);
            return std::min(1.0F, age / kFadeIn);
        }
    };

    inline std::string Caption(std::string text, int count) { return count > 1 ? text + " x" + std::to_string(count) : text; }

    // HUDFramework sends its widgets their commands as HUD messages that start with a bar. Only the HUD movie can run them, so
    // they stay in the game's queue.
    inline bool IsCommand(std::string_view text) { return text.starts_with('|'); }

    // FO4's own item lines are "<name> added" and "<name> (2) removed", the words from sAddItemtoInventory and
    // sRemoveItemfromInventory in the game's language.
    inline bool NamesItem(std::string_view text, std::string_view added, std::string_view removed) {
        const auto ends = [&](std::string_view word) { return !word.empty() && text.size() > word.size() && text.ends_with(word); };
        return ends(added) || ends(removed);
    }

    class Queue {
    public:
        void Add(Message message) {
            const auto same = [&](const Message& other) { return other.text == message.text && other.radio == message.radio; };
            if (const auto row = std::ranges::find_if(rows_, [&](const Row& r) { return r.leaving < 0 && same(r.message); }); row != rows_.end()) {
                row->message.count += message.count;
                row->age = std::min(row->age, kFadeIn);
                return;
            }
            if (const auto waiting = std::ranges::find_if(waiting_, [&](const Waiting& w) { return same(w.message); }); waiting != waiting_.end()) {
                waiting->message.count += message.count;
                waiting->time = 0;
                return;
            }
            waiting_.push_back({std::move(message)});
        }

        // Only time in which the messages are drawn counts. The sounds of the rows that came up.
        std::vector<std::string> Advance(float seconds) {
            for (auto& row : rows_) (row.leaving < 0 ? row.age : row.leaving) += seconds;
            std::erase_if(rows_, [](const Row& row) { return row.leaving >= kFadeOut; });
            for (auto& waiting : waiting_) waiting.time += seconds;
            std::erase_if(waiting_, [](const Waiting& waiting) { return waiting.time > kOutdated && !waiting.message.keep; });
            sinceNew_ += seconds;

            std::vector<std::string> sounds;
            if (!waiting_.empty() && rows_.size() < kRows && sinceNew_ >= kStep) {
                rows_.push_back({std::move(waiting_.front().message)});
                waiting_.pop_front();
                sinceNew_ = 0;
                if (!rows_.back().message.sound.empty()) sounds.push_back(rows_.back().message.sound);
            }
            const float stay = rows_.size() < kRows ? kStay : std::max(kStayBusy, kStay - kHurry * static_cast<float>(waiting_.size()));
            bool making = std::ranges::any_of(rows_, [](const Row& row) { return row.leaving >= 0; });
            for (auto& row : rows_) {  // oldest first; one at a time makes room early
                if (row.leaving >= 0 || row.age < (making ? kStay : stay)) continue;
                row.leaving = 0;
                making = true;
            }
            return sounds;
        }

        const std::vector<Row>& Rows() const { return rows_; }  // oldest first
        std::size_t WaitingCount() const { return waiting_.size(); }

        // What has not been shown yet, for the game's own list to show.
        std::vector<Message> Release() {
            std::vector<Message> left;
            for (auto& waiting : waiting_) left.push_back(std::move(waiting.message));
            Clear();
            return left;
        }

        void Clear() {
            rows_.clear();
            waiting_.clear();
        }

    private:
        struct Waiting {
            Message message;
            float time{};
        };
        std::vector<Row> rows_;
        std::deque<Waiting> waiting_;
        float sinceNew_{kStep};
    };
}
