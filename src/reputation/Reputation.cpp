#include "pch.h"
#include "reputation/Reputation.h"
#include "reputation/B21KarmaReputationAPI.h"
#include "hud/Providers.h"
#include "hud/UiText.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <format>
#include <string>
#include <vector>

namespace fusionhud::reputation {
namespace {
const B21KarmaReputationAPI* g_api{};
std::uint64_t g_lastChange{};
std::string g_text[4];
std::vector<std::string> g_groups;  // header row text, kept alive while the tab draws

constexpr std::uint32_t kKarmaRow = 0;
// Faction rows are index + 1; group headers sit above every faction id.
constexpr std::uint32_t kGroupRow = 0x80000000u;

float Fraction(float value, float minimum, float maximum)
{
    return maximum > minimum ? std::clamp((value - minimum) / (maximum - minimum), 0.0F, 1.0F) : 0.0F;
}

bool Karma(float& value) { return g_api->karma(&value) != 0; }

// The Karma API's strings can be null (a faction without a title); std::format and std::string read them as text.
const char* Str(const char* text) { return text ? text : ""; }

const char* KarmaLabel(float karma)
{
    const char* title = B21KR_HAS(g_api, karmaTitle) ? g_api->karmaTitle() : nullptr;
    return title && *title ? title : g_api->alignment(karma);
}

bool Faction(std::uint32_t index, B21KR_Faction& out)
{
    out = {};
    out.size = sizeof(out);
    return g_api->get(index, &out) != 0;
}

void Tabs(void*, FUSIONHUD_PipboyTabListSink* sink)
{
    float karma{};
    if (g_api->count() == 0 && !Karma(karma)) return;
    const auto label = fusionhud::i18n::Text("$FusionHUD_ReputationTab", "REPUTATION");
    const FUSIONHUD_PipboyTab tab{sizeof(FUSIONHUD_PipboyTab), "reputation", label.c_str()};
    sink->add(sink->host, &tab);
}

void Line(FUSIONHUD_PipboyTabSink* sink, std::string& text, float meter = -1.0F, float marker = -1.0F)
{
    const FUSIONHUD_PipboyTabLine line{sizeof(FUSIONHUD_PipboyTabLine), text.c_str(), meter, marker};
    sink->line(sink->host, &line);
}

void Tab(void*, const char* tab, std::uint32_t selected, FUSIONHUD_PipboyTabSink* sink)
{
    if (std::string_view(tab) != "reputation") return;
    float karma{};
    const bool hasKarma = Karma(karma);
    if (hasKarma) {
        const char* title = Str(KarmaLabel(karma));
        g_text[0] = std::vformat(fusionhud::i18n::Text("$FusionHUD_KarmaTitle", "Karma: {}"), std::make_format_args(title));
        const FUSIONHUD_PipboyTabRow row{sizeof(FUSIONHUD_PipboyTabRow), kKarmaRow, g_text[0].c_str(), 0, 0};
        sink->row(sink->host, &row);
    }
    std::vector<std::pair<std::string, std::vector<std::uint32_t>>> groups;
    B21KR_Faction faction{};
    for (std::uint32_t index = 0; index < g_api->count(); ++index) {
        if (!Faction(index, faction) || faction.hidden) continue;
        const std::string group = faction.group ? faction.group : "";
        auto found = std::ranges::find_if(groups, [&](const auto& entry) { return entry.first == group; });
        if (found == groups.end()) found = groups.insert(groups.end(), {group, {}});
        found->second.push_back(index);
    }
    g_groups.clear();
    for (const auto& entry : groups) g_groups.push_back(entry.first);
    for (std::uint32_t g = 0; g < groups.size(); ++g) {
        const FUSIONHUD_PipboyTabRow header{sizeof(FUSIONHUD_PipboyTabRow), kGroupRow + g, g_groups[g].c_str(), 0, 1};
        sink->row(sink->host, &header);
        for (const auto index : groups[g].second) {
            if (!Faction(index, faction)) continue;
            const auto text = std::format("{}: {}", Str(faction.name), Str(faction.title));
            const FUSIONHUD_PipboyTabRow row{sizeof(FUSIONHUD_PipboyTabRow), index + 1, text.c_str(), 1, 0};
            sink->row(sink->host, &row);
        }
    }
    if (selected == kKarmaRow && hasKarma) {
        const char* alignment = Str(g_api->alignment(karma));
        g_text[1] = std::vformat(fusionhud::i18n::Text("$FusionHUD_KarmaValue", "{} karma {:.0f} (-1000 to 1000)"), std::make_format_args(alignment, karma));
        Line(sink, g_text[1], (karma + 1000.0F) / 2000.0F, 0.5F);
    } else if (selected > 0 && selected < kGroupRow && Faction(selected - 1, faction)) {
        g_text[1] = Str(faction.title);
        Line(sink, g_text[1]);
        if (faction.model == B21KR_MODEL_TIERS) {
            g_text[2] = std::vformat(fusionhud::i18n::Text("$FusionHUD_FactionStanding", "Standing {:.0f} ({:.0f} to {:.0f})"),
                                     std::make_format_args(faction.value, faction.min, faction.max));
            Line(sink, g_text[2], Fraction(faction.value, faction.min, faction.max), Fraction(0.0F, faction.min, faction.max));
        } else {
            g_text[2] = std::vformat(fusionhud::i18n::Text("$FusionHUD_FactionFame", "Fame {:.0f} / {:.0f}"), std::make_format_args(faction.fame, faction.maximum));
            g_text[3] = std::vformat(fusionhud::i18n::Text("$FusionHUD_FactionInfamy", "Infamy {:.0f} / {:.0f}"), std::make_format_args(faction.infamy, faction.maximum));
            Line(sink, g_text[2], Fraction(faction.fame, 0.0F, faction.maximum));
            Line(sink, g_text[3], Fraction(faction.infamy, 0.0F, faction.maximum));
        }
    }
}

// A catalog's `"display": {"hud_messages": false}`: the faction's own mod shows its changes (REPUTATION.esm).
bool OwnerAnnounces(std::uint32_t index)
{
    const char* display = B21KR_HAS(g_api, getDisplay) ? g_api->getDisplay(index) : nullptr;
    if (!display || !*display) return false;
    const auto json = nlohmann::json::parse(display, nullptr, false);
    if (!json.is_object()) return false;
    const auto found = json.find("hud_messages");
    return found != json.end() && found->is_boolean() && !found->get<bool>();
}

std::string ChangeText(const B21KR_Change& change)
{
    const float delta = change.after - change.before;
    if (change.kind == B21KR_CHANGE_KARMA) {
        auto text = std::vformat(delta > 0 ? fusionhud::i18n::Text("$FusionHUD_GainedKarma", "Gained karma ({:+.0f})")
                                           : fusionhud::i18n::Text("$FusionHUD_LostKarma", "Lost karma ({:+.0f})"),
                                 std::make_format_args(delta));
        // shortcut: FalloutNV.exe (encrypted) picks major vs minor karma messages; crossing an alignment stands in for major.
        if (change.rankChanged && change.title) text += std::format(": {}", change.title);
        return text;
    }
    B21KR_Faction faction{};
    if (!Faction(change.index, faction) || faction.hidden) return {};
    // shortcut: Tales draws its own reputation meter for its "Fallout 76" factions; a second message would repeat it.
    if (faction.group && std::string_view(faction.group) == "Fallout 76") return {};
    if (OwnerAnnounces(change.index)) return {};
    std::string text;
    if (faction.model == B21KR_MODEL_FAME_INFAMY)
        text = change.fame ? (delta > 0 ? fusionhud::i18n::Text("$FusionHUD_GainedFameWith", "Gained fame with {}")
                                        : fusionhud::i18n::Text("$FusionHUD_LostFameWith", "Lost fame with {}"))
                           : (delta > 0 ? fusionhud::i18n::Text("$FusionHUD_GainedInfamyWith", "Gained infamy with {}")
                                        : fusionhud::i18n::Text("$FusionHUD_LostInfamyWith", "Lost infamy with {}"));
    else
        text = delta > 0 ? fusionhud::i18n::Text("$FusionHUD_GainedReputationWith", "Gained reputation with {}")
                         : fusionhud::i18n::Text("$FusionHUD_LostReputationWith", "Lost reputation with {}");
    const char* name = Str(faction.name);
    text = std::vformat(text, std::make_format_args(name));
    if (change.rankChanged && change.title) text += std::format(": {}", change.title);
    return text;
}

void Advance(void*, const FUSIONHUD_Tick* tick, FUSIONHUD_Overlays*)
{
    if (!tick || !tick->gameplay) return;
    B21KR_Change change{};
    change.size = sizeof(change);
    while (g_api->nextChange(g_lastChange, &change)) {
        g_lastChange = change.sequence;
        if (const auto text = ChangeText(change); !text.empty()) RE::SendHUDMessage::ShowHUDMessage(text.c_str(), nullptr, false, false);
        change.size = sizeof(change);
    }
}
}

Standing StandingOf(std::uint32_t fameValue)
{
    const auto* value = RE::TESForm::GetFormByID<RE::ActorValueInfo>(fameValue);
    const char* name = value ? value->GetFullName() : nullptr;
    if (!name || !*name) return {};
    Standing standing{name, {}};
    const auto* file = value->GetFile(0);
    const std::string_view plugin = file ? file->filename : "";
    // Catalog keys are "<plugin>/<id>"; the converter names each faction after its REPU's FULL, as the fame value.
    for (std::uint32_t i = 0; g_api && i < g_api->count(); ++i) {
        B21KR_Faction faction{};
        if (!Faction(i, faction) || !faction.name || standing.faction != faction.name) continue;
        const std::string_view key = faction.key ? faction.key : "";
        if (!plugin.empty() && key.substr(0, key.find('/')) != plugin) continue;
        standing.title = faction.title ? faction.title : "";
        break;
    }
    return standing;
}

void Install()
{
    const auto module = ::GetModuleHandleW(L"B21_KarmaReputation.dll");
    const auto get = module ? reinterpret_cast<B21KarmaReputation_GetAPI_t>(::GetProcAddress(module, "B21KarmaReputation_GetAPI")) : nullptr;
    g_api = get ? get() : nullptr;
    if (!B21KR_HAS(g_api, nextChange)) {
        if (module) spdlog::warn("B21_KarmaReputation.dll: {}: the REPUTATION tab stays off until the mod is updated",
                                 g_api ? "API older than Fusion HUD's (no nextChange)" : "no B21KarmaReputation_GetAPI");
        g_api = nullptr;
        return;
    }
    FUSIONHUD_Provider provider{};
    provider.size = sizeof(provider);
    provider.name = "FusionHUD.Reputation";
    provider.advance = Advance;
    provider.pipboyTabs = Tabs;
    provider.pipboyTab = Tab;
    providers::Register(&provider);
    spdlog::info("Karma and Reputation: {} factions", g_api->count());
}
}
