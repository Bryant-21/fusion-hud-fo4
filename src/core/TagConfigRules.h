#pragma once
// FIS's tag configurations and category files, merged the way FallUI merges them.

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fusionhud::tagconfig {
    struct Hash {
        using is_transparent = void;
        std::size_t operator()(std::string_view text) const { return std::hash<std::string_view>{}(text); }
    };
    template <class T>
    using Map = std::unordered_map<std::string, T, Hash, std::equal_to<>>;
    using Set = std::unordered_set<std::string, Hash, std::equal_to<>>;

    struct Element {
        std::string_view name;
        bool closing = false;
        std::vector<std::pair<std::string_view, std::string_view>> attributes;

        const std::string_view* Find(std::string_view key) const {
            for (const auto& [attribute, value] : attributes)
                if (attribute == key) return &value;
            return nullptr;
        }
        std::string_view Attr(std::string_view key) const {
            const auto* value = Find(key);
            return value ? *value : std::string_view{};
        }
    };

    // shortcut: no entity decoding (FIS files use none in keywords, icons or colours); add it if an addon needs it.
    template <class Visit>
    void Elements(std::string_view xml, Visit visit) {
        for (std::size_t at = 0; (at = xml.find('<', at)) != std::string_view::npos;) {
            if (xml.substr(at, 4) == "<!--") {
                const auto end = xml.find("-->", at + 4);
                if (end == std::string_view::npos) return;
                at = end + 3;
                continue;
            }
            if (at + 1 < xml.size() && (xml[at + 1] == '?' || xml[at + 1] == '!')) {
                at = xml.find('>', at);
                if (at == std::string_view::npos) return;
                continue;
            }
            Element element;
            std::size_t pos = at + 1;
            if (pos < xml.size() && xml[pos] == '/') {
                element.closing = true;
                ++pos;
            }
            const auto nameEnd = xml.find_first_of(" \t\r\n/>", pos);
            if (nameEnd == std::string_view::npos) return;
            element.name = xml.substr(pos, nameEnd - pos);
            pos = nameEnd;
            while (pos < xml.size() && xml[pos] != '>') {
                if (std::string_view(" \t\r\n/").find(xml[pos]) != std::string_view::npos) {
                    ++pos;
                    continue;
                }
                const auto equals = xml.find('=', pos);
                if (equals == std::string_view::npos) return;
                auto key = xml.substr(pos, equals - pos);
                while (!key.empty() && std::string_view(" \t\r\n").find(key.back()) != std::string_view::npos) key.remove_suffix(1);
                auto quote = xml.find_first_of("\"'", equals);
                if (quote == std::string_view::npos) return;
                const auto close = xml.find(xml[quote], quote + 1);
                if (close == std::string_view::npos) return;
                element.attributes.emplace_back(key, xml.substr(quote + 1, close - quote - 1));
                pos = close + 1;
            }
            visit(element);
            at = pos;
        }
    }

    inline std::vector<std::string_view> Split(std::string_view list) {
        std::vector<std::string_view> out;
        for (std::size_t start = 0; start <= list.size();) {
            const auto end = std::min(list.find(',', start), list.size());
            auto item = list.substr(start, end - start);
            while (!item.empty() && item.front() == ' ') item.remove_prefix(1);
            while (!item.empty() && item.back() == ' ') item.remove_suffix(1);
            if (!item.empty()) out.push_back(item);
            start = end + 1;
        }
        return out;
    }

    struct Tag {
        std::string icon, library, subicon, colors;
    };

    struct Variation {
        std::string modName, iniSection, iniKey, baseXmlPath;
    };

    struct TagGroup {
        std::string id;
        std::vector<std::string> tags, groups, removed;
    };

    struct Tab {
        std::string id, src;
        std::vector<std::string> groups;
    };

    struct SortGroup {
        std::string src;
        std::vector<std::string> tags;
        std::string id;
    };

    struct Config {
        Map<Tag> tags;
        Map<std::uint32_t> colors;  // 0xRRGGBB by colour name, as written (FallUI matches names exactly)
        Map<std::vector<std::string>> groups;  // tag -> the tag groups a tag configuration's `addto-taggroup`/`category` put it in
        std::vector<std::string> tagAddons, categoryAddons;
        std::vector<Variation> variations;
        std::string categories;
        bool autoTagger = true;
        std::vector<TagGroup> tagGroups;
        std::vector<Tab> tabs;
        std::vector<SortGroup> sorted;
        Set listed;
    };

    using Setting = std::function<std::string(std::string_view mod, std::string_view section, std::string_view key)>;

    // FallUI's `when` condition, "mcmini:<mod>:<section>:<key>==<digits>": true when that MCM setting is that number.
    // Anything else is false, as in FallUI.
    // shortcut: FallUI's own settings ("mcmini:FallUI:...") read as unset, and a mod's ini counts as loaded without its
    // <uses><mcmIni>; read Mods.config and check the uses when an addon relies on either.
    inline bool Holds(std::string_view when, const Setting& setting) {
        constexpr std::string_view kPrefix = "mcmini:";
        if (!setting || !when.starts_with(kPrefix)) return false;
        when.remove_prefix(kPrefix.size());
        const auto first = when.find(':'), second = when.find(':', first + 1), equals = when.find("==");
        if (first == std::string_view::npos || second == std::string_view::npos || equals == std::string_view::npos || equals < second) return false;
        const auto mod = when.substr(0, first), section = when.substr(first + 1, second - first - 1), key = when.substr(second + 1, equals - second - 1);
        const auto number = when.substr(equals + 2);
        if (mod.empty() || mod == "FallUI" || section.empty() || key.size() < 2 || std::string_view("bsfi").find(key.front()) == std::string_view::npos ||
            number.empty() || !std::ranges::all_of(number, [](char c) { return c >= '0' && c <= '9'; }))
            return false;
        const auto value = setting(mod, section, key);
        if (value.empty()) return false;
        char* end{};
        const double parsed = std::strtod(value.c_str(), &end);
        // FallUI compares loosely: a number-like setting matches by value.
        return end == value.c_str() ? value == number : parsed == std::strtod(std::string(number).c_str(), nullptr);
    }

    inline std::optional<std::uint32_t> ParseColor(const Element& color) {
        if (const auto hex = color.Attr("hex"); !hex.empty()) {
            char* end{};
            const std::string text(hex);
            const auto value = std::strtoul(text.c_str(), &end, 16);
            if (end != text.c_str()) return static_cast<std::uint32_t>(value & 0xFFFFFF);
        }
        if (const auto rgb = Split(color.Attr("rgb")); rgb.size() == 3) {
            std::uint32_t value = 0;
            for (const auto part : rgb) value = value << 8 | static_cast<std::uint32_t>(std::clamp(std::atoi(std::string(part).c_str()), 0, 255));
            return value;
        }
        return std::nullopt;
    }

    inline void AddGroup(Config& config, std::string_view tag, std::string_view group) {
        auto& groups = config.groups[std::string(tag)];
        if (std::ranges::find(groups, group) == groups.end()) groups.emplace_back(group);
    }

    // FallUI's merge: a tag's first definition with an icon makes it; a later one changes only the attributes it gives,
    // and a new icon also takes its library and drops the sub-icon. Only the auto-tagger heeds `when`.
    // shortcut: `tagSortBefore`, `hidetag` and DEF_UI legacy files are not read; read them when an addon needs them.
    inline void Read(std::string_view xml, Config& config, const Setting& setting = {}) {
        std::string_view library;
        Variation defaults;
        Elements(xml, [&](const Element& element) {
            if (element.name == "tags") {
                library = element.closing ? std::string_view{} : element.Attr("iconLibraryFile");
                return;
            }
            if (element.closing) return;
            if (element.name == "color") {
                std::string name(element.Attr("name"));
                if (element.Attr("hex").empty() && !element.Attr("alias").empty()) {
                    const auto alias = config.colors.find(element.Attr("alias"));
                    if (alias == config.colors.end()) {
                        config.colors.erase(name);
                    } else {
                        const auto value = alias->second;
                        config.colors[std::move(name)] = value;
                    }
                } else if (const auto value = ParseColor(element)) {
                    config.colors[std::move(name)] = *value;
                }
            } else if (element.name == "autoTagger") {
                const auto* when = element.Find("when");
                config.autoTagger = !when || Holds(*when, setting);
            } else if (element.name == "tagCategories") {
                config.categories = element.Attr("path");
            } else if (element.name == "tagConfigurationAddons") {
                config.tagAddons.emplace_back(element.Attr("directory"));
            } else if (element.name == "tagCategoriesAddons") {
                config.categoryAddons.emplace_back(element.Attr("directory"));
            } else if (element.name == "variations") {
                defaults = {std::string(element.Attr("modName")), std::string(element.Attr("iniSection")), {}, std::string(element.Attr("baseXmlPath"))};
            } else if (element.name == "variation") {
                auto pick = [&](std::string_view key, const std::string& fallback) {
                    const auto value = element.Attr(key);
                    return value.empty() ? fallback : std::string(value);
                };
                config.variations.push_back({pick("modName", defaults.modName), pick("iniSection", defaults.iniSection), std::string(element.Attr("iniKey")),
                                             pick("baseXmlPath", defaults.baseXmlPath)});
            } else if (element.name == "tag" && !library.empty()) {
                const auto keyword = element.Attr("keyword");
                if (keyword.empty()) return;
                for (const auto key : {"addto-taggroup", "category"})
                    if (const auto group = element.Attr(key); !group.empty()) AddGroup(config, keyword, group);
                const auto found = config.tags.find(keyword);
                if (found == config.tags.end()) {
                    if (const auto icon = element.Attr("icon"); !icon.empty())
                        config.tags.emplace(std::string(keyword),
                                            Tag{std::string(icon), std::string(library), std::string(element.Attr("subicon")), std::string(element.Attr("colorname"))});
                    return;
                }
                auto& tag = found->second;
                if (const auto* icon = element.Find("icon")) {
                    tag.icon = *icon;
                    tag.library = library;
                    tag.subicon.clear();
                }
                if (const auto* subicon = element.Find("subicon")) tag.subicon = *subicon;
                if (const auto* colors = element.Find("colorname")) tag.colors = *colors;
            }
        });
    }

    inline void Edit(std::vector<std::string>& list, const Element& element, std::string_view set, std::string_view add, std::string_view remove) {
        if (element.Find(set)) list.clear();
        for (const auto key : {set, add})
            for (const auto item : Split(element.Attr(key)))
                if (std::ranges::find(list, item) == list.end()) list.emplace_back(item);
        for (const auto item : Split(element.Attr(remove))) std::erase(list, item);
    }

    // A later definition with the same id changes the first; one whose `when` fails is skipped.
    inline void ReadCategories(std::string_view xml, Config& config, const Setting& setting = {}) {
        bool container = false;
        Elements(xml, [&](const Element& element) {
            if (element.name == "container" || element.name == "pipboy") {
                container = element.name == "container" && !element.closing;
                return;
            }
            if (element.closing || (element.name != "taggroup" && (element.name != "tab" || !container))) return;
            if (const auto* when = element.Find("when"); when && !Holds(*when, setting)) return;
            const auto id = element.Attr("id");
            if (id.empty()) return;
            if (element.name == "taggroup") {
                auto group = std::ranges::find(config.tagGroups, id, &TagGroup::id);
                if (group == config.tagGroups.end()) group = config.tagGroups.insert(group, TagGroup{std::string(id), {}, {}, {}});
                Edit(group->tags, element, "tags", "add-tags", "remove-tags");
                Edit(group->groups, element, "taggroups", "add-taggroups", "remove-taggroups");
                for (const auto key : {"tags", "add-tags"})
                    for (const auto tag : Split(element.Attr(key))) std::erase(group->removed, tag);
                for (const auto tag : Split(element.Attr("remove-tags"))) group->removed.emplace_back(tag);
                return;
            }
            auto tab = std::ranges::find(config.tabs, id, &Tab::id);
            if (tab == config.tabs.end()) tab = config.tabs.insert(tab, Tab{std::string(id), {}, {}});
            if (const auto* src = element.Find("src")) tab->src = *src;
            Edit(tab->groups, element, "taggroups", "add-taggroups", "remove-taggroups");
            const auto after = element.Attr("sortAfter");
            if (after.empty() || after == id || std::ranges::find(config.tabs, after, &Tab::id) == config.tabs.end()) return;
            auto moved = std::move(*tab);
            config.tabs.erase(tab);
            config.tabs.insert(std::ranges::find(config.tabs, after, &Tab::id) + 1, std::move(moved));
        });
    }

    inline void ExpandGroup(const Config& config, std::string_view id, std::vector<std::string>& out, int depth = 0) {
        if (depth > 16) return;
        const auto group = std::ranges::find(config.tagGroups, id, &TagGroup::id);
        std::vector<std::string> tags;
        if (group != config.tagGroups.end()) {
            tags = group->tags;
            for (const auto& other : group->groups) ExpandGroup(config, other, tags, depth + 1);
        }
        for (const auto& [tag, ids] : config.groups)
            if (std::ranges::find(ids, id) != ids.end()) tags.push_back(tag);
        if (group != config.tagGroups.end()) std::erase_if(tags, [&](const std::string& tag) { return std::ranges::find(group->removed, tag) != group->removed.end(); });
        out.insert(out.end(), tags.begin(), tags.end());
    }

    inline void Finish(Config& config) {
        config.sorted.clear();
        config.listed.clear();
        for (const auto& tab : config.tabs) {
            if (tab.src.empty() || tab.src == "ALL" || tab.src == "FAVS") continue;
            if (tab.groups.empty()) config.sorted.push_back({tab.src, {}, {}});
            for (const auto& id : tab.groups) {
                SortGroup sorted{tab.src, {}, id};
                ExpandGroup(config, id, sorted.tags);
                std::ranges::sort(sorted.tags);
                sorted.tags.erase(std::ranges::unique(sorted.tags).begin(), sorted.tags.end());
                config.sorted.push_back(std::move(sorted));
            }
        }
        for (const auto& group : config.tagGroups) config.listed.insert(group.tags.begin(), group.tags.end());
        for (const auto& [tag, ids] : config.groups) config.listed.insert(tag);
    }

    inline std::string IniValue(std::string_view ini, std::string_view section, std::string_view key) {
        bool inSection = false;
        for (std::size_t start = 0; start < ini.size();) {
            auto end = ini.find('\n', start);
            if (end == std::string_view::npos) end = ini.size();
            auto line = ini.substr(start, end - start);
            start = end + 1;
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.remove_suffix(1);
            while (!line.empty() && (line.front() == ' ' || line.front() == '\t')) line.remove_prefix(1);
            if (line.empty() || line.front() == ';' || line.front() == '#') continue;
            if (line.front() == '[') {
                inSection = line == std::string("[").append(section).append("]");
                continue;
            }
            const auto equals = line.find('=');
            if (!inSection || equals == std::string_view::npos) continue;
            auto name = line.substr(0, equals), value = line.substr(equals + 1);
            while (!name.empty() && (name.back() == ' ' || name.back() == '\t')) name.remove_suffix(1);
            while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) value.remove_prefix(1);
            if (name == key) return std::string(value);
        }
        return {};
    }

    // FallUI's colouring: a layer past the list, or a name no colour set defines, keeps the colour before it. 0 is the
    // caller's ink.
    struct Colors {
        std::vector<std::uint32_t> layers;
        std::uint32_t subicon = 0;
    };

    inline Colors LayerColors(const Config& config, std::string_view names, std::size_t layers) {
        Colors out;
        const auto list = Split(names);
        std::uint32_t current = 0;
        for (std::size_t k = 0; k < std::max(layers, list.size()); ++k) {
            if (k < list.size())
                if (const auto found = config.colors.find(list[k]); found != config.colors.end()) current = found->second | 0xFF000000;
            out.layers.push_back(current);
        }
        out.layers.resize(layers);
        if (list.size() > 1)
            if (const auto found = config.colors.find(list[1]); found != config.colors.end()) out.subicon = found->second | 0xFF000000;
        if (!out.subicon && current) {
            const auto dim = [&](int shift) { return static_cast<std::uint32_t>((current >> shift & 0xFF) * 6 / 10) << shift; };
            out.subicon = 0xFF000000 | dim(16) | dim(8) | dim(0);
        }
        return out;
    }

    inline const Tag* LibraryIcon(const Config& config, std::string_view tag, std::string_view source) {
        const auto found = config.tags.find(tag);
        if (found == config.tags.end()) return nullptr;
        if (source.empty() || source == "auto") return &found->second;
        const auto& library = found->second.library;
        const auto slash = library.find_last_of("/\\");
        return std::string_view(library).substr(slash == std::string::npos ? 0 : slash + 1) == source ? &found->second : nullptr;
    }

    inline std::vector<std::string> Libraries(const Config& config) {
        std::vector<std::string> out;
        for (const auto& [keyword, tag] : config.tags) {
            const auto slash = tag.library.find_last_of("/\\");
            auto name = tag.library.substr(slash == std::string::npos ? 0 : slash + 1);
            if (!name.empty() && std::ranges::find(out, name) == out.end()) out.push_back(std::move(name));
        }
        std::ranges::sort(out);
        return out;
    }
}
