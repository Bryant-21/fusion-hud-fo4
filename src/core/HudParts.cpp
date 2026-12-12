#include "core/HudParts.h"
#include "fusionhud/Layout.h"
#include "fusionframework/Config.h"
#include "fusionui/fo4/Hud.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>

namespace fusionhud::parts {
    namespace fo = fusionui::fo4;
    namespace hud = fo::hud;
    namespace {
        struct Entry {
            std::string key, label;
            hl::Rect rect;
            hud::Edge edge{};
            void (*draw)(bool){};
        };
        std::array<Entry, limit> entries;
        static_assert(total <= 256);
        std::array<hl::Info, total - 1> components = [] {
            std::array<hl::Info, total - 1> values{};
            std::ranges::copy(hl::kComponents, values.begin());
            return values;
        }();
        std::mutex registration;
        std::atomic_size_t count{};
        std::atomic_uint revision{};
        std::string Table(hl::Family family, std::string_view preset, std::size_t i) {
            std::string path;
            if (!preset.empty()) path = "presets." + std::string(preset) + ".";
            return path + std::string(hl::FamilyKey(family)) + ".provider_" + entries[i].key;
        }
        hl::Rect Render(const Entry& e, const hl::Transform& t, bool preview) {
            hud::Anchor(e.edge);
            auto& vertices = fo::Canvas()->VtxBuffer;
            const int start = vertices.Size;
            auto a = fo::Stage(e.rect.x0, e.rect.y0), b = fo::Stage(e.rect.x1, e.rect.y1);
            const float dx = fo::Px(t.x) + (a.x + b.x) * 0.5F * (1 - t.scale);
            const float dy = fo::Px(t.y) + (a.y + b.y) * 0.5F * (1 - t.scale);
            const auto move = [&](ImVec2 p) { return ImVec2{p.x * t.scale + dx, p.y * t.scale + dy}; };
            e.draw(preview);
            for (int i = start; i < vertices.Size; ++i) {
                auto& v = vertices[i];
                v.pos = move(v.pos);
                if (!t.visible) v.col = (v.col & ~IM_COL32_A_MASK) | (((v.col & IM_COL32_A_MASK) >> 2) & IM_COL32_A_MASK);
            }
            hud::Anchor(hud::Edge::Center);
            a = move(a);
            b = move(b);
            return {a.x, a.y, b.x, b.y};
        }
    }

    extern "C" __declspec(dllexport) bool FUSIONHUD_RegisterLayoutV1(const LayoutElementV1* items, std::uint32_t n) {
        std::lock_guard lock(registration);
        const auto first = count.load();
        if (!items || !n || n > limit - first) return false;
        for (std::size_t i = 0; i < n; ++i) {
            const auto& d = items[i];
            if (!d.key || !*d.key || !d.label || !*d.label || !d.draw || d.anchor < -1 || d.anchor > 1 ||
                !(0 <= d.left && d.left < d.right && d.right <= 1920 &&
                  0 <= d.top && d.top < d.bottom && d.bottom <= 1080)) return false;
            const std::string_view key(d.key);
            if (key.size() > 64 || key.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") != key.npos) return false;
            for (std::size_t j = 0; j < first + i; ++j) if (entries[j].key == key) return false;
            auto& entry = entries[first + i];
            entry = {d.key, d.label, {d.left, d.top, d.right, d.bottom},
                     d.anchor > 0 ? hud::Edge::Right : d.anchor < 0 ? hud::Edge::Left : hud::Edge::Center, d.draw};
            const auto id = hl::kCount + first + i;
            components[id - 1] = {static_cast<hl::Id>(id), entry.key, entry.label, hl::Group::Status, true};
        }
        // Publish the entire batch. Readers only see immutable slots and stable string storage.
        count.store(first + n);
        Invalidate();
        return true;
    }

    std::span<const hl::Info> Components() {
        return std::span{components}.first(hl::kComponents.size() + count.load());
    }

    State Read(const hl::cfg::Document& doc, hl::Family family, std::string_view preset) {
        State s{hl::Read(doc, family, preset)};
        for (std::size_t i = 0, n = count.load(); i < n; ++i) {
            const auto table = Table(family, preset, i);
            auto& t = s.extra[i];
            t.x = static_cast<float>(doc.GetFloat(table, "x", 0));
            t.y = static_cast<float>(doc.GetFloat(table, "y", 0));
            t.scale = static_cast<float>(doc.GetFloat(table, "scale", 1));
            t.visible = doc.GetBool(table, "visible", true);
            if (!std::isfinite(t.x) || !std::isfinite(t.y) || !std::isfinite(t.scale)) t = {};
            t.scale = std::clamp(t.scale, hl::kMinScale, hl::kMaxScale);
        }
        return s;
    }
    void Write(hl::cfg::Document& doc, hl::Family family, const State& s, std::string_view preset) {
        hl::Write(doc, family, s.builtin, preset);
        for (std::size_t i = 0, n = count.load(); i < n; ++i) {
            const auto table = Table(family, preset, i);
            const auto& t = s.extra[i];
            doc.Set(table, "x", double(t.x));
            doc.Set(table, "y", double(t.y));
            doc.Set(table, "scale", double(t.scale));
            doc.Set(table, "visible", t.visible);
        }
    }
    void Invalidate() { ++revision; }
    void Draw() {
        const auto n = count.load();
        if (!n) return;
        static State saved;
        static std::optional<hl::Family> last;
        static unsigned seen{};
        const auto family = hud::layout::CurrentFamily();
        const auto current = revision.load();
        if (last != family || seen != current) {
            seen = current;
            saved = fusionhud::parts::Read(hl::Load(hud::layout::File()), family);
            last = family;
        }
        for (std::size_t i = 0; i < n; ++i)
            if (saved.extra[i].visible) Render(entries[i], saved.extra[i], false);
    }
    void Preview(const State& s, const Hidden& hidden, Boxes& boxes, Boxes& defaults) {
        for (std::size_t i = 0, n = count.load(); i < n; ++i) {
            const auto index = hl::kCount + i;
            defaults[index] = entries[i].rect;
            if (!hidden[index]) boxes[index] = Render(entries[i], s.extra[i], true);
        }
    }
}
