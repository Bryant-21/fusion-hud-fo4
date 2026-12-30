#pragma once
#include "fusionframework/Config.h"
#include "fusionui/Settings.h"

#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/HeldEdits.h"
#include "core/HudWidgetRules.h"
#include "hud/ConfigRules.h"
#include "hud/EngineSettings.h"

namespace fusionhud::settingsview {
    using fusionframework::config::Document;

    struct Host {
        std::function<std::shared_ptr<const Document>()> load;
        std::function<void(const std::function<void(Document&)>&)> update;
        std::function<std::vector<std::string>()> colorSets;
        std::function<std::vector<std::string>()> iconLibraries;
        std::function<bool()> layoutBlocked;
        std::function<void()> openLayout;
        std::function<void()> rebuildIcons;
        std::function<std::optional<enginesettings::Row>(std::string_view)> engineRow;
        std::function<void(const enginesettings::Choice&, bool save)> engineApply;
        std::function<std::optional<std::array<float, 3>>(const enginesettings::ColorTarget&)> engineColor;
        std::function<bool()> hudColorIgnored;
        std::function<std::string()> engineUnsaved;  // the ini a game setting could not be saved to
        std::function<std::vector<hudwidgets::Widget>()> hudWidgets;
    };

    std::vector<fusionui::SettingsEntry> SettingsIndex();

    class View {
    public:
        void DrawNavigation();
        void Draw(const Host& host);
        void OpenFeature(std::string_view id, std::string_view section = {}, std::string_view key = {});
        void SetQuery(std::string_view query);
        void OpenSearchTarget(std::string_view page);
        // Saves a slider still held when the page closes.
        void Release() { held_.Release(); }

    private:
        void DrawOverview(const Host& host, const Document& document);
        void DrawCategory(const Host& host, const Document& document, const config::Category& category);
        void DrawFeaturePage(const Host& host, const Document& document, const config::Feature& feature);
        void DrawSearch(const Host& host, const Document& document);
        bool DrawMatches(const Host& host, const Document& document, std::string_view query);
        void FeatureRow(const Host& host, const Document& document, const config::Feature& feature);
        void Rows(const Host& host, const Document& document, std::span<const config::Setting> rows, config::Presets hints);
        void Row(const Host& host, const Document& document, const config::Setting& row, config::Presets hints, const std::string& name = {});
        void DrawHudWidgets(const Host& host, const Document& document);
        void OpenGlobal(std::string_view key);
        bool Focused(std::string_view section, std::string_view key) const;
        void ShowPage(int category, const config::Feature* feature);

        int category_{-1};  // -1: the overview
        const config::Feature* feature_{};
        std::string focus_;  // "section/key" a search result or link opened: scrolled to once, outlined while flash_ runs
        bool scrollToFocus_{};
        float flash_{};
        bool resetScroll_{};
        char query_[128]{};
        core::HeldEdits held_;
        std::string activeSlider_;  // "section/key" of the slider held this frame
    };
}
