#pragma once
// Overlay packs, downloaded content: LooksMenu's overlays.json. A file that does not parse is refused whole; a bad entry or
// key is skipped.
#include "looks/core/BodyPacks.h"

#include <map>

namespace fusionhud::looks::body {
    inline constexpr int kOverlaySlots = 31;

    struct Overlay {
        std::string id;  // lower case
        bool female = false;
        std::string name;
        bool playable = false;  // offered in the menu
        bool tintable = false, transformable = false;  // the menu offers its colour, and its place and size
        std::int64_t sort = 0;
        std::map<int, std::string> slots;  // biped object -> .bgsm or .bgem under Data\Materials
    };

    // Lower case without a leading "materials\"; empty: not a material.
    inline std::string MaterialPath(std::string_view text) {
        if (text.size() > kMaxPackText) return {};
        auto path = Lower(text);
        std::ranges::replace(path, '/', '\\');
        if (path.starts_with("materials\\")) path.erase(0, 10);
        const bool material = path.size() > 5 && (path.ends_with(".bgsm") || path.ends_with(".bgem"));
        return material && path[0] != '\\' && path.find(':') == std::string::npos && path.find("..") == std::string::npos ? path : std::string{};
    }

    inline bool EffectMaterial(std::string_view path) { return path.ends_with(".bgem"); }

    class Overlays {
    public:
        // Entries of an id and sex already known update it key by key. False: not a pack.
        bool Merge(std::string_view text) {
            const auto root = ParsePack(text);
            if (!root) return false;
            for (const auto& item : *root) {
                const auto id = PackId(item);
                if (id.empty()) continue;
                const bool female = Integer(item, "gender", 0) > 0;
                auto [at, added] = overlays_.try_emplace({id, female});
                if (added && overlays_.size() > kMaxPackEntries) {
                    overlays_.erase(at);
                    continue;
                }
                at->second.id = id;
                at->second.female = female;
                Update(at->second, item);
            }
            return true;
        }

        const Overlay* Find(std::string_view id, bool female) const {
            const auto at = overlays_.find({Lower(id), female});
            return at == overlays_.end() ? nullptr : &at->second;
        }

        std::vector<const Overlay*> For(bool female) const {
            std::vector<const Overlay*> out;
            for (const auto& [key, overlay] : overlays_)
                if (overlay.female == female && overlay.playable) out.push_back(&overlay);
            std::ranges::stable_sort(out, [](const Overlay* a, const Overlay* b) { return a->sort != b->sort ? a->sort < b->sort : a->name < b->name; });
            return out;
        }

        std::size_t size() const { return overlays_.size(); }

    private:
        static std::int64_t Integer(const nlohmann::json& item, const char* key, std::int64_t fallback) {
            const auto at = item.find(key);
            return at != item.end() && at->is_number_integer() ? at->get<std::int64_t>() : fallback;
        }

        static void Update(Overlay& overlay, const nlohmann::json& item) {
            if (const auto name = item.find("name"); name != item.end() && name->is_string()) overlay.name = name->get<std::string>().substr(0, kMaxPackText);
            const auto flag = [&](const char* key, bool& value) {
                if (const auto at = item.find(key); at != item.end() && at->is_boolean()) value = at->get<bool>();
            };
            flag("playable", overlay.playable);
            flag("tintable", overlay.tintable);
            flag("transformable", overlay.transformable);
            overlay.sort = Integer(item, "sort", overlay.sort);
            const auto slots = item.find("slots");
            if (slots == item.end() || !slots->is_array()) return;
            for (const auto& slot : *slots) {
                if (!slot.is_object()) continue;
                const auto index = Integer(slot, "slot", -1);
                const auto material = slot.find("material");
                if (index < 0 || index >= kOverlaySlots || material == slot.end() || !material->is_string()) continue;
                if (auto path = MaterialPath(material->get_ref<const std::string&>()); !path.empty()) overlay.slots.try_emplace(static_cast<int>(index), std::move(path));
            }
        }

        std::map<std::pair<std::string, bool>, Overlay> overlays_;
    };

    // Lowest first, as they go on the skin.
    inline std::vector<PlacedOverlay> ByPriority(std::vector<PlacedOverlay> placed) {
        std::ranges::stable_sort(placed, {}, &PlacedOverlay::priority);
        return placed;
    }

    // Off if it is on, else on top of the overlays of priority 0.
    inline std::vector<PlacedOverlay> Toggled(std::vector<PlacedOverlay> placed, std::string_view id) {
        const auto key = Lower(id);
        if (!std::erase_if(placed, [&](const auto& overlay) { return Lower(overlay.id) == key; }) && placed.size() < kMaxOverlays) placed.push_back({.id = key});
        return placed;
    }

    // Gives a handle to each that has none, and none that another has had: `last` is the last one given.
    inline void Number(std::vector<PlacedOverlay>& placed, int& last) {
        for (const auto& overlay : placed) last = std::max(last, overlay.uid);
        for (auto& overlay : placed)
            if (!overlay.uid) overlay.uid = ++last;
    }

    inline auto FindPlaced(std::vector<PlacedOverlay>& placed, std::string_view id) {
        return std::ranges::find_if(placed, [key = Lower(id)](const auto& overlay) { return Lower(overlay.id) == key; });
    }

    // One place up (1) or down (-1) in the drawing order. Places keep their priorities, which other overlays may share.
    inline std::vector<PlacedOverlay> Reordered(std::vector<PlacedOverlay> placed, std::string_view id, int step) {
        placed = ByPriority(std::move(placed));
        const auto at = FindPlaced(placed, id);
        if (at == placed.end()) return placed;
        const auto to = at - placed.begin() + step;
        if (to < 0 || to >= std::ssize(placed)) return placed;
        std::swap(*at, placed[static_cast<std::size_t>(to)]);
        std::swap(at->priority, placed[static_cast<std::size_t>(to)].priority);
        return placed;
    }

    // The change from `was` to `now`, made to `overlay`.
    inline PlacedOverlay Retuned(PlacedOverlay overlay, const PlacedOverlay& was, const PlacedOverlay& now) {
        const auto change = [](auto& values, const auto& from, const auto& to) {
            for (std::size_t i = 0; i < values.size(); ++i)
                if (from[i] != to[i]) values[i] = to[i];
        };
        change(overlay.tint, was.tint, now.tint);
        change(overlay.offset, was.offset, now.offset);
        change(overlay.scale, was.scale, now.scale);
        return overlay;
    }

    inline bool Tinted(const PlacedOverlay& overlay) { return overlay.tint != decltype(overlay.tint){}; }

    // The order to attach the shapes of overlays in (true: effect material), given lowest first. The engine draws blended decals
    // by shader, effect materials first, and the passes of one shader technique in the order they were registered if they have
    // a command buffer, which only lighting materials in third person do, else newest first.
    inline std::vector<std::size_t> AttachOrder(const std::vector<bool>& effects, bool firstPerson) {
        std::vector<std::size_t> out;
        for (std::size_t i = effects.size(); i-- > 0;)
            if (effects[i] || firstPerson) out.push_back(i);
        for (std::size_t i = 0; i < effects.size(); ++i)
            if (!effects[i] && !firstPerson) out.push_back(i);
        return out;
    }
}
