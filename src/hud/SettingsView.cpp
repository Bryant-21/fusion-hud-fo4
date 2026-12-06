#include "hud/SettingsView.h"
#include "hud/ConfigRules.h"
#include "hud/EngineSettingsRules.h"
#include "hud/Style.h"
#include "hud/UiText.h"
#include "pipboy/core/Keys.h"
#include "fusionui/Crosshairs.h"
#include "fusionui/Settings.h"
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

        config::Elements Mode(const Document& document) { return config::ParseElements(document.GetString("General", "sElements", "on")); }

        std::string ModeName(config::Elements mode) {
            return mode == config::Elements::Off ? fusionhud::i18n::Text("$FusionHUD_OptFusionHUDOff", "Fusion HUD Off")
                                                 : fusionhud::i18n::Text("$FusionHUD_OptHintsOnly", "Hints Only");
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
            return std::ranges::any_of(feature.masters, [&](const config::Setting& row) { return Flag(document, row); });
        }

        bool ForcedOff(const config::Feature& feature, config::Elements mode) {
            const auto overrides = config::OverridesFor(mode);
            for (const auto& row : feature.masters)
                for (const auto& o : overrides)
                    if (o.section == row.section && o.key == row.key && !o.value) return true;
            return false;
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

        std::string RowText(const config::Feature& feature, std::string_view group, const config::Setting& row) {
            return std::format("{} {} {} {}", feature.name.Shown(), group, row.label.Shown(), row.help.Shown());
        }

        std::string FocusId(std::string_view section, std::string_view key) { return std::format("{}/{}", section, key); }

        // A row of the game's own Settings, edited in place: the INI value is the only state, so the two always agree.
        void EngineRow(const Host& host, std::string_view label) {
            const auto row = host.engineRow ? host.engineRow(label) : std::nullopt;
            if (!row) return;
            const auto& [definition, selected] = *row;
            ImGui::PushID(definition.label.data(), definition.label.data() + definition.label.size());
            if (definition.control == enginesettings::Control::Checkbox) {
                bool on = selected == 1;
                if (w::Switch(enginesettings::Shown(definition.label).c_str(), on)) host.engineApply(definition.choices[on ? 0 : 1]);
            } else {
                std::vector<std::string> names;
                for (const auto& choice : definition.choices) names.push_back(enginesettings::Shown(choice.label));
                std::vector<const char*> labels;
                for (const auto& name : names) labels.push_back(name.c_str());
                w::Muted(enginesettings::Shown(definition.label));
                if (const int picked = w::Segmented("##engine", labels, static_cast<int>(selected)); picked >= 0 && static_cast<std::size_t>(picked) != selected)
                    host.engineApply(definition.choices[static_cast<std::size_t>(picked)]);
            }
            if (!definition.help.empty()) w::Muted(enginesettings::Shown(definition.help));
            ImGui::PopID();
        }

        // A picker over an engine colour: a drag is applied once the mouse is up, then held for a second while the game
        // thread writes it, so the picker does not snap back to the old value in between.
        void EngineColorRow(const Host& host, const enginesettings::ColorTarget& target, const std::function<void()>& openScheme) {
            const auto current = host.engineColor ? host.engineColor(target) : std::nullopt;
            if (!current) return;
            struct Edit {
                std::array<float, 3> rgb;
                bool dragging;
                double until;
            };
            static std::unordered_map<std::string_view, Edit> edits;
            auto rgb = *current;
            if (const auto found = edits.find(target.label); found != edits.end()) {
                if (found->second.dragging || ImGui::GetTime() < found->second.until) rgb = found->second.rgb;
                else edits.erase(found);
            }
            const bool hud = target.label == enginesettings::kColors.front().label;
            ImGui::PushID(target.label.data(), target.label.data() + target.label.size());
            w::Muted(enginesettings::Shown(target.label));
            if (hud && host.hudColorIgnored && host.hudColorIgnored()) {
                w::Callout(fusionhud::i18n::Text("$FusionHUD_OptHudColorIgnored",
                                           "Color Scheme is Fallout 76 or Starfield, so Fusion HUD draws that game's own colours and ignores this one. Set Color Scheme to HUD or Dark to use it."),
                           w::Tone::Warn);
                if (w::Button((fusionhud::i18n::Text("$FusionHUD_OptSetColorScheme", "Set Color Scheme") + " \xE2\x80\xBA").c_str())) openScheme();
            }
            if (w::ColorChooser("##engineColor", rgb, target.fallback, !hud)) edits[target.label] = {rgb, true, 0};
            if (const auto found = edits.find(target.label);
                found != edits.end() && found->second.dragging && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                host.engineApply(enginesettings::ColorChoice(target, found->second.rgb));
                found->second = {found->second.rgb, false, ImGui::GetTime() + 1.0};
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
            w::Wrapped(label);
            const auto automaticName = fusionhud::i18n::Text("$FusionHUD_OptAutomatic", "Automatic");
            const auto customName = fusionhud::i18n::Text("$FusionHUD_OptCustom", "Custom");
            const char* modes[] = {automaticName.c_str(), customName.c_str()};
            if (const int picked = w::Segmented("##highlightMode", modes, custom ? 1 : 0); picked >= 0 && (picked == 1) != (custom != 0))
                Write(host, row, key, picked == 1 ? hex(toFloats(automatic)) : "auto");
            static std::optional<std::array<float, 3>> dragging;
            auto shown = dragging.value_or(toFloats(custom ? custom : automatic));
            if (w::ColorChooser("##highlight", shown, toFloats(automatic), false)) dragging = shown;
            if (dragging && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                Write(host, row, key, hex(*dragging));
                dragging.reset();
            }
            w::Muted(row.help.Shown());
        }

        void CrosshairRow(const Host& host, const Document& document, const config::Setting& row, const std::string& label) {
            const std::string key(row.key), section(row.section);
            const auto current = document.GetString(section, key, "");
            const auto styleDefault = fusionhud::i18n::Text("$FusionHUD_OptStyleDefault", "Style default");
            std::string shown = current.empty() ? styleDefault : fusionhud::i18n::Text("$FusionHUD_OptUnavailableStyleDefault", "Unavailable (style default)");
            for (const auto& entry : fusionui::crosshairs::Entries())
                if (entry.key == current) shown = entry.game + " / " + entry.label;
            w::Wrapped(label);
            ImGui::SetNextItemWidth(std::min(ImGui::GetContentRegionAvail().x, theme::Px(480)));
            if (ImGui::BeginCombo("##crosshair", shown.c_str())) {
                if (ImGui::Selectable(styleDefault.c_str(), current.empty())) Write(host, row, key, "");
                for (const auto& entry : fusionui::crosshairs::Entries()) {
                    if (!fusionui::crosshairs::Pickable(entry)) continue;
                    ImGui::PushID(entry.key.c_str());
                    if (ImGui::Selectable((entry.game + " / " + entry.label).c_str(), entry.key == current)) Write(host, row, key, entry.key);
                    ImGui::PopID();
                }
                ImGui::EndCombo();
            }
            if (current.empty()) return;
            const auto pos = ImGui::GetCursorScreenPos();
            const ImVec2 size{theme::Px(58), theme::Px(58)};
            auto* list = ImGui::GetWindowDrawList();
            list->AddRectFilled(pos, {pos.x + size.x, pos.y + size.y}, theme::Surface, theme::Round(4));
            fusionui::crosshairs::Draw(list, {pos.x + size.x / 2, pos.y + size.y / 2}, theme::Px(36), 0, current);
            ImGui::Dummy(size);
        }

        void ColorSetRow(const Host& host, const Document& document, const config::Setting& row, const std::string& label) {
            const std::string key(row.key), section(row.section);
            const auto current = document.GetString(section, key, Fallback(row));
            w::Wrapped(label);
            ImGui::SetNextItemWidth(std::min(ImGui::GetContentRegionAvail().x, theme::Px(480)));
            if (ImGui::BeginCombo("##colorset", current.c_str())) {
                for (const auto& name : host.colorSets())
                    if (ImGui::Selectable(name.c_str(), name == current)) Write(host, row, key, name);
                ImGui::EndCombo();
            }
        }

        void CrosshairFolder() {
            static bool failed{};
            if (w::Button(fusionhud::i18n::Text("$FusionHUD_OptOpenCrosshairFolder", "Open Crosshair Folder").c_str()))
                failed = !fusionui::crosshairs::OpenDirectory();
            ImGui::SameLine();
            if (w::Button(fusionhud::i18n::Text("$FusionHUD_OptRefresh", "Refresh").c_str())) fusionui::crosshairs::Reload();
            if (failed) w::Wrapped(fusionhud::i18n::Text("$FusionHUD_OptCrosshairFolderFailed", "Could not open the crosshair folder."), theme::Warn);
            for (const auto& warning : fusionui::crosshairs::Diagnostics()) w::Wrapped(warning, theme::Warn);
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
    }

    void View::OpenFeature(std::string_view id, std::string_view section, std::string_view key) {
        const config::Feature* found{};
        for (const auto& feature : config::Features())
            if (feature.id == id) found = &feature;
        ShowPage(found ? category_ : -1, found);
        focus_ = key.empty() ? std::string{} : FocusId(section, key);
        scrollToFocus_ = true;
        flash_ = 2.0F;
    }

    std::vector<fusionui::SettingsEntry> SettingsIndex() {
        std::vector<fusionui::SettingsEntry> entries;
        const auto add = [&](const config::Setting& row, std::string_view where, std::string_view feature) {
            if (row.label.empty()) return;
            entries.push_back({row.label.Shown(), std::string(where), row.help.Shown(), std::format("{}|{}|{}", feature, row.section, row.key)});
        };
        for (const auto& row : config::Globals()) add(row, fusionhud::i18n::Text("$General", "General"), "");
        const auto features = fusionhud::i18n::Text("$FusionHUD_OptFeatures", "Features");
        for (const auto& feature : config::Features()) {
            const auto name = feature.name.Shown();
            entries.push_back({name, features, feature.summary.Shown(), std::format("{}||", feature.id)});
            for (const auto& row : feature.masters) add(row, name, feature.id);
            for (const auto& group : feature.groups)
                for (const auto& row : group.settings) add(row, name, feature.id);
        }
        return entries;
    }

    void View::OpenSearchTarget(std::string_view page) {
        const auto first = page.find('|'), second = page.find('|', first + 1);
        if (first == std::string_view::npos || second == std::string_view::npos) return;
        query_[0] = '\0';
        OpenFeature(page.substr(0, first), page.substr(first + 1, second - first - 1), page.substr(second + 1));
    }

    void View::SetQuery(std::string_view query) {
        const auto size = std::min(query.size(), sizeof(query_) - 1);
        std::copy_n(query.data(), size, query_);
        query_[size] = '\0';
        resetScroll_ = true;
    }

    void View::DrawNavigation() {
        const bool searching = query_[0] != '\0';
        if (w::NavigationItem("##features", fusionhud::i18n::Text("$FusionHUD_OptFeatures", "Features").c_str(), "\xEF\x87\x9E", !searching && !feature_ && category_ < 0)) ShowPage(-1, nullptr);
        const auto categories = config::Categories();
        for (std::size_t i = 0; i < categories.size(); ++i) {
            const auto& category = categories[i];
            const bool selected = !searching && (feature_ ? feature_->category == category.id : category_ == static_cast<int>(i));
            ImGui::PushID(static_cast<int>(i));
            if (w::NavigationItem("##category", category.title.Shown().c_str(), category.icon.data(), selected)) ShowPage(static_cast<int>(i), nullptr);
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
        ImGui::SetCursorPos({theme::Px(24), theme::Px(20)});
        ImGui::BeginChild("fusionHudSettings", {-theme::Px(24), -theme::Px(16)});
        if (std::exchange(resetScroll_, false)) ImGui::SetScrollY(0);
        const auto document = host.load();
        if (query_[0]) DrawSearch(host, document);
        else if (feature_) DrawFeaturePage(host, document, *feature_);
        else DrawOverview(host, document);
        ImGui::EndChild();
    }

    void View::DrawOverview(const Host& host, const Document& document) {
        const auto categories = config::Categories();
        const auto hints = Mode(document);
        if (category_ < 0) {
            w::Title(fusionhud::i18n::Text("$FusionHUD_OptFeatures", "Features"));
            w::Muted(fusionhud::i18n::Text("$FusionHUD_OptFeaturesIntro", "Every Fusion HUD feature and its switch. Click a name for its options."));
            w::Heading(fusionhud::i18n::Text("$General", "General"));
            Rows(host, document, config::Globals(), hints);
            if (hints == config::Elements::Hints)
                w::Callout(fusionhud::i18n::Text("$FusionHUD_OptHintsOnlyCallout",
                                           "Pip-Boy Hotkey Hints Only is on: every feature marked \"Off: Hints Only\" stays off until Fusion HUD Elements is On again. Its switch keeps your choice for then."),
                           w::Tone::Warn);
            else if (hints == config::Elements::Off)
                w::Callout(fusionhud::i18n::Text("$FusionHUD_OptHudOffCallout",
                                           "Fusion HUD is Off: it draws nothing, not even the Pip-Boy hotkey hints, and every feature marked \"Off: Fusion HUD Off\" stays off until Fusion HUD Elements is On again. Each switch keeps your choice."),
                           w::Tone::Warn);
        } else {
            w::Title(categories[static_cast<std::size_t>(category_)].title.Shown());
        }
        for (std::size_t i = 0; i < categories.size(); ++i) {
            if (category_ >= 0 && static_cast<int>(i) != category_) continue;
            if (category_ < 0) w::Heading(categories[i].title.Shown());
            for (const auto label : categories[i].engineRows) EngineRow(host, label);
            for (const auto& feature : config::Features())
                if (feature.category == categories[i].id) FeatureRow(host, document, feature);
            ImGui::Dummy({0, theme::Px(6)});
            // Only on the category's own page: seven pickers would bury the Features overview.
            if (categories[i].engineColors && category_ >= 0 && host.engineColor) {
                w::Heading(fusionhud::i18n::Text("$FusionHUD_OptInterfaceColors", "Interface Colors"));
                w::Muted(fusionhud::i18n::Text("$FusionHUD_OptInterfaceColorsIntro",
                                         "The game's own colours. The HUD changes at once; the Pip-Boy and mod menus the next time they open."));
                for (const auto& target : enginesettings::kColors) {
                    EngineColorRow(host, target, [this] { OpenFeature({}, "General", "sColorScheme"); });
                    if (&target == &enginesettings::kColors.front())
                        if (const auto* highlight = config::Find("General", "sHighlightColor")) Row(host, document, *highlight, Mode(document));
                }
            }
        }
    }

    void View::FeatureRow(const Host& host, const Document& document, const config::Feature& feature) {
        ImGui::PushID(feature.id.data(), feature.id.data() + feature.id.size());
        constexpr auto flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_PadOuterX;
        if (ImGui::BeginTable("##feature", 3, flags)) {
            ImGui::TableSetupColumn("Feature", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Status", ImGuiTableColumnFlags_WidthFixed, theme::Px(130));
            ImGui::TableSetupColumn("On", ImGuiTableColumnFlags_WidthFixed, theme::Px(56));
            ImGui::TableNextRow(ImGuiTableRowFlags_None, theme::Px(44));
            ImGui::TableNextColumn();
            ImGui::PushStyleColor(ImGuiCol_Text, theme::Text);
            if (ImGui::Selectable(std::format("{}  \xE2\x80\xBA", feature.name.Shown()).c_str(), false)) ShowPage(category_, &feature);
            ImGui::PopStyleColor();
            if (ImGui::IsItemHovered()) w::Tooltip(fusionhud::i18n::Text("$FusionHUD_OptOpenItsOptions", "Open its options").c_str());
            w::Muted(feature.summary.Shown());
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            const bool on = On(document, feature);
            if (const auto mode = Mode(document); ForcedOff(feature, mode)) {
                const auto why = ModeName(mode);
                w::Badge(std::vformat(fusionhud::i18n::Text("$FusionHUD_OptOffBecause", "Off: {}"), std::make_format_args(why)), w::Tone::Warn);
            } else if (Restarts(feature)) {
                w::Badge(fusionhud::i18n::Text("$FusionHUD_OptRestart", "Restart"), w::Tone::Neutral);
            }
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            if (w::Switch("##on", on)) SetFeature(host, feature, !on);
            if (feature.masters.size() > 1 && ImGui::IsItemHovered())
                w::Tooltip(fusionhud::i18n::Text("$FusionHUD_OptSwitchesEveryPart", "Switches every part on or off; pick parts on its page.").c_str());
            ImGui::EndTable();
        }
        ImGui::PopID();
    }

    void View::DrawFeaturePage(const Host& host, const Document& document, const config::Feature& feature) {
        if (w::Button(("\xE2\x80\xB9 " + fusionhud::i18n::Text("$FusionHUD_OptFeatures", "Features")).c_str())) {
            ShowPage(category_, nullptr);
            return;
        }
        ImGui::SameLine();
        w::Muted(CategoryTitle(feature.category));
        const auto name = feature.name.Shown();
        w::Title(name);
        w::Muted(feature.summary.Shown());
        const auto hints = Mode(document);
        if (ForcedOff(feature, hints))
            w::Callout(hints == config::Elements::Off
                           ? fusionhud::i18n::Text("$FusionHUD_OptFeatureOffHudOff",
                                             "Fusion HUD is Off, so this feature is off; these settings apply once Fusion HUD Elements is On.")
                           : fusionhud::i18n::Text("$FusionHUD_OptFeatureOffHintsOnly",
                                             "Pip-Boy Hotkey Hints Only switches this feature off; these settings apply once Fusion HUD Elements is On."),
                       w::Tone::Warn);
        ImGui::Dummy({0, theme::Px(4)});
        Rows(host, document, feature.masters, hints);
        const bool on = On(document, feature);
        if (!on && !feature.groups.empty())
            w::Callout(std::vformat(fusionhud::i18n::Text("$FusionHUD_OptFeatureIsOff", "{} is off: the settings below take effect once it is switched on."),
                                    std::make_format_args(name)),
                       w::Tone::Neutral);
        for (const auto& group : feature.groups) {
            // Rows stay editable with the feature off (the callout above says so); FusionUI's widgets draw their own
            // colours, so a style alpha would not grey them anyway.
            const auto title = group.title.Shown();
            w::Heading(!on && !group.independent
                           ? std::vformat(fusionhud::i18n::Text("$FusionHUD_OptGroupFeatureOff", "{} (feature off)"), std::make_format_args(title))
                           : title);
            Rows(host, document, group.settings, hints);
        }
        if (!feature.engineRows.empty()) {
            w::Heading(fusionhud::i18n::Text("$FusionHUD_OptInGameSettings", "In the game's Settings"));
            w::Muted(fusionhud::i18n::Text("$FusionHUD_OptInGameSettingsIntro", "Also in the game's own Settings menu; both change the same setting."));
            for (const auto label : feature.engineRows) EngineRow(host, label);
        }
    }

    void View::DrawSearch(const Host& host, const Document& document) {
        const std::string_view query = query_;
        const auto hints = Mode(document);
        w::Title(fusionhud::i18n::Text("$FusionHUD_OptSearchResults", "Search Results"));
        const auto general = fusionhud::i18n::Text("$General", "General");
        bool any = false;
        std::vector<const config::Setting*> globals;
        for (const auto& row : config::Globals())
            if (Matches(std::format("{} {} {}", general, row.label.Shown(), row.help.Shown()), query)) globals.push_back(&row);
        if (!globals.empty()) {
            any = true;
            w::Heading(general);
            for (const auto* row : globals) Row(host, document, *row, hints);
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
            const bool named = Matches(std::format("{} {} {}", feature.name.Shown(), feature.summary.Shown(), CategoryTitle(feature.category)), query);
            if (!named && hits.empty()) continue;
            any = true;
            FeatureRow(host, document, feature);
            ImGui::Indent(theme::Px(18));
            for (const auto& [row, group] : hits) {
                ImGui::PushID(row);
                const auto label = row->label.Shown();
                const auto text = group.empty() ? std::format("\xE2\x86\x92 {}", label) : std::format("\xE2\x86\x92 {} \xC2\xB7 {}", label, group);
                if (ImGui::Selectable(text.c_str(), false)) OpenFeature(feature.id, row->section, row->key);
                if (!row->help.empty() && ImGui::IsItemHovered()) w::Tooltip(row->help.Shown().c_str());
                ImGui::PopID();
            }
            ImGui::Unindent(theme::Px(18));
        }
        const auto engineHit = [&](const std::string& owner, std::string_view label) {
            const auto row = host.engineRow ? host.engineRow(label) : std::nullopt;
            if (!row || !Matches(std::format("{} {} {}", owner, enginesettings::Shown(label), enginesettings::Shown(row->definition.help)), query))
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
            EngineColorRow(host, target, [this] { OpenFeature({}, "General", "sColorScheme"); });
        }
        if (!any) w::EmptyState(fusionhud::i18n::Text("$FusionHUD_OptNoMatches", "No feature or setting matches. Try fewer words."));
    }

    void View::Rows(const Host& host, const Document& document, std::span<const config::Setting> rows, config::Elements hints) {
        // Highlight rows live with the interface colour pickers, not in their table's list.
        for (const auto& row : rows)
            if (row.kind != config::Kind::Highlight) Row(host, document, row, hints);
    }

    void View::Row(const Host& host, const Document& document, const config::Setting& row, config::Elements hints) {
        ImGui::PushID(row.key.data(), row.key.data() + row.key.size());
        const std::string label = config::DisplayLabel(row, hints), key(row.key), section(row.section);
        const auto top = ImGui::GetCursorScreenPos();
        switch (row.kind) {
        case config::Kind::Toggle: {
            const bool on = Flag(document, row);
            if (w::Switch(label.c_str(), on)) Write(host, row, key, on ? "0" : "1");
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
            w::Wrapped(label);
            if (const int picked = w::Segmented("##choice", labels, selected); picked >= 0 && picked != selected)
                Write(host, row, key, std::string(row.choices[static_cast<std::size_t>(picked)].value));
            break;
        }
        case config::Kind::Color: {
            w::Wrapped(label);
            static constexpr const char* kChannels[] = {"R", "G", "B"};
            static std::unordered_map<std::string, std::array<float, 3>> dragging;
            std::array<float, 3> rgb{}, fallback{};
            for (int i = 0; i < 3; ++i) {
                fallback[i] = static_cast<float>(Channel(row.fallback, i)) / 255.0F;
                rgb[i] = static_cast<float>(document.GetInt(section, key + kChannels[i], Channel(row.fallback, i))) / 255.0F;
            }
            const auto id = FocusId(section, key);
            if (const auto pending = dragging.find(id); pending != dragging.end()) rgb = pending->second;
            if (w::ColorChooser("##color", rgb, fallback)) dragging[id] = rgb;
            if (const auto found = dragging.find(id); found != dragging.end() && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                for (int i = 0; i < 3; ++i)
                    Write(host, row, key + kChannels[i], std::to_string(std::lround(std::clamp(found->second[i], 0.0F, 1.0F) * 255.0F)));
                dragging.erase(found);
            }
            break;
        }
        case config::Kind::Int: {
            int value = static_cast<int>(document.GetInt(section, key, std::atoi(row.fallback.data())));
            w::Wrapped(label);
            if (w::SliderInt("##int", value, static_cast<int>(row.min), static_cast<int>(row.max))) Write(host, row, key, std::to_string(value));
            break;
        }
        case config::Kind::Float: {
            auto value = static_cast<float>(document.GetFloat(section, key, std::strtod(row.fallback.data(), nullptr)));
            w::Wrapped(label);
            if (w::SliderFloat("##float", value, static_cast<float>(row.min), static_cast<float>(row.max), "%.2f"))
                Write(host, row, key, std::format("{:.2f}", value));
            break;
        }
        case config::Kind::Crosshair:
            CrosshairRow(host, document, row, label);
            break;
        case config::Kind::ColorSet:
            ColorSetRow(host, document, row, label);
            break;
        case config::Kind::Highlight:
            HighlightRow(host, document, row, label);
            break;
        case config::Kind::Key: {
            if (!row.modifiers) {
                // shortcut: shows the stored "<virtual key>,0" binding read-only; rebinding is BACUP's dialog or the TOML.
                w::Muted(std::format("{}: {}", label, document.GetString(section, key, Fallback(row))));
                break;
            }
            auto chord = pipboy::keys::ParseChord(document.GetString(section, key, Fallback(row)));
            w::Wrapped(label);
            if (w::Hotkey("##chord", chord.vk)) Write(host, row, key, pipboy::keys::FormatChord(chord));
            constexpr std::array<std::pair<int, const char*>, 3> modifiers{{{2, "Ctrl"}, {1, "Shift"}, {4, "Alt"}}};
            for (const auto& [bit, name] : modifiers) {
                ImGui::SameLine();
                if (w::Switch(name, (chord.modifiers & bit) != 0)) Write(host, row, key, pipboy::keys::FormatChord({chord.vk, chord.modifiers ^ bit}));
            }
            break;
        }
        case config::Kind::Text: {
            std::array<char, 256> buffer{};
            const auto value = document.GetString(section, key, Fallback(row));
            value.copy(buffer.data(), buffer.size() - 1);
            w::Wrapped(label);
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::InputText("##text", buffer.data(), buffer.size())) Write(host, row, key, buffer.data());
            break;
        }
        case config::Kind::Action: {
            // The layout editor is a modal over the loaded game; at the title menu it is refused after the settings window
            // has already closed.
            const bool blocked = row.key == "hud.layout" && host.layoutBlocked();
            ImGui::BeginDisabled(blocked);
            if (row.key == "crosshair.folder") CrosshairFolder();
            else if (w::Button(label.c_str()) && row.key == "hud.layout") host.openLayout();
            ImGui::EndDisabled();
            if (blocked) w::Muted(fusionhud::i18n::Text("$FusionHUD_OptLoadSaveForLayout", "Load a save to edit the layout."));
            break;
        }
        case config::Kind::Link: {
            const auto* home = config::HomeOf(row.section, row.key);
            const auto* target = config::Find(row.section, row.key);
            w::Wrapped(label);
            ImGui::SameLine();
            const auto where = home ? home->name.Shown() : fusionhud::i18n::Text("$FusionHUD_OptFeatures", "Features");
            if (w::Button((std::vformat(fusionhud::i18n::Text("$FusionHUD_OptSetOn", "Set on {}"), std::make_format_args(where)) + " \xE2\x80\xBA").c_str()))
                OpenFeature(home ? home->id : std::string_view{}, row.section, row.key);
            if (target && ImGui::IsItemHovered()) w::Tooltip(target->help.Shown().c_str());
            break;
        }
        default:
            break;
        }
        if (row.kind != config::Kind::Link && !row.help.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            w::Tooltip(row.help.Shown().c_str());
        if (row.kind != config::Kind::Link && flash_ > 0 && focus_ == FocusId(section, key)) {
            if (std::exchange(scrollToFocus_, false)) ImGui::SetScrollHereY(0.25F);
            const auto end = ImGui::GetCursorScreenPos();
            ImGui::GetWindowDrawList()->AddRect({top.x - theme::Px(6), top.y - theme::Px(3)},
                                                {top.x + ImGui::GetContentRegionAvail().x, end.y},
                                                theme::Accent, theme::Round(4), 0, theme::Px(2));
        }
        ImGui::PopID();
    }
}
