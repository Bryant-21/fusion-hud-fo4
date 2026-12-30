#pragma once
#include "fusionhud/Abi.h"
#include "fusionhud/Codec.h"
#include "hud/Providers.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace fusionhud::pipboy::core {
// An ITEM tab is a row of the ITEM order (InvTabOrder.h) right after WEAPONS, sharing its engine tab like ARMOR shares
// APPAREL's; its rows carry a private filter bit of their own. kMaxInvTabs keeps the order within kMaxLayoutRows.
inline constexpr std::uint32_t kInvTabFirstId = 12, kInvTabEngineTab = 0, kInvTabFirstFilter = 0x100000;
inline constexpr std::size_t kMaxInvTabs = 4;

struct ProviderTab {
    std::string provider, id, label;
    bool inv{};
    std::uint32_t invId{}, filter{};  // an ITEM tab's layout id and filter bit
    bool operator==(const ProviderTab&) const = default;
};
struct TabRow {
    std::uint32_t id{};
    std::string text;
    int indent{};
    bool header{};
    std::uint32_t equipped{};
    std::string icon;
    std::uint32_t model{};
};
struct TabLine {
    std::string text;
    float meter{-1}, marker{-1};
    std::string value;
};
struct TabHint {
    std::string action, key, gamepad, label;
    std::uint32_t keyCode{}, padCode{};
    bool enabled{true};
};
struct TabContent {
    std::vector<TabRow> rows;
    std::vector<TabLine> lines;
    std::vector<TabHint> hints;
};

inline constexpr std::size_t kMaxTabRows = 512, kMaxTabLines = 32, kMaxTabHints = 8;

// Every provider's tabs in merge order. A tab needs an id and a label; a provider's repeated id is dropped. ITEM tabs past
// kMaxInvTabs stay STAT tabs. Older providers pass shorter structs: each field is read only when `size` covers it.
inline std::vector<ProviderTab> CollectTabs(const std::vector<providers::Entry>& entries)
{
    struct Host {
        std::vector<ProviderTab> tabs;
        std::set<std::pair<std::string, std::string>> seen;
        const std::string* provider{};
        std::size_t inv{};
    } host;
    FUSIONHUD_PipboyTabListSink sink{&host, [](void* opaque, const FUSIONHUD_PipboyTab* tab) {
                                         auto& self = *static_cast<Host*>(opaque);
                                         if (!tab || !FUSIONHUD_HAS(FUSIONHUD_PipboyTab, tab, label) || !tab->id || !*tab->id || !tab->label ||
                                             !*tab->label)
                                             return;
                                         if (!self.seen.emplace(*self.provider, tab->id).second) return;
                                         ProviderTab out{*self.provider, tab->id, tab->label};
                                         if (FUSIONHUD_HAS(FUSIONHUD_PipboyTab, tab, page) && tab->page == FUSIONHUD_PIPBOY_TAB_INV &&
                                             self.inv < kMaxInvTabs) {
                                             out.inv = true;
                                             out.invId = kInvTabFirstId + static_cast<std::uint32_t>(self.inv);
                                             out.filter = kInvTabFirstFilter << self.inv;
                                             ++self.inv;
                                         }
                                         self.tabs.push_back(std::move(out));
                                     }};
    for (const auto& entry : entries) {
        if (!entry.provider.pipboyTabs) continue;
        host.provider = &entry.name;
        providers::Call<&FUSIONHUD_Provider::pipboyTabs>(entry, "pipboyTabs", &sink);
    }
    return host.tabs;
}

inline float Fraction(float value) { return std::isfinite(value) && value >= 0 ? std::min(value, 1.0F) : -1.0F; }

inline TabContent CollectTab(const std::vector<providers::Entry>& entries, const std::string& provider, const std::string& tab,
                             std::uint32_t selected)
{
    TabContent content;
    FUSIONHUD_PipboyTabSink sink{&content,
                                 [](void* host, const FUSIONHUD_PipboyTabRow* row) {
                                     auto& self = *static_cast<TabContent*>(host);
                                     if (!row || !FUSIONHUD_HAS(FUSIONHUD_PipboyTabRow, row, header) || self.rows.size() >= kMaxTabRows) return;
                                     TabRow out{row->id, codec::Text(row->text), std::max(row->indent, 0), row->header != 0};
                                     if (FUSIONHUD_HAS(FUSIONHUD_PipboyTabRow, row, equipped)) out.equipped = row->equipped;
                                     if (FUSIONHUD_HAS(FUSIONHUD_PipboyTabRow, row, icon)) out.icon = codec::Text(row->icon);
                                     if (FUSIONHUD_HAS(FUSIONHUD_PipboyTabRow, row, model)) out.model = row->model;
                                     self.rows.push_back(std::move(out));
                                 },
                                 [](void* host, const FUSIONHUD_PipboyTabLine* line) {
                                     auto& self = *static_cast<TabContent*>(host);
                                     if (!line || !FUSIONHUD_HAS(FUSIONHUD_PipboyTabLine, line, marker) || self.lines.size() >= kMaxTabLines) return;
                                     self.lines.push_back({codec::Text(line->text), Fraction(line->meter), Fraction(line->marker),
                                                           FUSIONHUD_HAS(FUSIONHUD_PipboyTabLine, line, value) ? codec::Text(line->value) : std::string{}});
                                 },
                                 [](void* host, const FUSIONHUD_PipboyTabHint* hint) {
                                     auto& self = *static_cast<TabContent*>(host);
                                     if (!codec::Readable(hint) || !hint->action || !*hint->action || self.hints.size() >= kMaxTabHints) return;
                                     self.hints.push_back({hint->action, codec::Text(hint->key), codec::Text(hint->gamepad), codec::Text(hint->label),
                                                           hint->keyCode, hint->padCode, hint->enabled != 0});
                                 }};
    for (const auto& entry : entries)
        if (entry.name == provider && entry.provider.pipboyTab) {
            providers::Call<&FUSIONHUD_Provider::pipboyTab>(entry, "pipboyTab", tab.c_str(), selected, &sink);
            break;
        }
    return content;
}

inline bool SendTabAction(const std::vector<providers::Entry>& entries, const std::string& provider, const std::string& tab,
                          const std::string& action, std::uint32_t row)
{
    for (const auto& entry : entries)
        if (entry.name == provider && entry.provider.pipboyTabAction) {
            return providers::Call<&FUSIONHUD_Provider::pipboyTabAction>(entry, "pipboyTabAction", tab.c_str(), action.c_str(), row);
        }
    return false;
}
}
