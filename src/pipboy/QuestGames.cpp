#include "pch.h"
#include "fusionframework/PluginCatalog.h"
#include "hud/Settings.h"
#include "pipboy/Parts.h"
#include "pipboy/core/QuestGames.h"

namespace fusionhud::pipboy::questgames {
namespace {
// Written once at kGameDataReady, before any Pip-Boy opens.
core::QuestGames g_games;
std::unordered_map<const RE::TESFile*, std::size_t> g_groups;
bool g_several{};
}

void Install()
{
    const auto* data = RE::TESDataHandler::GetSingleton();
    if (!data) return;
    for (const auto& document : fusionframework::catalog::LoadDocuments("FusionHUD", "QuestGames")) g_games.Add(document.json);
    std::set<std::size_t> loaded;
    const auto add = [&](const RE::TESFile* file) {
        if (!file) return;
        std::vector<std::string_view> masters;
        for (std::uint32_t i = 0; i < file->masterCount && file->masterPtrs; ++i)
            if (const auto* master = file->masterPtrs[i]) masters.push_back(master->GetFilename());
        const auto group = g_games.GroupOf(file->GetFilename(), masters);
        g_groups.emplace(file, group);
        loaded.insert(group);
    };
    for (const auto* file : data->compiledFileCollection.files) add(file);
    for (const auto* file : data->compiledFileCollection.smallFiles) add(file);
    g_several = g_games.Several(loaded);
    spdlog::info("Pip-Boy tabs: {} quest groups known, {} loaded; quest list {}", g_games.Other(), loaded.size(),
                 g_several ? "grouped by game" : "not grouped (one game)");
}

std::optional<Heading> Of(const RE::TESQuest& quest)
{
    if (!g_several || !settings::Effective()->GetBool("PipboyTabs", "bQuestGames", true)) return std::nullopt;
    const auto found = g_groups.find(quest.GetFile(0));
    const auto group = found == g_groups.end() ? g_games.Other() : found->second;
    const auto name = g_games.NameOf(group);
    return Heading{static_cast<std::uint32_t>(group), name.empty() ? "$FusionHUD_QuestGameOther" : std::string(name)};
}
}
