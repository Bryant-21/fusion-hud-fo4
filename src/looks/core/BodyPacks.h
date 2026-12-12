#pragma once
// Skin packs, downloaded content: LooksMenu's skin.json, and Fusion HUD's own files, which take the same keys and
// maleBody / femaleBody, maleHands / femaleHands (texture sets on the character's own meshes), maleEyes / femaleEyes (a list
// of head parts, or of {"form", "name"}; the first goes on with the skin) and races (who is offered it; none: everyone).
// A file that does not parse is refused whole; a bad entry or key is skipped.
#include "looks/core/BodyRecords.h"

#include <algorithm>
#include <cctype>

namespace fusionhud::looks::body {
    inline constexpr std::size_t kMaxPackBytes = 4 << 20, kMaxPackText = 256, kMaxPackEntries = 4096, kMaxPackList = 64;

    struct Skin {
        std::string id;  // lower case
        std::string name;
        int gender = 2;  // who is offered it: 0 male, 1 female, 2 both
        std::int64_t sort = 0;
        std::optional<FormRef> armor;
        std::array<std::array<std::optional<FormRef>, 2>, kEyes> face;
        std::array<std::optional<FormRef>, 2> body, hands;
        struct Eye {
            FormRef form;
            std::string name;
        };
        std::array<std::vector<Eye>, 2> eyes;
        std::vector<FormRef> races;
        bool own = false;  // Fusion HUD's format: not offered while a plugin it names is missing
    };

    inline std::vector<std::string> Plugins(const Skin& skin) {
        std::vector<std::string> out;
        const auto add = [&](const std::optional<FormRef>& form) {
            if (form) out.push_back(form->plugin);
        };
        add(skin.armor);
        for (std::size_t sex = 0; sex < 2; ++sex) {
            for (const auto& part : skin.face) add(part[sex]);
            add(skin.body[sex]);
            add(skin.hands[sex]);
            for (const auto& eye : skin.eyes[sex]) add(eye.form);
        }
        return out;
    }

    inline std::string Lower(std::string_view text) {
        std::string out(text);
        std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return out;
    }

    // A pack's list of entries; none: not a pack.
    inline std::optional<nlohmann::json> ParsePack(std::string_view text) {
        if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
        if (text.size() > kMaxPackBytes) return std::nullopt;
        auto root = nlohmann::json::parse(text, nullptr, false, true);
        return root.is_array() ? std::optional(std::move(root)) : std::nullopt;
    }

    // Lower case; empty: the entry has none that can be used.
    inline std::string PackId(const nlohmann::json& item) {
        const auto id = item.is_object() ? item.find("id") : item.end();
        if (id == item.end() || !id->is_string() || id->get_ref<const std::string&>().size() > kMaxPackText) return {};
        return Lower(id->get_ref<const std::string&>());
    }

    class Skins {
    public:
        // Entries of an id already known update it key by key. False: not a pack.
        bool Merge(std::string_view text, bool own = false) {
            const auto root = ParsePack(text);
            if (!root) return false;
            for (const auto& item : *root) {
                const auto key = PackId(item);
                if (key.empty()) continue;
                auto at = std::ranges::find(skins_, key, &Skin::id);
                if (at == skins_.end()) {
                    if (skins_.size() == kMaxPackEntries) return true;
                    at = skins_.insert(at, Skin{.id = key});
                }
                Update(*at, item, own);
            }
            return true;
        }

        const Skin* Find(std::string_view id) const {
            const auto at = std::ranges::find(skins_, Lower(id), &Skin::id);
            return at == skins_.end() ? nullptr : &*at;
        }

        std::vector<const Skin*> For(bool female) const {
            std::vector<const Skin*> out;
            for (const auto& skin : skins_)
                if (skin.gender == 2 || (skin.gender == 1) == female) out.push_back(&skin);
            std::ranges::stable_sort(out, [](const Skin* a, const Skin* b) { return a->sort != b->sort ? a->sort < b->sort : a->name < b->name; });
            return out;
        }

        std::size_t size() const { return skins_.size(); }

    private:
        static void Update(Skin& skin, const nlohmann::json& item, bool own) {
            const auto integer = [&](const char* key, std::int64_t fallback) {
                const auto at = item.find(key);
                return at != item.end() && at->is_number_integer() ? at->get<std::int64_t>() : fallback;
            };
            const auto form = [&](const char* key, std::optional<FormRef>& out) {
                const auto at = item.find(key);
                if (at == item.end()) return;
                out = at->is_string() ? ParseForm(at->get<std::string>()) : std::nullopt;
                if (out && out->plugin.empty()) out.reset();
            };
            if (const auto name = item.find("name"); name != item.end() && name->is_string()) skin.name = name->get<std::string>().substr(0, kMaxPackText);
            skin.gender = static_cast<int>(std::clamp<std::int64_t>(integer("gender", skin.gender), 0, 2));
            skin.sort = integer("sort", skin.sort);
            form("skin", skin.armor);
            form("maleFace", skin.face[kTexture][0]);
            form("femaleFace", skin.face[kTexture][1]);
            form("maleHead", skin.face[kFace][0]);
            form("femaleHead", skin.face[kFace][1]);
            form("maleHeadRear", skin.face[kHeadRear][0]);
            form("femaleHeadRear", skin.face[kHeadRear][1]);
            if (!own) return;
            skin.own = true;
            form("maleBody", skin.body[0]);
            form("femaleBody", skin.body[1]);
            form("maleHands", skin.hands[0]);
            form("femaleHands", skin.hands[1]);
            const auto list = [&](const char* key, auto& out, auto&& read) {
                const auto at = item.find(key);
                if (at == item.end()) return;
                out.clear();
                if (!at->is_array()) return;
                for (const auto& value : *at)
                    if (out.size() < kMaxPackList) read(value);
            };
            const auto parse = [](const nlohmann::json& value) {
                auto ref = value.is_string() ? ParseForm(value.get<std::string>()) : std::nullopt;
                return ref && !ref->plugin.empty() ? ref : std::nullopt;
            };
            list("races", skin.races, [&](const auto& value) {
                if (auto ref = parse(value)) skin.races.push_back(std::move(*ref));
            });
            for (std::size_t sex = 0; sex < 2; ++sex)
                list(sex ? "femaleEyes" : "maleEyes", skin.eyes[sex], [&](const auto& value) {
                    const bool named = value.is_object() && value.contains("form");
                    auto ref = parse(named ? value["form"] : value);
                    if (!ref) return;
                    Skin::Eye eye{std::move(*ref), {}};
                    if (named && value.contains("name") && value["name"].is_string()) eye.name = value["name"].template get<std::string>().substr(0, kMaxPackText);
                    skin.eyes[sex].push_back(std::move(eye));
                });
        }

        std::vector<Skin> skins_;
    };
}
