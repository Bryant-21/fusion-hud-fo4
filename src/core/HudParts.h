#pragma once
#include "core/HudLayout.h"
#include <span>
#include <vector>

namespace fusionhud::parts {
    namespace hl = fusionui::core::hudlayout;
    inline constexpr std::size_t limit = 16, total = hl::kCount + limit;
    using Boxes = std::array<hl::Rect, total>;
    using Hidden = std::array<bool, total>;
    struct State {
        hl::Layout builtin{};
        std::array<hl::Transform, limit> extra{};
        auto& operator[](this auto& self, hl::Id id) {
            auto i = static_cast<std::size_t>(id);
            return i < hl::kCount ? self.builtin[id] : self.extra[i - hl::kCount];
        }
        bool operator==(const State&) const = default;
    };
    class History {
        std::vector<State> states;
        std::size_t index{};
    public:
        void Reset(const State& s) { states = {s}; index = 0; }
        void Push(const State& s) {
            if (states[index] == s) return;
            states.resize(index + 1);
            if (states.size() >= 100) states.erase(states.begin());
            states.push_back(s);
            index = states.size() - 1;
        }
        bool CanUndo() const { return index > 0; }
        bool CanRedo() const { return index + 1 < states.size(); }
        const State* Undo() { return CanUndo() ? &states[--index] : nullptr; }
        const State* Redo() { return CanRedo() ? &states[++index] : nullptr; }
    };
    std::span<const hl::Info> Components();
    State Read(const hl::cfg::Document&, hl::Family, std::string_view preset = {});
    void Write(hl::cfg::Document&, hl::Family, const State&, std::string_view preset = {});
    void Invalidate();
    void Preview(const State&, const Hidden&, Boxes&, Boxes&);
    void Draw();
}
