#pragma once
// The stock LevelUpMenu stays open underneath with its Menu_mc hidden: the engine still fills its gridEntries, decides
// what is available and takes the pick (BGSCodeObj SelectPerk / GetPerkInfoByRank / CloseMenu). Its movie also plays
// the perks' own Vault Boys and the plates under them where the native frame lays them out. A mod routing LevelUpMenu
// elsewhere (Tales' perk cards) keeps it.
namespace fusionhud::perks {
    // kGameDataReady: chains LevelUpMenu::AdvanceMovie and registers the menu.
    void Install();
}
