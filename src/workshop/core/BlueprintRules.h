#pragma once

#include "workshop/core/PieceRules.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <numbers>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fusionhud::workshop::modify {
struct Vec3 {
    float x{}, y{}, z{};
    bool operator==(const Vec3&) const = default;
};

struct Placement {
    Vec3 position, angle;
};

inline float WrapAngle(float radians)
{
    constexpr auto turn = 2 * std::numbers::pi_v<float>;
    const auto wrapped = std::fmod(radians, turn);
    return wrapped < 0 ? wrapped + turn : wrapped;
}

// Bethesda yaw turns clockwise seen from above: heading z faces (sin z, cos z).
inline Vec3 RotateYaw(const Vec3& v, float yaw)
{
    const auto c = std::cos(yaw), s = std::sin(yaw);
    return {v.x * c + v.y * s, -v.x * s + v.y * c, v.z};
}

struct BlueprintPiece {
    FormKey recipe, object;
    Vec3 offset, angle;
    bool operator==(const BlueprintPiece&) const = default;
};

// Piece 0 is the pivot, which the stock ghost places; the rest follow in build order.
struct Blueprint {
    std::uint64_t id{};
    std::string name;
    std::vector<BlueprintPiece> pieces;
    bool operator==(const Blueprint&) const = default;
};

struct BlueprintLibrary {
    std::uint64_t nextID{1};
    std::vector<Blueprint> blueprints;
    bool operator==(const BlueprintLibrary&) const = default;
};

// Fusion HUD's own caps, chosen rather than measured.
inline constexpr std::size_t kMaxBlueprintPieces = 100, kMaxBlueprints = 50, kMaxBlueprintName = 25;

// A form a saved piece can name. Selection refuses anything else: one piece the load refuses makes the whole library
// unreadable, and an unreadable library blocks every later save or delete.
inline bool Storable(const FormKey& form)
{
    return !form.plugin.empty() && form.plugin.size() <= 260 && form.plugin.find_first_of("/\\\0", 0, 3) == std::string::npos &&
        form.object != 0 && form.object <= 0xFFFFFF;
}

// A selected object as capture sees it. bottom is the world height of its lowest bound corner.
struct CapturedObject {
    FormKey recipe, object;
    Placement placement;
    float bottom{};
};

// As the engine picks a group's placement data (ProcessExpandActiveEdit): among the lowest objects, the one nearest
// the selection's centre seen from above. A foundation under the middle of a house, for example.
inline std::size_t ChoosePivot(std::span<const CapturedObject> objects)
{
    if (objects.empty()) return 0;
    constexpr float kLevel = 8.0F;
    float x{}, y{}, lowest = objects.front().bottom;
    for (const auto& object : objects) {
        x += object.placement.position.x;
        y += object.placement.position.y;
        lowest = std::min(lowest, object.bottom);
    }
    x /= static_cast<float>(objects.size());
    y /= static_cast<float>(objects.size());
    std::size_t best{};
    float bestDistance = INFINITY;
    for (std::size_t i = 0; i < objects.size(); ++i) {
        if (objects[i].bottom > lowest + kLevel) continue;
        const auto dx = objects[i].placement.position.x - x, dy = objects[i].placement.position.y - y;
        if (const auto distance = dx * dx + dy * dy; distance < bestDistance) {
            bestDistance = distance;
            best = i;
        }
    }
    return best;
}

// The pivot first, then from the ground up, so a stacked or snapped object comes after what holds it.
inline Blueprint CaptureBlueprint(std::span<const CapturedObject> objects, std::uint64_t id, std::string name)
{
    Blueprint result{id, std::move(name), {}};
    if (objects.empty()) return result;
    const auto pivot = ChoosePivot(objects);
    std::vector<std::size_t> order(objects.size());
    for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
    const auto& origin = objects[pivot].placement;
    const auto distance = [&](std::size_t i) {
        const auto dx = objects[i].placement.position.x - origin.position.x, dy = objects[i].placement.position.y - origin.position.y;
        return dx * dx + dy * dy;
    };
    std::ranges::stable_sort(order, [&](std::size_t a, std::size_t b) {
        if ((a == pivot) != (b == pivot)) return a == pivot;
        if (objects[a].bottom != objects[b].bottom) return objects[a].bottom < objects[b].bottom;
        return distance(a) < distance(b);
    });
    for (const auto i : order) {
        const auto& placement = objects[i].placement;
        const Vec3 offset{placement.position.x - origin.position.x, placement.position.y - origin.position.y,
            placement.position.z - origin.position.z};
        result.pieces.push_back({objects[i].recipe, objects[i].object, RotateYaw(offset, -origin.angle.z),
            {placement.angle.x, placement.angle.y, WrapAngle(placement.angle.z - origin.angle.z)}});
    }
    return result;
}

inline Placement PiecePlacement(const Placement& pivot, const BlueprintPiece& piece)
{
    const auto turned = RotateYaw(piece.offset, pivot.angle.z);
    return {{pivot.position.x + turned.x, pivot.position.y + turned.y, pivot.position.z + turned.z},
        {piece.angle.x, piece.angle.y, WrapAngle(piece.angle.z + pivot.angle.z)}};
}

// A world-aligned box around an object: its OBND (min x, y, z, max x, y, z) turned by its yaw and scaled.
struct Footprint {
    Vec3 min, max;
};

inline Footprint WorldFootprint(const Placement& placement, const std::array<std::int16_t, 6>& bounds, float scale = 1.0F)
{
    Footprint box{{INFINITY, INFINITY, INFINITY}, {-INFINITY, -INFINITY, -INFINITY}};
    for (const auto x : {bounds[0], bounds[3]})
        for (const auto y : {bounds[1], bounds[4]})
            for (const auto z : {bounds[2], bounds[5]}) {
                const auto corner = RotateYaw({x * scale, y * scale, z * scale}, placement.angle.z);
                const Vec3 point{placement.position.x + corner.x, placement.position.y + corner.y, placement.position.z + corner.z};
                box.min = {std::min(box.min.x, point.x), std::min(box.min.y, point.y), std::min(box.min.z, point.z)};
                box.max = {std::max(box.max.x, point.x), std::max(box.max.y, point.y), std::max(box.max.z, point.z)};
            }
    return box;
}

inline bool Touching(const Footprint& a, const Footprint& b, float gap)
{
    return a.min.x <= b.max.x + gap && b.min.x <= a.max.x + gap && a.min.y <= b.max.y + gap && b.min.y <= a.max.y + gap &&
        a.min.z <= b.max.z + gap && b.min.z <= a.max.z + gap;
}

// Snapped pieces meet exactly; this much slack keeps rounding from splitting a structure.
inline constexpr float kTouchGap = 2.0F;

inline std::vector<std::size_t> GrowSelection(std::span<const Footprint> boxes, std::span<const std::size_t> selected)
{
    std::vector<std::size_t> result(selected.begin(), selected.end());
    for (std::size_t i = 0; i < boxes.size(); ++i) {
        if (std::ranges::find(selected, i) != selected.end()) continue;
        if (std::ranges::any_of(selected, [&](std::size_t chosen) { return chosen < boxes.size() && Touching(boxes[i], boxes[chosen], kTouchGap); }))
            result.push_back(i);
    }
    std::ranges::sort(result);
    return result;
}

inline std::vector<std::size_t> SelectStructure(std::span<const Footprint> boxes, std::size_t start)
{
    if (start >= boxes.size()) return {};
    std::vector<std::size_t> result{start};
    for (std::size_t next = 0; next < result.size(); ++next)
        for (std::size_t i = 0; i < boxes.size(); ++i)
            if (std::ranges::find(result, i) == result.end() && Touching(boxes[result[next]], boxes[i], kTouchGap)) result.push_back(i);
    std::ranges::sort(result);
    return result;
}

// Stock placement takes a stored copy first, free (ExtraData::UseDeletedItem). Which pieces spend their recipe.
inline std::vector<bool> PiecesToSpend(std::span<const FormKey> objects, std::span<const std::pair<FormKey, std::uint32_t>> stored)
{
    std::vector<std::pair<FormKey, std::uint32_t>> left(stored.begin(), stored.end());
    std::vector<bool> spend;
    for (const auto& object : objects) {
        const auto found = std::ranges::find_if(left, [&](const auto& entry) { return entry.first == object && entry.second > 0; });
        if (found != left.end()) --found->second;
        spend.push_back(found == left.end());
    }
    return spend;
}

inline std::vector<std::pair<std::string, std::uint32_t>> SumCosts(std::span<const std::vector<std::pair<std::string, std::uint32_t>>> costs)
{
    std::vector<std::pair<std::string, std::uint32_t>> total;
    for (const auto& recipe : costs)
        for (const auto& [name, amount] : recipe) {
            const auto found = std::ranges::find(total, name, &std::pair<std::string, std::uint32_t>::first);
            if (found == total.end()) total.emplace_back(name, amount);
            else found->second += amount;
        }
    return total;
}

inline std::string NextBlueprintName(const BlueprintLibrary& library, std::string_view base)
{
    for (std::size_t n = 1;; ++n) {
        auto name = std::format("{} {}", base, n);
        if (std::ranges::none_of(library.blueprints, [&](const auto& blueprint) { return blueprint.name == name; })) return name;
    }
}

inline std::string_view BlueprintRefusal(std::size_t pieces, std::size_t blueprints, bool overwriting)
{
    if (!pieces) return "nothing that can go in a blueprint is selected";
    if (pieces > kMaxBlueprintPieces) return "too many objects";
    if (!overwriting && blueprints >= kMaxBlueprints) return "no room for another blueprint";
    return {};
}

inline const Blueprint* FindBlueprint(const BlueprintLibrary& library, std::uint64_t id)
{
    const auto found = std::ranges::find(library.blueprints, id, &Blueprint::id);
    return found != library.blueprints.end() ? &*found : nullptr;
}

// Adds a new blueprint, or replaces the pieces of `id`; the new or replaced one's id, 0 when refused.
inline std::uint64_t StoreBlueprint(BlueprintLibrary& library, std::vector<BlueprintPiece> pieces, std::string name, std::uint64_t id = 0)
{
    if (!BlueprintRefusal(pieces.size(), library.blueprints.size(), id != 0).empty()) return 0;
    if (id) {
        const auto found = std::ranges::find(library.blueprints, id, &Blueprint::id);
        if (found == library.blueprints.end()) return 0;
        found->pieces = std::move(pieces);
        return id;
    }
    library.blueprints.push_back({library.nextID, std::move(name), std::move(pieces)});
    return library.nextID++;
}

// A name is trimmed and at most kMaxBlueprintName characters (UTF-8); a blank one is refused.
inline bool RenameBlueprint(BlueprintLibrary& library, std::uint64_t id, std::string_view name)
{
    const auto first = name.find_first_not_of(" \t"), last = name.find_last_not_of(" \t");
    if (first == std::string_view::npos) return false;
    name = name.substr(first, last - first + 1);
    std::size_t end{}, characters{};
    while (end < name.size() && characters < kMaxBlueprintName)
        for (++end, ++characters; end < name.size() && (static_cast<unsigned char>(name[end]) & 0xC0) == 0x80;) ++end;
    const auto found = std::ranges::find(library.blueprints, id, &Blueprint::id);
    if (found == library.blueprints.end()) return false;
    found->name = std::string(name.substr(0, end));
    return true;
}

inline bool DeleteBlueprint(BlueprintLibrary& library, std::uint64_t id)
{
    return std::erase_if(library.blueprints, [&](const auto& blueprint) { return blueprint.id == id; }) > 0;
}

inline nlohmann::json EncodeBlueprints(const BlueprintLibrary& library)
{
    const auto key = [](const FormKey& form) { return nlohmann::json{{"plugin", form.plugin}, {"object", form.object}}; };
    const auto vector = [](const Vec3& v) { return nlohmann::json::array({v.x, v.y, v.z}); };
    nlohmann::json blueprints = nlohmann::json::array();
    for (const auto& blueprint : library.blueprints) {
        nlohmann::json pieces = nlohmann::json::array();
        for (const auto& piece : blueprint.pieces)
            pieces.push_back({{"recipe", key(piece.recipe)}, {"object", key(piece.object)}, {"offset", vector(piece.offset)},
                {"angle", vector(piece.angle)}});
        blueprints.push_back({{"id", blueprint.id}, {"name", blueprint.name}, {"pieces", pieces}});
    }
    return {{"nextID", library.nextID}, {"blueprints", blueprints}};
}

inline std::optional<BlueprintLibrary> DecodeBlueprints(const nlohmann::json& source)
{
    if (!source.is_object() || !source.contains("nextID") || !source["nextID"].is_number_unsigned() ||
        !source.contains("blueprints") || !source["blueprints"].is_array() || source["blueprints"].size() > kMaxBlueprints) return {};
    BlueprintLibrary library;
    library.nextID = source["nextID"].get<std::uint64_t>();
    const auto key = [](const nlohmann::json& value, FormKey& form) {
        if (!value.is_object() || !value.contains("plugin") || !value["plugin"].is_string() || !value.contains("object") ||
            !value["object"].is_number_unsigned() || value["object"].get<std::uint64_t>() > 0xFFFFFF) return false;
        form = {value["plugin"].get<std::string>(), value["object"].get<std::uint32_t>()};
        return Storable(form);
    };
    const auto vector = [](const nlohmann::json& value, Vec3& v) {
        if (!value.is_array() || value.size() != 3 || !std::ranges::all_of(value, [](const auto& n) { return n.is_number(); })) return false;
        v = {value[0].get<float>(), value[1].get<float>(), value[2].get<float>()};
        return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
    };
    for (const auto& value : source["blueprints"]) {
        if (!value.is_object() || !value.contains("id") || !value["id"].is_number_unsigned() || !value.contains("name") ||
            !value["name"].is_string() || !value.contains("pieces") || !value["pieces"].is_array()) return {};
        Blueprint blueprint{value["id"].get<std::uint64_t>(), value["name"].get<std::string>(), {}};
        if (!blueprint.id || blueprint.id >= library.nextID || FindBlueprint(library, blueprint.id) ||
            blueprint.name.empty() || blueprint.name.size() > 4 * kMaxBlueprintName ||
            value["pieces"].empty() || value["pieces"].size() > kMaxBlueprintPieces) return {};
        for (const auto& item : value["pieces"]) {
            BlueprintPiece piece;
            if (!item.is_object() || !item.contains("recipe") || !key(item["recipe"], piece.recipe) || !item.contains("object") ||
                !key(item["object"], piece.object) || !item.contains("offset") || !vector(item["offset"], piece.offset) ||
                !item.contains("angle") || !vector(item["angle"], piece.angle)) return {};
            blueprint.pieces.push_back(std::move(piece));
        }
        library.blueprints.push_back(std::move(blueprint));
    }
    return library;
}
}
