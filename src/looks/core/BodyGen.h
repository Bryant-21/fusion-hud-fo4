#pragma once
// BodyGen's templates.ini and morphs.ini, downloaded content: random body shapes for characters. A bad line is skipped.
#include "looks/core/BodyMorphs.h"

#include <cstdlib>

namespace fusionhud::looks::body::gen {
    inline std::string_view Trim(std::string_view text) {
        const auto first = text.find_first_not_of(" \t\r\n"), last = text.find_last_not_of(" \t\r\n");
        return first == std::string_view::npos ? std::string_view{} : text.substr(first, last - first + 1);
    }

    inline std::vector<std::string_view> Split(std::string_view text, char mark) {
        std::vector<std::string_view> out;
        while (true) {
            const auto at = text.find(mark);
            if (const auto part = Trim(text.substr(0, at)); !part.empty()) out.push_back(part);
            if (at == std::string_view::npos) return out;
            text.remove_prefix(at + 1);
        }
    }

    inline std::vector<std::pair<std::string_view, std::string_view>> Lines(std::string_view text) {
        std::vector<std::pair<std::string_view, std::string_view>> out;
        if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
        for (const auto line : Split(text, '\n')) {
            const auto equals = line.find('=');
            if (line.starts_with('#') || equals == std::string_view::npos) continue;
            const auto name = Trim(line.substr(0, equals));
            auto value = line.substr(equals + 1);
            value = Trim(value.substr(0, value.find('=')));
            if (!name.empty() && !value.empty()) out.emplace_back(name, value);
        }
        return out;
    }

    // The same numbers on every machine: a character's shape is not saved but rolled again from its own seed.
    struct Random {
        std::uint64_t state;
        std::uint64_t Next() {
            auto mixed = state += 0x9E3779B97F4A7C15ull;
            mixed = (mixed ^ mixed >> 30) * 0xBF58476D1CE4E5B9ull;
            mixed = (mixed ^ mixed >> 27) * 0x94D049BB133111EBull;
            return mixed ^ mixed >> 31;
        }
        std::size_t Below(std::size_t count) { return static_cast<std::size_t>(Next() % count); }
        float Between(float low, float high) { return low + static_cast<float>(Next() >> 40) / 16777216.0F * (high - low); }
    };

    inline std::uint64_t Seed(std::string_view text, bool female) {
        std::uint64_t hash = female ? 14695981039346656037ull : 1099511628211ull;
        for (const char c : text) hash = (hash ^ static_cast<unsigned char>(c)) * 1099511628211ull;
        return hash;
    }

    struct Item {
        std::string morph;
        float low, high;
    };
    using Any = std::vector<Item>;             // one of
    using All = std::vector<Any>;              // every one
    using Template = std::vector<All>;         // one of
    using TemplateRef = std::shared_ptr<const Template>;
    using Choice = std::vector<std::vector<TemplateRef>>;  // of each, one

    inline std::optional<Template> ParseTemplate(std::string_view text) {
        Template out;
        for (const auto set : Split(text, '/')) {
            auto& all = out.emplace_back();
            for (const auto part : Split(set, ',')) {
                auto& any = all.emplace_back();
                for (const auto item : Split(part, '|')) {
                    const auto at = item.find('@');
                    if (at == std::string_view::npos) return std::nullopt;
                    const auto morph = Trim(item.substr(0, at));
                    const auto value = Trim(item.substr(at + 1));
                    if (morph.empty() || morph.size() > kMaxMorphName) return std::nullopt;
                    const auto number = [](std::string_view digits) { return ValidMorph(std::strtof(std::string(Trim(digits)).c_str(), nullptr)); };
                    const auto colon = value.find(':');
                    const float low = number(value.substr(0, colon));
                    any.push_back({std::string(morph), low, colon == std::string_view::npos ? low : number(value.substr(colon + 1))});
                }
                if (any.empty()) all.pop_back();
            }
            if (all.empty()) out.pop_back();
        }
        return out.empty() ? std::nullopt : std::optional(std::move(out));
    }

    struct Target {
        std::string plugin;  // empty: any
        std::uint32_t form = 0;  // an NPC or leveled list of the plugin; 0: all
        std::optional<bool> female;
        std::string race;  // EditorID; empty: any
    };

    inline std::optional<Target> ParseTarget(std::string_view text) {
        const auto parts = Split(text, '|');
        if (parts.size() < 2) return std::nullopt;
        Target out;
        std::size_t next = 0;
        bool all = Lower(parts[next]) == "all";
        if (!all) {
            out.plugin = std::string(parts[next++]);
            if (out.plugin.size() > 260 || out.plugin.find_first_of("/\\:") != std::string::npos) return std::nullopt;
            all = Lower(parts[next]) == "all";
        }
        if (!all) {
            const auto [end, error] = std::from_chars(parts[next].data(), parts[next].data() + parts[next].size(), out.form, 16);
            if (error != std::errc{} || end != parts[next].data() + parts[next].size() || !out.form) return std::nullopt;
        }
        for (++next; next < parts.size(); ++next) {
            const auto word = Lower(parts[next]);
            if (word == "female" || word == "male") out.female = word == "female";
            else if (all && out.race.empty()) out.race = std::string(parts[next]);
            else return std::nullopt;
        }
        return out;
    }

    struct Assignment {
        Target target;
        Choice choice;
    };

    class Files {
    public:
        void ReadTemplates(std::string_view text) {
            for (const auto& [name, value] : Lines(text))
                if (auto parsed = ParseTemplate(value)) templates_.insert_or_assign(std::string(name), std::make_shared<const Template>(std::move(*parsed)));
        }

        void ReadAssignments(std::string_view text) {
            for (const auto& [name, value] : Lines(text)) {
                auto target = ParseTarget(name);
                if (!target) continue;
                Choice choice;
                for (const auto part : Split(value, ',')) {
                    std::vector<TemplateRef> any;
                    for (const auto one : Split(part, '|'))
                        if (const auto at = templates_.find(one); at != templates_.end()) any.push_back(at->second);
                    if (!any.empty()) choice.push_back(std::move(any));
                }
                if (!choice.empty()) assignments.push_back({std::move(*target), std::move(choice)});
            }
        }

        std::vector<Assignment> assignments;  // the last that matches counts

    private:
        ByName<TemplateRef> templates_;
    };

    inline ByName<float> Roll(const Choice& choice, Random random) {
        ByName<float> out;
        for (const auto& any : choice) {
            const auto& sets = *any[random.Below(any.size())];
            for (const auto& items : sets[random.Below(sets.size())]) {
                const auto& item = items[random.Below(items.size())];
                if (const float value = random.Between(item.low, item.high); value != 0) out[item.morph] = value;
            }
        }
        return out;
    }
}
