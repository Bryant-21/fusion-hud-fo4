#pragma once
#include "fusionframework/Config.h"
#include "fusionui/Settings.h"

#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "hud/ConfigRules.h"
#include "hud/EngineSettings.h"

namespace fusionhud::settingsview {
    using fusionframework::config::Document;

    struct Host {
        std::function<Document()> load;
        std::function<void(const std::function<void(Document&)>&)> update;
        std::function<std::vector<std::string>()> colorSets;
        std::function<bool()> layoutBlocked;
        std::function<void()> openLayout;
        std::function<std::optional<enginesettings::Row>(std::string_view)> engineRow;
        std::function<void(const enginesettings::Choice&)> engineApply;
        std::function<std::optional<std::array<float, 3>>(const enginesettings::ColorTarget&)> engineColor;
        std::function<bool()> hudColorIgnored;
    };

    std::vector<fusionui::SettingsEntry> SettingsIndex();

    class View {
    public:
        void DrawNavigation();
        void Draw(const Host& host);
        void OpenFeature(std::string_view id, std::string_view section = {}, std::string_view key = {});
        void SetQuery(std::string_view query);
        void OpenSearchTarget(std::string_view page);

    private:
        void DrawOverview(const Host& host, const Document& document);
        void DrawFeaturePage(const Host& host, const Document& document, const config::Feature& feature);
        void DrawSearch(const Host& host, const Document& document);
        void FeatureRow(const Host& host, const Document& document, const config::Feature& feature);
        void Rows(const Host& host, const Document& document, std::span<const config::Setting> rows, config::Elements hints);
        void Row(const Host& host, const Document& document, const config::Setting& row, config::Elements hints);
        void ShowPage(int category, const config::Feature* feature);

        int category_{-1};  // -1: every category
        const config::Feature* feature_{};
        std::string focus_;  // "section/key" a search result or link opened: scrolled to once, outlined while flash_ runs
        bool scrollToFocus_{};
        float flash_{};
        bool resetScroll_{};
        char query_[128]{};
    };
}
