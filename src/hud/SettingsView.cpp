#include "hud/SettingsView.h"
#include "hud/ConfigRules.h"
#include "hud/EngineSettingsRules.h"
#include "hud/Style.h"
#include "hud/Keybinds.h"
#include "hud/UiText.h"
#include "fusionui/Common.h"
#include "fusionui/Settings.h"
#include "fusionui/modern/SkinWidgets.h"
#include "fusionui/modern/Theme.h"
#include "fusionui/modern/Widgets.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <format>
#include <imgui.h>
#include <unordered_map>
#include <utility>

namespace fusionhud::settingsview {
    namespace {
        namespace w = fusionui::modern::w;
        namespace theme = fusionui::modern::theme;

        std::string Fallback(const config::Setting& row) { return std::string(row.fallback); }

        bool Flag(const Document& document, const config::Setting& row) {
            return document.GetBool(std::string(row.section), std::string(row.key), row.fallback == "1");
        }

        // Keys carry their TOML type in their first letter: b bool, i int, f float, anything else text.
        void Set(Document& document, const std::string& section, const std::string& key, std::string_view value) {
            if (key.starts_with('b')) document.Set(section, key, value == "1");
            else if (key.starts_with('i')) document.Set(section, key, std::atoi(std::string(value).c_str()));
            else if (key.starts_with('f')) document.Set(section, key, std::strtod(std::string(value).c_str(), nullptr));
            else document.Set(section, key, std::string(value));
        }

        void Write(const Host& host, const config::Setting& row, const std::string& key, const std::string& value) {
            host.update([&](Document& document) {
                const std::string section(row.section);
                Set(document, section, key, value);
                if (const auto equals = row.selects.find('='); equals != std::string_view::npos)
                    Set(document, section, std::string(row.selects.substr(0, equals)), row.selects.substr(equals + 1));
            });
        }

        int Channel(std::string_view hex, int index) {
            int value{};
            if (hex.size() >= 6) std::from_chars(hex.data() + index * 2, hex.data() + index * 2 + 2, value, 16);
            return value;
        }

        bool On(const Document& document, const config::Feature& feature) {
            return feature.masters.empty() || std::ranges::any_of(feature.masters, [&](const config::Setting& row) { return Flag(document, row); });
        }

        std::optional<config::ForcedBy> ForcedOff(const config::Feature& feature, config::Presets presets) {
            for (const auto& row : feature.masters)
                if (const auto forced = config::ForcedValue(presets, row.section, row.key); forced && !forced->to.value) return forced->by;
            return std::nullopt;
        }

        const config::Setting* StandDownRow(const config::Feature& feature) {
            return feature.standDown.empty() ? nullptr : config::Find(feature.section, feature.standDown);
        }

        bool StoodDown(const Document& document, const config::Feature& feature) {
            const auto* row = StandDownRow(feature);
            return row && Flag(document, *row);
        }

        bool Restarts(const config::Feature& feature) {
            return std::ranges::any_of(feature.masters, [](const config::Setting& row) { return row.applies == config::Applies::Restart; });
        }

        std::string CategoryTitle(std::string_view id) {
            for (const auto& category : config::Categories())
                if (category.id == id) return category.title.Shown();
            return {};
        }

        bool Contains(std::string_view text, std::string_view word) {
            return !std::ranges::search(text, word, [](unsigned char a, unsigned char b) { return std::tolower(a) == std::tolower(b); }).empty();
        }

        bool Matches(std::string_view text, std::string_view query) {
            for (std::size_t at = 0; at < query.size();) {
                const auto end = std::min(query.find(' ', at), query.size());
                if (end > at && !Contains(text, query.substr(at, end - at))) return false;
                at = end + 1;
            }
            return true;
        }

        // "turn off the crosshair" asks for "crosshair".
        std::string WithoutFiller(std::string_view query) {
            static constexpr std::array<std::string_view, 18> kFiller{"hide", "show", "turn", "off", "on", "disable", "enable", "remove", "change",
                                                                      "set", "how", "to", "the", "my", "in", "of", "a", "option"};
            std::string out;
            for (std::size_t at = 0; at < query.size();) {
                const auto end = std::min(query.find(' ', at), query.size());
                const auto word = query.substr(at, end - at);
                const bool filler = std::ranges::any_of(kFiller, [&](std::string_view f) { return word.size() == f.size() && Contains(word, f); });
                if (!word.empty() && !filler) out += (out.empty() ? "" : " ") + std::string(word);
                at = end + 1;
            }
            return out;
        }

        // The shown words, the English ones (players search what they read online) and what else players call it.
        std::string SearchText(const config::Words& name, const config::Words& help, std::string_view words) {
            auto text = std::format("{} {} {} {} {}", name.Shown(), help.Shown(), std::string_view(name), std::string_view(help), words);
            if (Contains(text, "color")) text += " colour colours";
            return text;
        }

        std::string RowText(const config::Setting& row) {
            return SearchText(row.label, row.help, config::SearchWords(std::format("{}/{}", row.section, row.key)));
        }

        std::string RowText(const config::Feature& feature, std::string_view group, const config::Setting& row) {
            return std::format("{} {} {} {}", feature.name.Shown(), std::string_view(feature.name), group, RowText(row));
        }

        std::string FeatureText(const config::Feature& feature) {
            return SearchText(feature.name, feature.summary, config::SearchWords(feature.id)) + ' ' + CategoryTitle(feature.category);
        }

        std::string EngineText(std::string_view label, std::string_view help) {
            return std::format("{} {} {} {}", enginesettings::Shown(label), label, help.empty() ? std::string{} : enginesettings::Shown(help),
                               config::SearchWords(label));
        }

        int CategoryIndex(std::string_view id) {
            const auto categories = config::Categories();
            for (std::size_t i = 0; i < categories.size(); ++i)
                if (categories[i].id == id) return static_cast<int>(i);
            return -1;
        }

        std::string FeatureNames(std::string_view category) {
            std::string names;
            for (const auto& feature : config::Features())
                if (feature.category == category) names += (names.empty() ? "" : ", ") + feature.name.Shown();
            return names;
        }

        // Players switch looks often, so these list every choice as a button where w::Segmented would be a dropdown.
        bool OneClick(const config::Setting& row) { return row.section == "General" && (row.key == "sStyle" || row.key == "sColorScheme"); }

        int ButtonChoice(const std::vector<const char*>& labels, int selected) {
            namespace skin = w::skin;
            const float gap = w::Gaps().button;
            int clicked = -1;
            // Skinned buttons are shorter than a row's name line.
            float top = ImGui::GetCursorPosY() + (skin::Active() ? std::max(0.0F, (ImGui::GetFrameHeight() - skin::S(22)) / 2) : 0);
            for (int i = 0; i < static_cast<int>(labels.size()); ++i) {
                const char* label = labels[static_cast<std::size_t>(i)];
                const float width = skin::Active() ? skin::ButtonWidth(label) : ImGui::CalcTextSize(label).x + ImGui::GetStyle().FramePadding.x * 2;
                if (i > 0) {
                    ImGui::SameLine(0, gap);
                    if (ImGui::GetContentRegionAvail().x < width) {
                        ImGui::NewLine();
                        top = ImGui::GetCursorPosY();
                    }
                }
                ImGui::SetCursorPosY(top);
                ImGui::PushID(i);
                if (i == selected ? w::Primary(label) : w::Button(label)) clicked = i;
                ImGui::PopID();
            }
            return clicked;
        }

        // FusionUI.toml [Style] font keys: Fusion Framework draws and saves them, the same picker as Fusion Settings → Style.
        std::string FontText() {
            return fusionhud::i18n::Text("$FusionHUD_OptFont", "Fonts") + ' ' +
                   fusionhud::i18n::Text("$FusionHUD_OptFont_Help",
                                         "Fonts of every Fusion window, this HUD included: text, headings and terminals, from the fonts Fusion ships or your own in Data/Interface/Fusion/Fonts. Restart the game to see a new font.");
        }

        // [General] rows on the overview; the others are on Look & Colors.
        bool OnOverview(std::string_view key) { return key == "sElements" || key == "bFallout76Only" || key == "hud.layout"; }

        bool Changed(const Document& document, const config::Setting& row) {
            const std::string section(row.section), key(row.key);
            switch (row.kind) {
            case config::Kind::Toggle: return Flag(document, row) != (row.fallback == "1");
            case config::Kind::Int: return document.GetInt(section, key, std::atoi(row.fallback.data())) != std::atoi(row.fallback.data());
            case config::Kind::Float: {
                const double fallback = std::strtod(row.fallback.data(), nullptr);
                return std::abs(document.GetFloat(section, key, fallback) - fallback) > 0.001;
            }
            case config::Kind::Choice:
                if (key.starts_with('i')) return document.GetInt(section, key, std::atoi(row.fallback.data())) != std::atoi(row.fallback.data());
                return document.GetString(section, key, Fallback(row)) != row.fallback;
            case config::Kind::Text:
            case config::Kind::ColorSet:
            case config::Kind::IconSource:
            case config::Kind::Highlight: return document.GetString(section, key, Fallback(row)) != row.fallback;
            case config::Kind::Color:
                for (int i = 0; i < 3; ++i)
                    if (const auto value = Channel(row.fallback, i); document.GetInt(section, key + "RGB"[i], value) != value) return true;
                return false;
            default: return false;
            }
        }

        std::string FocusId(std::string_view section, std::string_view key) { return std::format("{}/{}", section, key); }

        std::optional<enginesettings::Row> GameOff(const Host& host, const config::Feature& feature) {
            auto row = !feature.gameSwitch.empty() && host.engineRow ? host.engineRow(feature.gameSwitch) : std::nullopt;
            return row && row->selected == 0 ? std::move(row) : std::nullopt;
        }

        void EngineUnsaved(const Host& host) {
            const auto file = host.engineUnsaved ? host.engineUnsaved() : std::string{};
            if (file.empty()) return;
            w::Callout(std::vformat(fusionhud::i18n::Text("$FusionHUD_OptIniNotSaved",
                                                          "Windows did not let Fusion HUD save to {}, so your change lasts only until you quit. If that file is Read-only, clear the box in its Properties."),
                                    std::make_format_args(file)),
                       w::Tone::Warn);
        }

        // A row of the game's own Settings, edited in place: the saved value is the only state, so the two always agree.
        void EngineRow(const Host& host, std::string_view label) {
            const auto row = host.engineRow ? host.engineRow(label) : std::nullopt;
            if (!row) return;
            const auto& [definition, selected] = *row;
            ImGui::PushID(definition.label.data(), definition.label.data() + definition.label.size());
            w::BeginRow(enginesettings::Shown(definition.label));
            if (definition.control == enginesettings::Control::Checkbox) {
                bool on = selected == 1;
                if (w::Switch("##engine", on)) host.engineApply(definition.choices[on ? 0 : 1], true);
            } else {
                std::vector<std::string> names;
                for (const auto& choice : definition.choices) names.push_back(enginesettings::Shown(choice.label));
                std::vector<const char*> labels;
                for (const auto& name : names) labels.push_back(name.c_str());
                if (const int picked = w::Segmented("##engine", labels, static_cast<int>(selected)); picked >= 0 && static_cast<std::size_t>(picked) != selected)
                    host.engineApply(definition.choices[static_cast<std::size_t>(picked)], true);
            }
            w::EndRow(definition.help.empty() ? std::string{} : enginesettings::Shown(definition.help));
            ImGui::PopID();
        }

        // A drag in a picker shows its color this often, in seconds.
        constexpr double kLive = 0.1;

        // A picker over an engine colour: a drag shows as it goes and is saved once the mouse is up, then held for a second while
        // the game thread writes it, so the picker does not snap back to the old value in between.
        void EngineColorRow(const Host& host, const enginesettings::ColorTarget& target, const std::function<void()>& openScheme) {
            const auto current = host.engineColor ? host.engineColor(target) : std::nullopt;
            if (!current) return;
            struct Edit {
                std::array<float, 3> rgb;
                bool dragging{};
                double until{};
            };
            static std::unordered_map<std::string_view, Edit> edits;
            auto rgb = *current;
            if (const auto found = edits.find(target.label); found != edits.end()) {
                if (found->second.dragging || ImGui::GetTime() < found->second.until) rgb = found->second.rgb;
                else edits.erase(found);
            }
            const bool hud = target.label == enginesettings::kColors.front().label;
            ImGui::PushID(target.label.data(), target.label.data() + target.label.size());
            if (hud && host.hudColorIgnored && host.hudColorIgnored()) {
                w::Callout(fusionhud::i18n::Text("$FusionHUD_OptHudColorIgnored",
                                           "Color Scheme is Fallout 76 or Starfield, or a Custom one with its own Main color, so Fusion HUD ignores this color. Set Color Scheme to HUD or Dark to use it."),
                           w::Tone::Warn);
                if (w::Button((fusionhud::i18n::Text("$FusionHUD_OptSetColorScheme", "Set Color Scheme") + " \xE2\x80\xBA").c_str())) openScheme();
            }
            w::BeginRow(enginesettings::Shown(target.label));
            const bool edited = w::ColorChooser("##engineColor", rgb, target.fallback, !hud);
            w::EndRow();
            if (edited) {
                auto& edit = edits[target.label];
                edit.rgb = rgb;
                if (!std::exchange(edit.dragging, true)) edit.until = 0;
            }
            if (const auto found = edits.find(target.label); found != edits.end() && found->second.dragging) {
                auto& edit = found->second;
                const bool released = !ImGui::IsMouseDown(ImGuiMouseButton_Left);
                if (released || ImGui::GetTime() >= edit.until) {
                    host.engineApply(enginesettings::ColorChoice(target, edit.rgb), released);
                    edit.dragging = !released;
                    edit.until = ImGui::GetTime() + (released ? 1.0 : kLive);
                }
            }
            ImGui::PopID();
        }

        void HighlightRow(const Host& host, const Document& document, const config::Setting& row, const std::string& label) {
            namespace fo76 = fusionui::fo76::theme;
            const std::string key(row.key), section(row.section);
            const ImU32 custom = style::ParseHighlight(document.GetString(section, key, std::string(row.fallback)));
            const auto hudRgb = host.engineColor ? host.engineColor(enginesettings::kColors.front()) : std::nullopt;
            const auto rgb = hudRgb.value_or(enginesettings::kColors.front().fallback);
            const ImU32 hud = IM_COL32(std::lround(rgb[0] * 255), std::lround(rgb[1] * 255), std::lround(rgb[2] * 255), 255);
            const ImU32 automatic =
                fo76::SchemeInk(style::ParseColorScheme(document.GetString("General", "sColorScheme", "hud")), fo76::Gold, hud);
            const auto toFloats = [](ImU32 c) {
                return std::array<float, 3>{static_cast<float>(c >> IM_COL32_R_SHIFT & 0xFF) / 255.0F,
                                            static_cast<float>(c >> IM_COL32_G_SHIFT & 0xFF) / 255.0F,
                                            static_cast<float>(c >> IM_COL32_B_SHIFT & 0xFF) / 255.0F};
            };
            const auto hex = [](const std::array<float, 3>& c) {
                const auto byte = [](float x) { return static_cast<int>(std::lround(std::clamp(x, 0.0F, 1.0F) * 255.0F)); };
                return std::format("{:02X}{:02X}{:02X}", byte(c[0]), byte(c[1]), byte(c[2]));
            };
            w::BeginRow(label, custom != 0);
            const auto automaticName = fusionhud::i18n::Text("$FusionHUD_OptAutomatic", "Automatic");
            const auto customName = fusionhud::i18n::Text("$FusionHUD_OptCustom", "Custom");
            const char* modes[] = {automaticName.c_str(), customName.c_str()};
            if (const int picked = w::Segmented("##highlightMode", modes, custom ? 1 : 0); picked >= 0 && (picked == 1) != (custom != 0))
                Write(host, row, key, picked == 1 ? hex(toFloats(automatic)) : "auto");
            static std::optional<std::array<float, 3>> dragging;
            static double next = 0;
            auto shown = dragging.value_or(toFloats(custom ? custom : automatic));
            if (w::ColorChooser("##highlight", shown, toFloats(automatic), false)) dragging = shown;
            const bool released = !ImGui::IsMouseDown(ImGuiMouseButton_Left);
            if (dragging && (released || ImGui::GetTime() >= next)) {
                if (const auto value = hex(*dragging); value != document.GetString(section, key, "")) Write(host, row, key, value);
                next = ImGui::GetTime() + kLive;
                if (released) dragging.reset();
            }
            w::EndRow(row.help.Shown());
        }

        void ColorSetRow(const Host& host, const Document& document, const config::Setting& row, const std::string& label) {
            const std::string key(row.key), section(row.section);
            const auto current = document.GetString(section, key, Fallback(row));
            w::BeginRow(label, current != Fallback(row));
            ImGui::SetNextItemWidth(std::min(ImGui::GetContentRegionAvail().x, theme::Px(480)));
            if (ImGui::BeginCombo("##colorset", current.c_str())) {
                for (const auto& name : host.colorSets())
                    if (ImGui::Selectable(name.c_str(), name == current)) Write(host, row, key, name);
                ImGui::EndCombo();
            }
            w::EndRow(row.help.Shown());
        }

        void IconSourceRow(const Host& host, const Document& document, const config::Setting& row, const std::string& label) {
            const std::string key(row.key), section(row.section);
            const auto current = document.GetString(section, key, Fallback(row));
            std::vector<std::pair<std::string, std::string>> choices{{"auto", i18n::Text("$FusionHUD_OptInstalledLibraries", "Installed Libraries")}};
            if (host.iconLibraries)
                for (auto& name : host.iconLibraries()) choices.emplace_back(name, name);
            const auto shown = std::ranges::find(choices, current, &std::pair<std::string, std::string>::first);
            w::BeginRow(label, current != Fallback(row));
            ImGui::SetNextItemWidth(std::min(ImGui::GetContentRegionAvail().x, theme::Px(480)));
            if (ImGui::BeginCombo("##iconsource", shown != choices.end() ? shown->second.c_str() : current.c_str())) {
                for (const auto& [value, name] : choices)
                    if (ImGui::Selectable(name.c_str(), value == current)) Write(host, row, key, value);
                ImGui::EndCombo();
            }
            w::EndRow(row.help.Shown());
        }

        void SetFeature(const Host& host, const config::Feature& feature, bool on) {
            host.update([&](Document& document) {
                for (const auto& row : feature.masters) document.Set(std::string(row.section), std::string(row.key), on);
            });
        }
    }

    void View::ShowPage(int category, const config::Feature* feature) {
        if (category != category_ || feature != feature_ || query_[0]) resetScroll_ = true;
        category_ = category;
        feature_ = feature;
        query_[0] = '\0';
        focus_.clear();
    }

    void View::OpenFeature(std::string_view id, std::string_view section, std::string_view key) {
        const config::Feature* found{};
        for (const auto& feature : config::Features())
            if (feature.id == id) found = &feature;
        ShowPage(found ? CategoryIndex(found->category) : -1, found);
        focus_ = key.empty() ? std::string{} : FocusId(section, key);
        scrollToFocus_ = true;
        flash_ = 2.0F;
    }

    void View::OpenGlobal(std::string_view key) {
        OpenFeature({}, key.find('.') == std::string_view::npos ? "General" : "", key);
        if (!OnOverview(key)) category_ = CategoryIndex("look");
    }

    bool View::Focused(std::string_view section, std::string_view key) const { return flash_ > 0 && focus_ == FocusId(section, key); }

    std::vector<fusionui::SettingsEntry> SettingsIndex() {
        std::vector<fusionui::SettingsEntry> entries;
        const auto add = [&](const config::Setting& row, std::string_view where, std::string_view feature) {
            if (row.label.empty()) return;
            entries.push_back({row.label.Shown(), std::string(where), RowText(row), std::format("{}|{}|{}", feature, row.section, row.key)});
        };
        const auto look = CategoryTitle("look");
        for (const auto& row : config::Globals()) add(row, look, "");
        // A game setting or color has no feature: its page is "#<category>".
        const auto engine = [&](std::string_view label, std::string_view where, std::string_view page) {
            entries.push_back({enginesettings::Shown(label), std::string(where), EngineText(label, {}), std::string(page)});
        };
        for (const auto& target : enginesettings::kColors) {
            const auto name = std::format("{}: {}", fusionhud::i18n::Text("$FusionHUD_OptInterfaceColors", "Interface Colors"), enginesettings::Shown(target.label));
            entries.push_back({name, look, std::format("{} color colour", target.label), "#look||"});
        }
        entries.push_back({fusionhud::i18n::Text("$FusionHUD_OptFont", "Fonts"), look, FontText(), "#look||"});
        for (const auto& category : config::Categories())
            for (const auto label : category.engineRows) engine(label, category.title.Shown(), std::format("#{}||", category.id));
        for (const auto& feature : config::Features()) {
            const auto name = feature.name.Shown();
            entries.push_back({name, CategoryTitle(feature.category), FeatureText(feature), std::format("{}||", feature.id)});
            for (const auto label : feature.engineRows) engine(label, name, std::format("{}||", feature.id));
            for (const auto& row : feature.masters) add(row, name, feature.id);
            for (const auto& group : feature.groups)
                for (const auto& row : group.settings) add(row, name, feature.id);
        }
        return entries;
    }

    void View::OpenSearchTarget(std::string_view page) {
        const auto first = page.find('|'), second = page.find('|', first + 1);
        if (first == std::string_view::npos || second == std::string_view::npos) return;
        const auto feature = page.substr(0, first);
        query_[0] = '\0';
        if (feature.starts_with('#')) ShowPage(CategoryIndex(feature.substr(1)), nullptr);
        else if (feature.empty()) OpenGlobal(page.substr(second + 1));
        else OpenFeature(feature, page.substr(first + 1, second - first - 1), page.substr(second + 1));
    }

    void View::SetQuery(std::string_view query) {
        const auto size = std::min(query.size(), sizeof(query_) - 1);
        std::copy_n(query.data(), size, query_);
        query_[size] = '\0';
        resetScroll_ = true;
    }

    void View::DrawNavigation() {
        namespace sk = w::skin;
        const bool searching = query_[0] != '\0';
        if (w::NavigationItem("##overview", fusionhud::i18n::Text("$FusionHUD_OptOverview", "Overview").c_str(), "\xEF\x80\x95", !searching && !feature_ && category_ < 0)) ShowPage(-1, nullptr);
        const auto categories = config::Categories();
        for (std::size_t i = 0; i < categories.size(); ++i) {
            const auto& category = categories[i];
            const int index = static_cast<int>(i);
            // One page shows its features at a time, so every name is at most two clicks away and the list stays short.
            const bool open = !searching && category_ == index;
            const bool selected = open && !feature_;
            ImGui::PushID(index);
            if (w::NavigationItem("##category", category.title.Shown().c_str(), category.icon.data(), selected)) ShowPage(index, nullptr);
            if (std::ranges::any_of(config::Features(), [&](const auto& feature) { return feature.category == category.id; })) {
                const auto min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
                auto* list = ImGui::GetWindowDrawList();
                const float y = (min.y + max.y) / 2;
                if (sk::Active()) {
                    sk::Caret(list, min.x + sk::S(sk::kNavCaretX), y, open, selected ? sk::P().inkOnSel : sk::P().text, false);
                } else {
                    const float size = theme::Px(theme::BodySize) * 0.8F;
                    list->AddText(theme::CurrentFonts().body, size, {max.x - theme::Px(22), y - size / 2}, selected ? theme::SelectionText() : theme::Muted,
                                  open ? fusionui::modern::icon::Down : fusionui::modern::icon::Right);
                }
            }
            if (open) {
                w::BeginNavigationPages();
                for (const auto& feature : config::Features()) {
                    if (feature.category != category.id) continue;
                    ImGui::PushID(feature.id.data(), feature.id.data() + feature.id.size());
                    if (w::NavigationItem("##feature", feature.name.Shown().c_str(), nullptr, feature_ == &feature)) ShowPage(index, &feature);
                    ImGui::PopID();
                }
                w::EndNavigationPages();
            }
            ImGui::PopID();
        }
    }

    void View::Draw(const Host& host) {
        theme::SyncColors();
        flash_ = std::max(0.0F, flash_ - ImGui::GetIO().DeltaTime);
        const int pages = static_cast<int>(config::Categories().size()) + 1;
        if (!ImGui::GetIO().WantTextInput && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) {
            if (ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false)) ShowPage((category_ + 2) % pages - 1, nullptr);
            if (ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false)) ShowPage((category_ + pages) % pages - 1, nullptr);
        }
        activeSlider_.clear();
        ImGui::SetCursorPos({theme::Px(24), theme::Px(20)});
        ImGui::BeginChild("fusionHudSettings", {-theme::Px(24), -theme::Px(16)});
        w::ScrollbarGap();
        if (std::exchange(resetScroll_, false)) ImGui::SetScrollY(0);
        const auto shared = host.load();
        const auto& document = *shared;
        if (query_[0]) DrawSearch(host, document);
        else if (feature_) DrawFeaturePage(host, document, *feature_);
        else if (category_ >= 0) DrawCategory(host, document, config::Categories()[static_cast<std::size_t>(category_)]);
        else DrawOverview(host, document);
        ImGui::EndChild();
        held_.Release(activeSlider_);
    }

    void View::DrawOverview(const Host& host, const Document& document) {
        const auto categories = config::Categories();
        const auto hints = config::Presets::From(document);
        const auto row = [&](std::string_view section, std::string_view key) {
            if (const auto* found = config::Find(section, key)) Row(host, document, *found, hints);
        };
        {
            w::Title("Fusion HUD");
            w::Heading(fusionhud::i18n::Text("$FusionHUD_OptBasics", "Basics"));
            row("General", "sElements");
            if (hints.elements == config::Elements::Hud)
                w::Callout(fusionhud::i18n::Text("$FusionHUD_OptHudOnlyCallout",
                                           "HUD Only is on: menus and the Pip-Boy are Fallout 4's own, and every feature marked \"Off: HUD Only\" stays off until Fusion HUD Elements is On again. Its switch keeps your choice for then."),
                           w::Tone::Warn);
            else if (hints.elements == config::Elements::Hints)
                w::Callout(fusionhud::i18n::Text("$FusionHUD_OptHintsOnlyCallout",
                                           "Pip-Boy Hotkey Hints Only is on: every feature marked \"Off: Hints Only\" stays off until Fusion HUD Elements is On again. Its switch keeps your choice for then."),
                           w::Tone::Warn);
            else if (hints.elements == config::Elements::Off)
                w::Callout(fusionhud::i18n::Text("$FusionHUD_OptHudOffCallout",
                                           "Fusion HUD is Off: it draws nothing, not even the Pip-Boy hotkey hints, and every feature marked \"Off: Fusion HUD Off\" stays off until Fusion HUD Elements is On again. Each switch keeps your choice."),
                           w::Tone::Warn);
            row("General", "bFallout76Only");
            row("General", "sStyle");
            row("General", "sColorScheme");
            if (document.GetString("General", "sColorScheme", "hud") == fusionui::uicolors::kSchemeName &&
                w::Button((fusionhud::i18n::Text("$FusionHUD_OptSetColorScheme", "Set Color Scheme") + " \xE2\x80\xBA").c_str()))
                OpenGlobal("sColorScheme");
            row("ContextualHUD", "bEnabled");
            row("", "hud.layout");
        }
        const float width = ImGui::GetContentRegionAvail().x;
        w::Heading(fusionhud::i18n::Text("$FusionHUD_OptAllSettings", "All Settings"));
        const float gap = w::Gaps().tile;
        const int columns = width > theme::Px(1100) ? 3 : width > theme::Px(760) ? 2 : 1;
        const float tile = (width - gap * static_cast<float>(columns - 1)) / static_cast<float>(columns);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {gap, gap});
        for (int i = 0; i < static_cast<int>(categories.size()); ++i) {
            const auto& category = categories[static_cast<std::size_t>(i)];
            if (i % columns) ImGui::SameLine();
            ImGui::PushID(i);
            auto what = FeatureNames(category.id);
            if (what.empty())
                for (const auto& setting : config::Globals())
                    if (!OnOverview(setting.key)) what += (what.empty() ? "" : ", ") + setting.label.Shown();
            if (w::Tile("##tile", category.icon.data(), category.title.Shown(), what, {}, tile)) ShowPage(i, nullptr);
            ImGui::PopID();
        }
        ImGui::PopStyleVar();
    }

    void View::DrawCategory(const Host& host, const Document& document, const config::Category& category) {
        w::Title(category.title.Shown());
        if (category.engineColors || !category.engineRows.empty()) EngineUnsaved(host);
        w::SectionBreak();
        const bool look = std::ranges::none_of(config::Features(), [&](const auto& feature) { return feature.category == category.id; });
        if (look)
            for (const auto& row : config::Globals())
                if (!OnOverview(row.key)) Rows(host, document, {&row, 1}, config::Presets::From(document));
        if (look) fusionui::common::FontPicker();
        for (const auto label : category.engineRows) EngineRow(host, label);
        for (const auto& feature : config::Features())
            if (feature.category == category.id) FeatureRow(host, document, feature);
        if (!category.engineColors || !host.engineColor) return;
        w::Heading(fusionhud::i18n::Text("$FusionHUD_OptInterfaceColors", "Interface Colors"));
        w::Muted(fusionhud::i18n::Text("$FusionHUD_OptInterfaceColorsIntro",
                                 "The game's own colours. The HUD changes at once; the Pip-Boy and mod menus the next time they open."));
        for (const auto& target : enginesettings::kColors) {
            EngineColorRow(host, target, [this] { OpenGlobal("sColorScheme"); });
            if (&target == &enginesettings::kColors.front())
                if (const auto* highlight = config::Find("General", "sHighlightColor")) Row(host, document, *highlight, config::Presets::From(document));
        }
    }

    void View::FeatureRow(const Host& host, const Document& document, const config::Feature& feature) {
        const bool on = On(document, feature);
        const auto status = [&] {
            const auto presets = config::Presets::From(document);
            if (const auto by = ForcedOff(feature, presets)) {
                const auto why = config::PresetName(presets, *by);
                w::Badge(std::vformat(fusionhud::i18n::Text("$FusionHUD_OptOffBecause", "Off: {}"), std::make_format_args(why)), w::Tone::Warn);
            } else if (GameOff(host, feature) || StoodDown(document, feature)) {
                w::Badge(std::vformat(fusionhud::i18n::Text("$FusionHUD_OptOffBecause", "Off: {}"), std::make_format_args("Fallout 4")), w::Tone::Warn);
            } else if (Restarts(feature)) {
                w::Badge(fusionhud::i18n::Text("$FusionHUD_OptRestart", "Restart"), w::Tone::Neutral);
            }
        };
        const auto help = feature.masters.size() > 1
                              ? fusionhud::i18n::Text("$FusionHUD_OptSwitchesEveryPart", "Switches every part on or off; pick parts on its page.")
                              : std::string{};
        const auto row = w::LinkRow(std::string(feature.id).c_str(), feature.name.Shown(), feature.summary.Shown(),
                                    feature.masters.empty() ? nullptr : &on, true, status, help);
        if (row.opened) ShowPage(CategoryIndex(feature.category), &feature);
        if (row.switched) SetFeature(host, feature, !on);
    }

    void View::DrawFeaturePage(const Host& host, const Document& document, const config::Feature& feature) {
        if (w::Button(("\xE2\x80\xB9 " + CategoryTitle(feature.category)).c_str())) {
            ShowPage(CategoryIndex(feature.category), nullptr);
            return;
        }
        const auto name = feature.name.Shown();
        w::Title(name);
        w::Muted(feature.summary.Shown());
        const auto hints = config::Presets::From(document);
        if (const auto by = ForcedOff(feature, hints))
            w::Callout(*by == config::ForcedBy::Fallout76Only
                           ? fusionhud::i18n::Text("$FusionHUD_OptFeatureOffFallout76Only",
                                             "Fallout 76 Features Only switches this feature off; these settings apply once it is off.")
                       : hints.elements == config::Elements::Hud
                           ? fusionhud::i18n::Text("$FusionHUD_OptFeatureOffHudOnly",
                                             "HUD Only switches this feature off; these settings apply once Fusion HUD Elements is On.")
                       : hints.elements == config::Elements::Off
                           ? fusionhud::i18n::Text("$FusionHUD_OptFeatureOffHudOff",
                                             "Fusion HUD is Off, so this feature is off; these settings apply once Fusion HUD Elements is On.")
                           : fusionhud::i18n::Text("$FusionHUD_OptFeatureOffHintsOnly",
                                             "Pip-Boy Hotkey Hints Only switches this feature off; these settings apply once Fusion HUD Elements is On."),
                       w::Tone::Warn);
        if (const auto off = GameOff(host, feature)) {
            w::Callout(fusionhud::i18n::Text("$FusionHUD_OptGameSwitchOff", "This is switched off in Fallout 4's own settings, so Fusion HUD hides it too."),
                       w::Tone::Warn);
            if (w::Button(fusionhud::i18n::Text("$FusionHUD_OptGameSwitchTurnOn", "Turn On in Fallout 4").c_str()))
                host.engineApply(off->definition.choices[1], true);
        }
        w::SectionBreak();
        const auto* standDown = StandDownRow(feature);
        if (standDown) {
            Rows(host, document, {standDown, 1}, hints);
            if (Flag(document, *standDown)) return;
        }
        Rows(host, document, feature.masters, hints);
        const bool on = On(document, feature);
        // A row that a search result opened shows even while its feature is off.
        const auto shown = [&](const config::Group& group) {
            return on || group.independent || std::ranges::any_of(group.settings, [&](const auto& row) { return focus_ == FocusId(row.section, row.key); });
        };
        const auto switched = feature.masters.size() == 1 ? feature.masters.front().label.Shown() : name;
        if (!std::ranges::all_of(feature.groups, shown))
            w::Callout(std::vformat(fusionhud::i18n::Text("$FusionHUD_OptSwitchOnForMore", "{} is off. Switch it on to see all of its settings."),
                                    std::make_format_args(switched)),
                       w::Tone::Neutral);
        for (const auto& group : feature.groups) {
            if (!shown(group) || (standDown && group.settings.data() == standDown)) continue;
            w::Heading(group.title.Shown());
            Rows(host, document, group.settings, hints);
        }
        if (feature.id == "hud-widgets") DrawHudWidgets(host, document);
        if (!feature.engineRows.empty()) {
            EngineUnsaved(host);
            w::Heading(fusionhud::i18n::Text("$FusionHUD_OptInGameSettings", "In the game's Settings"));
            w::Muted(fusionhud::i18n::Text("$FusionHUD_OptInGameSettingsIntro", "Also in the game's own Settings menu; both change the same setting."));
            for (const auto label : feature.engineRows) EngineRow(host, label);
        }
    }

    void View::DrawHudWidgets(const Host& host, const Document& document) {
        const auto widgets = host.hudWidgets ? host.hudWidgets() : std::vector<hudwidgets::Widget>{};
        if (widgets.empty()) {
            w::EmptyState(fusionhud::i18n::Text("$FusionHUD_OptHudWidgetsNone", "No widgets are loaded. Load a save with a mod that uses HUDFramework."));
            return;
        }
        // The HUD is hidden behind this window, so a small screen shows where each widget is.
        const float width = std::min(ImGui::GetContentRegionAvail().x, theme::Px(380)), unit = width / hudwidgets::kMaxX;
        const auto at = ImGui::GetCursorScreenPos();
        const ImVec2 end{at.x + width, at.y + hudwidgets::kMaxY * unit};
        ImGui::Dummy({width, end.y - at.y});
        auto* list = ImGui::GetWindowDrawList();
        list->PushClipRect(at, end, true);
        for (const auto& widget : widgets) {
            const ImVec2 min{at.x + widget.x * unit, at.y + widget.y * unit};
            const ImU32 ink = hudwidgets::LookOf(document, widget.file).hidden ? ImGui::GetColorU32(ImGuiCol_TextDisabled) : ImGui::GetColorU32(ImGuiCol_Text);
            list->AddRect(min, {min.x + std::max(widget.width * unit, theme::Px(4)), min.y + std::max(widget.height * unit, theme::Px(4))}, ink);
            list->AddText({min.x + theme::Px(4), min.y + theme::Px(2)}, ink, widget.file.c_str());
        }
        list->PopClipRect();
        list->AddRect(at, end, ImGui::GetColorU32(ImGuiCol_TextDisabled));
        for (const auto& widget : widgets) {
            const auto& file = widget.file;
            const auto look = hudwidgets::LookOf(document, file);
            const auto edit = [&host, file](const std::function<void(hudwidgets::Look&)>& change) {
                host.update([&](Document& saved) {
                    auto changed = hudwidgets::LookOf(saved, file);
                    change(changed);
                    hudwidgets::SetLook(saved, file, changed);
                });
            };
            const auto slider = [&](const char* id, const std::string& label, int hudwidgets::Look::*field, int low, int high, const char* format) {
                const auto key = FocusId(file, id);
                const auto held = held_.Held(key);
                int value = held ? std::atoi(held->c_str()) : look.*field;
                w::BeginRow(label, look.*field != hudwidgets::Look{}.*field);
                if (w::SliderInt(id, value, low, high, format))
                    held_.Hold(key, std::to_string(value), [edit, field](const std::string& v) {
                        edit([&](hudwidgets::Look& changed) { changed.*field = std::atoi(v.c_str()); });
                    });
                if (ImGui::IsItemActive()) activeSlider_ = key;
                w::EndRow();
            };
            ImGui::PushID(file.c_str());
            w::Heading(file);
            w::BeginRow(fusionhud::i18n::Text("$FusionHUD_LayerShow", "Show"), look.hidden);
            if (w::Switch("##show", !look.hidden)) edit([](hudwidgets::Look& changed) { changed.hidden = !changed.hidden; });
            w::EndRow();
            slider("##x", fusionhud::i18n::Text("$FusionHUD_OptHudWidgetX", "Move Left / Right"), &hudwidgets::Look::x, -hudwidgets::kMaxX, hudwidgets::kMaxX, "%d");
            slider("##y", fusionhud::i18n::Text("$FusionHUD_OptHudWidgetY", "Move Up / Down"), &hudwidgets::Look::y, -hudwidgets::kMaxY, hudwidgets::kMaxY, "%d");
            slider("##size", fusionhud::i18n::Text("$FusionHUD_OptHudWidgetSize", "Size"), &hudwidgets::Look::percent, hudwidgets::kMinPercent, hudwidgets::kMaxPercent, "%d%%");
            if (w::Button(fusionhud::i18n::Text("$FusionHUD_Reset", "Reset").c_str(), look != hudwidgets::Look{})) edit([](hudwidgets::Look& changed) { changed = {}; });
            ImGui::PopID();
        }
    }

    void View::DrawSearch(const Host& host, const Document& document) {
        w::Title(fusionhud::i18n::Text("$FusionHUD_OptSearchResults", "Search Results"));
        if (DrawMatches(host, document, query_)) return;
        if (const auto query = WithoutFiller(query_); !query.empty() && query != query_ && DrawMatches(host, document, query)) return;
        w::EmptyState(fusionhud::i18n::Text("$FusionHUD_OptNoMatches", "No feature or setting matches. Try fewer words."));
    }

    bool View::DrawMatches(const Host& host, const Document& document, std::string_view query) {
        const auto hints = config::Presets::From(document);
        bool any = false;
        std::vector<const config::Setting*> globals;
        for (const auto& row : config::Globals())
            if (Matches(CategoryTitle("look") + ' ' + RowText(row), query)) globals.push_back(&row);
        if (!globals.empty()) {
            any = true;
            w::Heading(CategoryTitle("look"));
            for (const auto* row : globals) Row(host, document, *row, hints);
        }
        if (Matches(FontText(), query)) {
            any = true;
            fusionui::common::FontPicker();
        }
        for (const auto& feature : config::Features()) {
            std::vector<std::pair<const config::Setting*, std::string>> hits;
            for (const auto& row : feature.masters)
                if (feature.masters.size() > 1 && Matches(RowText(feature, "", row), query)) hits.emplace_back(&row, "");
            for (const auto& group : feature.groups) {
                const auto title = group.title.Shown();
                for (const auto& row : group.settings)
                    if (row.kind != config::Kind::Link && Matches(RowText(feature, title, row), query)) hits.emplace_back(&row, title);
            }
            const bool named = Matches(FeatureText(feature), query);
            if (!named && hits.empty()) continue;
            any = true;
            FeatureRow(host, document, feature);
            ImGui::Indent(w::Gaps().indent);
            for (const auto& [row, group] : hits) {
                ImGui::PushID(row);
                const auto label = row->label.Shown();
                const auto text = group.empty() ? std::format("\xE2\x86\x92 {}", label) : std::format("\xE2\x86\x92 {} \xC2\xB7 {}", label, group);
                if (ImGui::Selectable(text.c_str(), false)) OpenFeature(feature.id, row->section, row->key);
                if (!row->help.empty() && ImGui::IsItemHovered()) w::Tooltip(row->help.Shown().c_str());
                ImGui::PopID();
            }
            ImGui::Unindent(w::Gaps().indent);
        }
        const auto engineHit = [&](const std::string& owner, std::string_view label) {
            const auto row = host.engineRow ? host.engineRow(label) : std::nullopt;
            if (!row || !Matches(owner + ' ' + EngineText(label, row->definition.help), query))
                return;
            any = true;
            w::Heading(owner);
            EngineRow(host, label);
        };
        for (const auto& category : config::Categories())
            for (const auto label : category.engineRows) engineHit(category.title.Shown(), label);
        for (const auto& feature : config::Features())
            for (const auto label : feature.engineRows) engineHit(feature.name.Shown(), label);
        bool colorHeading = false;
        const auto colors = fusionhud::i18n::Text("$FusionHUD_OptInterfaceColors", "Interface Colors");
        for (const auto& target : enginesettings::kColors) {
            if (!host.engineColor || !Matches(std::format("{} {} color colour", colors, enginesettings::Shown(target.label)), query)) continue;
            any = true;
            if (!std::exchange(colorHeading, true)) w::Heading(colors);
            EngineColorRow(host, target, [this] { OpenGlobal("sColorScheme"); });
        }
        return any;
    }

    void View::Rows(const Host& host, const Document& document, std::span<const config::Setting> rows, config::Presets hints) {
        // Highlight rows live with the interface colour pickers, not in their table's list.
        for (const auto& row : rows)
            if (row.kind != config::Kind::Highlight) {
                Row(host, document, row, hints);
                if (row.key == "sColorScheme" && document.GetString("General", "sColorScheme", "hud") == fusionui::uicolors::kSchemeName)
                    fusionui::uicolors::Editor();
            }
    }

    void View::Row(const Host& host, const Document& document, const config::Setting& row, config::Presets hints, const std::string& name) {
        if (row.kind == config::Kind::Link)
            if (const auto* target = config::Find(row.section, row.key)) return Row(host, document, *target, hints, row.label.Shown());
        // Section and key: the Item Lists page links three sections' bListEnhancements.
        ImGui::PushID(FocusId(row.section, row.key).c_str());
        const std::string label = name.empty() ? config::DisplayLabel(row, hints) : name, key(row.key), section(row.section);
        const auto top = ImGui::GetCursorScreenPos();
        const float width = ImGui::GetContentRegionAvail().x;
        const bool ownRow = row.kind == config::Kind::ColorSet || row.kind == config::Kind::IconSource || row.kind == config::Kind::Highlight;
        // The layout button's name is on the button; what it does names its row.
        if (!ownRow) w::BeginRow(row.kind == config::Kind::Action ? row.help.Shown() : label, Changed(document, row));
        switch (row.kind) {
        case config::Kind::Toggle: {
            const bool on = Flag(document, row);
            if (w::Switch("##on", on)) Write(host, row, key, on ? "0" : "1");
            break;
        }
        case config::Kind::Choice: {
            const auto current = key.starts_with('i') ? std::to_string(document.GetInt(section, key, std::atoi(row.fallback.data())))
                                                      : document.GetString(section, key, Fallback(row));
            std::vector<std::string> names;
            for (const auto& choice : row.choices) names.push_back(choice.label.Shown());
            std::vector<const char*> labels;
            int selected = 0;
            for (std::size_t i = 0; i < row.choices.size(); ++i) {
                labels.push_back(names[i].c_str());
                if (row.choices[i].value == current) selected = static_cast<int>(i);
            }
            if (const int picked = OneClick(row) ? ButtonChoice(labels, selected) : w::Segmented("##choice", labels, selected); picked >= 0 && picked != selected)
                Write(host, row, key, std::string(row.choices[static_cast<std::size_t>(picked)].value));
            break;
        }
        case config::Kind::Color: {
            static constexpr const char* kChannels[] = {"R", "G", "B"};
            static std::unordered_map<std::string, std::array<float, 3>> dragging;
            static double next = 0;
            std::array<float, 3> rgb{}, fallback{};
            for (int i = 0; i < 3; ++i) {
                fallback[i] = static_cast<float>(Channel(row.fallback, i)) / 255.0F;
                rgb[i] = static_cast<float>(document.GetInt(section, key + kChannels[i], Channel(row.fallback, i))) / 255.0F;
            }
            const auto id = FocusId(section, key);
            if (const auto pending = dragging.find(id); pending != dragging.end()) rgb = pending->second;
            if (w::ColorChooser("##color", rgb, fallback)) dragging[id] = rgb;
            const bool released = !ImGui::IsMouseDown(ImGuiMouseButton_Left);
            if (const auto found = dragging.find(id); found != dragging.end() && (released || ImGui::GetTime() >= next)) {
                for (int i = 0; i < 3; ++i)
                    if (const auto value = std::lround(std::clamp(found->second[i], 0.0F, 1.0F) * 255.0F);
                        value != document.GetInt(section, key + kChannels[i], -1))
                        Write(host, row, key + kChannels[i], std::to_string(value));
                next = ImGui::GetTime() + kLive;
                if (released) dragging.erase(found);
            }
            break;
        }
        case config::Kind::Int: {
            const auto id = FocusId(section, key);
            const auto held = held_.Held(id);
            int value = held ? std::atoi(held->c_str()) : static_cast<int>(document.GetInt(section, key, std::atoi(row.fallback.data())));
            if (w::SliderInt("##int", value, static_cast<int>(row.min), static_cast<int>(row.max)))
                held_.Hold(id, std::to_string(value), [&host, row, key](const std::string& v) { Write(host, row, key, v); });
            if (ImGui::IsItemActive()) activeSlider_ = id;
            break;
        }
        case config::Kind::Float: {
            const auto id = FocusId(section, key);
            const auto held = held_.Held(id);
            auto value = held ? std::strtof(held->c_str(), nullptr)
                              : static_cast<float>(document.GetFloat(section, key, std::strtod(row.fallback.data(), nullptr)));
            if (w::SliderFloat("##float", value, static_cast<float>(row.min), static_cast<float>(row.max), "%.2f"))
                held_.Hold(id, std::format("{:.2f}", value), [&host, row, key](const std::string& v) { Write(host, row, key, v); });
            if (ImGui::IsItemActive()) activeSlider_ = id;
            break;
        }
        case config::Kind::ColorSet:
            ColorSetRow(host, document, row, label);
            break;
        case config::Kind::IconSource:
            IconSourceRow(host, document, row, label);
            break;
        case config::Kind::Highlight:
            HighlightRow(host, document, row, label);
            break;
        case config::Kind::Key:
            keybinds::Editors(key.c_str());
            break;
        case config::Kind::Text: {
            std::array<char, 256> buffer{};
            const auto value = document.GetString(section, key, Fallback(row));
            value.copy(buffer.data(), buffer.size() - 1);
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::InputText("##text", buffer.data(), buffer.size())) Write(host, row, key, buffer.data());
            break;
        }
        case config::Kind::Action: {
            // The layout editor is a modal over the loaded game; at the title menu it is refused after the settings window
            // has already closed.
            const bool blocked = row.key == "hud.layout" && host.layoutBlocked();
            ImGui::BeginDisabled(blocked);
            if (w::Button(label.c_str())) {
                if (row.key == "hud.layout") host.openLayout();
                else if (row.key == "icons.rebuild" && host.rebuildIcons) host.rebuildIcons();
            }
            ImGui::EndDisabled();
            if (blocked) w::Muted(fusionhud::i18n::Text("$FusionHUD_OptLoadSaveForLayout", "Load a save to edit the layout."));
            break;
        }
        default:
            break;
        }
        if (!ownRow) w::EndRow(row.kind == config::Kind::Action ? std::string{} : row.help.Shown());
        if (Focused(section, key)) {
            if (std::exchange(scrollToFocus_, false)) ImGui::SetScrollHereY(0.25F);
            const auto end = ImGui::GetCursorScreenPos();
            ImGui::GetWindowDrawList()->AddRect({top.x, top.y - theme::Px(3)}, {top.x + width, end.y - theme::Px(2)}, theme::Accent, theme::Round(4), 0,
                                                theme::Px(2));
        }
        ImGui::PopID();
    }
}
