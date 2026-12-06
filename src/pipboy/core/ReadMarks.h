#pragma once
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace fusionhud::pipboy::core::readmarks {
    enum class State : std::uint8_t { Unread, Read, Marked };
    enum class Action { ToggleRead, ToggleMark, Used };

    // The states are exclusive, so every key press changes what the row shows; use never touches a marked item.
    constexpr State Next(State state, Action action)
    {
        switch (action) {
        case Action::ToggleRead: return state == State::Read ? State::Unread : State::Read;
        case Action::ToggleMark: return state == State::Marked ? State::Unread : State::Marked;
        case Action::Used: return state == State::Marked ? State::Marked : State::Read;
        }
        return state;
    }

    // The Pip-Boy list puts pinned rows above all others and keeps its own order inside each band. Read and unread rows
    // stay mixed, so reading a note never moves it. < 0 when a goes first; FusionInventoryList.as Compare mirrors it.
    constexpr int ComparePinned(State a, State b) { return (b == State::Marked) - (a == State::Marked); }

    class Marks {
    public:
        State Get(std::uint32_t formID) const
        {
            const auto found = states_.find(formID);
            return found == states_.end() ? State::Unread : found->second;
        }
        State Apply(std::uint32_t formID, Action action)
        {
            const auto next = Next(Get(formID), action);
            Set(formID, next);
            return next;
        }
        void Set(std::uint32_t formID, State state)
        {
            if (state == State::Unread) states_.erase(formID);
            else states_[formID] = state;
        }
        void Clear() { states_.clear(); }
        const std::unordered_map<std::uint32_t, State>& All() const { return states_; }

    private:
        std::unordered_map<std::uint32_t, State> states_;
    };

    // A form id as its plugin's index and local id, so the co-save survives load-order changes. Runtime forms (0xFF) keep
    // their whole id.
    struct FormKey {
        enum class Kind : std::uint8_t { Full, Light, Runtime } kind{};
        std::uint32_t index{}, local{};
        bool operator==(const FormKey&) const = default;
    };

    constexpr FormKey Split(std::uint32_t formID)
    {
        const auto top = formID >> 24;
        if (top == 0xFF) return {FormKey::Kind::Runtime, 0, formID};
        if (top == 0xFE) return {FormKey::Kind::Light, formID >> 12 & 0xFFF, formID & 0xFFF};
        return {FormKey::Kind::Full, top, formID & 0xFFFFFF};
    }

    constexpr std::uint32_t Join(FormKey key)
    {
        switch (key.kind) {
        case FormKey::Kind::Full: return key.index << 24 | (key.local & 0xFFFFFF);
        case FormKey::Kind::Light: return 0xFEu << 24 | (key.index & 0xFFF) << 12 | (key.local & 0xFFF);
        case FormKey::Kind::Runtime: return key.local;
        }
        return 0;
    }

    struct Entry {
        std::string plugin;
        std::uint32_t local{};
        State state{};
        bool operator==(const Entry&) const = default;
    };

    // Record 'READ' version 1: u32 count, then per entry u8 state, u16 name length, the name, u32 local id.
    inline std::vector<std::uint8_t> Encode(std::span<const Entry> entries)
    {
        std::vector<std::uint8_t> out;
        const auto put = [&out](const void* data, std::size_t size) {
            const auto* bytes = static_cast<const std::uint8_t*>(data);
            out.insert(out.end(), bytes, bytes + size);
        };
        std::uint32_t count{};
        for (const auto& entry : entries) count += entry.state != State::Unread && entry.plugin.size() <= 0xFFFF;
        put(&count, sizeof(count));
        for (const auto& entry : entries) {
            if (entry.state == State::Unread || entry.plugin.size() > 0xFFFF) continue;
            const auto state = static_cast<std::uint8_t>(entry.state);
            const auto length = static_cast<std::uint16_t>(entry.plugin.size());
            put(&state, sizeof(state));
            put(&length, sizeof(length));
            put(entry.plugin.data(), entry.plugin.size());
            put(&entry.local, sizeof(entry.local));
        }
        return out;
    }

    inline std::optional<std::vector<Entry>> Decode(std::span<const std::uint8_t> bytes)
    {
        std::size_t at = 0;
        const auto take = [&](void* out, std::size_t size) {
            if (bytes.size() - at < size) return false;
            std::memcpy(out, bytes.data() + at, size);
            at += size;
            return true;
        };
        std::uint32_t count{};
        if (!take(&count, sizeof(count))) return std::nullopt;
        std::vector<Entry> entries;
        for (std::uint32_t i = 0; i < count; ++i) {
            std::uint8_t state{};
            std::uint16_t length{};
            Entry entry;
            if (!take(&state, sizeof(state)) || !take(&length, sizeof(length))) return std::nullopt;
            if (state != static_cast<std::uint8_t>(State::Read) && state != static_cast<std::uint8_t>(State::Marked)) return std::nullopt;
            entry.plugin.resize(length);
            if (!take(entry.plugin.data(), length) || !take(&entry.local, sizeof(entry.local))) return std::nullopt;
            entry.state = static_cast<State>(state);
            entries.push_back(std::move(entry));
        }
        if (at != bytes.size()) return std::nullopt;
        return entries;
    }

    constexpr double Alpha(std::int64_t percent) { return static_cast<double>(percent < 0 ? 0 : percent > 100 ? 100 : percent) / 100.0; }
}
