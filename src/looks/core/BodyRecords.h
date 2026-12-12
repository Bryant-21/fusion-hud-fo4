#pragma once
#include "looks/core/BodySliders.h"
#include "looks/core/Looks.h"
#include "looks/core/OriginLook.h"
#include "looks/core/PlacedOverlay.h"

#include <nlohmann/json.hpp>

#include <charconv>
#include <cmath>
#include <format>
#include <optional>

namespace fusionhud::looks::body {
    inline constexpr std::size_t kMaxRecordBytes = 4 << 20, kMaxOverlays = 256;
    inline constexpr int kMaxUid = 1 << 30;

    // "Plugin.esp|00ABCD", the id without its load-order part. A form created in play has no plugin and its whole id.
    inline std::string FormText(const FormRef& ref) { return std::format("{}|{:06X}", ref.plugin, ref.id); }

    inline std::optional<FormRef> ParseForm(std::string_view text) {
        const auto bar = text.find('|');
        if (bar == std::string_view::npos || bar > 260) return std::nullopt;
        FormRef ref{.plugin = std::string(text.substr(0, bar))};
        if (ref.plugin.find_first_of("/\\:") != std::string::npos) return std::nullopt;
        const auto id = text.substr(bar + 1);
        const auto [end, error] = std::from_chars(id.data(), id.data() + id.size(), ref.id, 16);
        if (error != std::errc{} || end != id.data() + id.size()) return std::nullopt;
        if (!ref.plugin.empty()) ref.id &= 0xFFFFFF;
        return ref;
    }

    enum Part : std::size_t { kTexture, kFace, kHeadRear, kEyes, kParts };

    // What a skin put on the character and what was there, both as form text; `was` is empty for nothing.
    struct Swap {
        std::string was, put;
        bool operator==(const Swap&) const = default;
    };

    // A pack's, which the game forgets if the pack is missing when the save loads.
    struct Makeup {
        std::uint16_t id{};
        std::uint8_t value{};
        std::uint32_t color{};
        std::uint16_t swatch{};
        bool operator==(const Makeup&) const = default;
    };

    struct Record {
        std::string npc;
        std::string skin;  // a pack's id, kept while the pack is missing; empty: none
        std::array<Swap, kParts> face;
        std::string actor;  // form text: whose body has the shape, since others can share the NPC; empty: none
        Shape shape{};
        origins::Worn origin;
        std::array<std::vector<PlacedOverlay>, 2> overlays;  // [female]
        bool reference = false;  // `npc` is one reference's: the overlays a script gave it, as others share its NPC
        std::string base;        // of a reference created in play: BaseText, so a later one given its id is not taken for it
        std::vector<Makeup> makeup;
        bool Empty() const { return makeup.empty() && origin.key.empty() && skin.empty() && shape == Shape{} && overlays[0].empty() && overlays[1].empty(); }
        bool operator==(const Record&) const = default;
    };

    // Records saved before `base` was stored have none: keep them, as they were kept then.
    inline bool SameSpawn(const Record& record, std::string_view base) { return record.base.empty() || record.base == base; }

    template <class Exists>
    void ForgetOrigin(Record& record, Exists&& exists) {
        constexpr std::array kTypes{-1, 1, 9, 2};  // Part to BGSHeadPart::HeadPartType
        for (std::size_t part = 0; part < kParts; ++part) {
            auto& was = record.face[part].was;
            if (!was.empty() && (!exists(was) || origins::Orphaned(record.origin, was))) was = part == kTexture ? record.origin.texture : origins::OwnOfType(record.origin.own, kTypes[part]);
        }
        record.origin = {};
    }

    inline Record GivenTo(Record record, std::string npc, std::string actor) {
        record.npc = std::move(npc);
        record.actor = record.shape == Shape{} ? std::string{} : std::move(actor);
        return record;
    }

    inline nlohmann::json EncodeOverlays(const std::vector<PlacedOverlay>& placed) {
        auto out = nlohmann::json::array();
        for (const auto& overlay : placed) {
            out.push_back({{"id", overlay.id}, {"priority", overlay.priority}, {"tint", overlay.tint}, {"offset", overlay.offset}, {"scale", overlay.scale}});
            if (overlay.uid) out.back()["uid"] = overlay.uid;
        }
        return out;
    }

    inline std::vector<PlacedOverlay> DecodeOverlays(const nlohmann::json& list) {
        std::vector<PlacedOverlay> out;
        if (!list.is_array()) return out;
        for (const auto& item : list) {
            if (out.size() == kMaxOverlays) break;
            if (!item.is_object() || !item.contains("id") || !item["id"].is_string() || item["id"].get_ref<const std::string&>().empty()) continue;
            PlacedOverlay overlay{.id = item["id"].get<std::string>()};
            if (const auto at = item.find("priority"); at != item.end() && at->is_number_integer())
                overlay.priority = static_cast<int>(std::clamp<std::int64_t>(at->get<std::int64_t>(), std::numeric_limits<int>::min(), std::numeric_limits<int>::max()));
            const auto floats = [&](const char* key, auto& values) {
                const auto at = item.find(key);
                if (at == item.end() || !at->is_array() || at->size() != values.size()) return;
                for (std::size_t i = 0; i < values.size(); ++i)
                    if (const auto& value = (*at)[i]; value.is_number() && std::isfinite(value.template get<float>())) values[i] = value.template get<float>();
            };
            floats("tint", overlay.tint);
            floats("offset", overlay.offset);
            floats("scale", overlay.scale);
            if (const auto at = item.find("uid"); at != item.end() && at->is_number_integer())
                if (const auto uid = at->get<std::int64_t>(); uid > 0 && uid < kMaxUid) overlay.uid = static_cast<int>(uid);
            out.push_back(std::move(overlay));
        }
        return out;
    }

    // `worn` now, and of those saved `before` what cannot be worn while its pack is missing.
    template <class CanWear>
    std::vector<Makeup> KeptMakeup(const std::vector<Makeup>& before, std::vector<Makeup> worn, CanWear&& canWear) {
        for (const auto& makeup : before)
            if (worn.size() < kMaxOverlays && !canWear(makeup.id)) worn.push_back(makeup);
        return worn;
    }

    inline nlohmann::json EncodeRecord(const Record& record) {
        nlohmann::json item{{"npc", record.npc}, {"skin", record.skin}};
        for (const auto& swap : record.face) item["face"].push_back({swap.was, swap.put});
        if (record.shape != Shape{}) item["actor"] = record.actor, item["shape"] = record.shape;
        if (record.reference) item["reference"] = true;
        if (!record.base.empty()) item["base"] = record.base;
        if (!record.origin.key.empty()) item["origin"] = origins::Encode(record.origin);
        if (record.overlays != decltype(record.overlays){}) item["overlays"] = {EncodeOverlays(record.overlays[0]), EncodeOverlays(record.overlays[1])};
        for (const auto& makeup : record.makeup) item["makeup"].push_back({makeup.id, makeup.value, makeup.color, makeup.swatch});
        return item;
    }

    inline std::string Encode(const std::vector<Record>& records) {
        auto out = nlohmann::json::array();
        for (const auto& record : records) out.push_back(EncodeRecord(record));
        return out.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    }

    // A load refuses a co-save record past `limit` whole, so a save leaves records out to stay under it: the overlays
    // scripts gave single references first, then the last records. Returns how many it left out.
    inline std::size_t Fit(std::vector<Record>& records, std::size_t limit = kMaxRecordBytes) {
        std::vector<std::size_t> sizes;
        std::size_t total = 1;  // the brackets, less the comma the first record goes without
        for (const auto& record : records)
            total += sizes.emplace_back(EncodeRecord(record).dump(-1, ' ', false, nlohmann::json::error_handler_t::replace).size() + 1);
        std::vector<bool> keep(records.size(), true);
        std::size_t dropped = 0;
        for (const bool referencesOnly : {true, false})
            for (std::size_t i = records.size(); i-- > 0 && total > limit;)
                if (keep[i] && (records[i].reference || !referencesOnly)) keep[i] = false, total -= sizes[i], ++dropped;
        if (!dropped) return 0;
        std::vector<Record> kept;
        for (std::size_t i = 0; i < records.size(); ++i)
            if (keep[i]) kept.push_back(std::move(records[i]));
        records = std::move(kept);
        return dropped;
    }

    inline std::optional<std::vector<Record>> Decode(std::string_view text) {
        if (text.size() > kMaxRecordBytes) return std::nullopt;
        const auto root = nlohmann::json::parse(text, nullptr, false);
        if (!root.is_array()) return std::nullopt;
        const auto string = [](const nlohmann::json& value) { return value.is_string() ? value.get<std::string>() : std::string{}; };
        std::vector<Record> records;
        for (const auto& item : root) {
            if (!item.is_object() || !item.contains("npc")) return std::nullopt;
            Record record{.npc = string(item["npc"])};
            if (!ParseForm(record.npc)) return std::nullopt;
            if (const auto reference = item.find("reference"); reference != item.end() && reference->is_boolean()) record.reference = reference->get<bool>();
            if (const auto base = item.find("base"); base != item.end()) record.base = string(*base);
            if (const auto skin = item.find("skin"); skin != item.end()) record.skin = string(*skin);
            if (const auto face = item.find("face"); face != item.end() && face->is_array())
                for (std::size_t i = 0; i < std::min<std::size_t>(face->size(), kParts); ++i)
                    if ((*face)[i].is_array() && (*face)[i].size() == 2) record.face[i] = {string((*face)[i][0]), string((*face)[i][1])};
            if (const auto actor = item.find("actor"); actor != item.end()) record.actor = string(*actor);
            if (const auto shape = item.find("shape"); shape != item.end() && shape->is_array())
                for (std::size_t i = 0; i < std::min<std::size_t>(shape->size(), kShapes); ++i)
                    if ((*shape)[i].is_number()) record.shape[i] = ClampSlider(kRegions + i, (*shape)[i].get<float>());
            if (const auto origin = item.find("origin"); origin != item.end()) record.origin = origins::Decode(*origin);
            if (const auto overlays = item.find("overlays"); overlays != item.end() && overlays->is_array())
                for (std::size_t sex = 0; sex < std::min<std::size_t>(overlays->size(), 2); ++sex) record.overlays[sex] = DecodeOverlays((*overlays)[sex]);
            if (const auto makeup = item.find("makeup"); makeup != item.end() && makeup->is_array())
                for (const auto& entry : *makeup)
                    if (record.makeup.size() < kMaxOverlays && entry.is_array() && entry.size() == 4 && std::ranges::all_of(entry, [](const auto& value) { return value.is_number_unsigned(); }))
                        record.makeup.push_back({entry[0].get<std::uint16_t>(), static_cast<std::uint8_t>(std::min(entry[1].get<std::uint32_t>(), 100u)), entry[2].get<std::uint32_t>(), entry[3].get<std::uint16_t>()});
            records.push_back(std::move(record));
        }
        return records;
    }
}
