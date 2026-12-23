# Third-party components

## Bundled in this repository

| Files | Component | License | Notice |
|---|---|---|---|
| `assets/branding/FusionHUD/fonts/Audiowide-Regular.ttf` | Audiowide Regular, Brian J. Bonislawsky / Astigmatic | SIL Open Font License 1.1 | `assets/branding/FusionHUD/fonts/Audiowide-OFL.txt` |
| `assets/mcm/MCM.pex` (packed as `Scripts/MCM.pex` in `FusionHUD - Main.ba2`) | The `MCM` Papyrus script of Mod Configuration Menu by reg2k (registrator2000), Neanka and shadowslasher410 ([Nexus 21497](https://www.nexusmods.com/fallout4/mods/21497), [reg2k/f4mcm](https://github.com/reg2k/f4mcm)), unchanged | No licence; shipped with the MCM authors' permission | - |

## Installed from fusionui at build time

`fusionui_install_assets` and `fusionui_install_icon_packs` copy fusionui's fonts (Roboto, Inconsolata,
Jost, Chakra Petch, Barlow, Fusion Terminal Mono (Share Tech Mono with Cyrillic by Me2675), Railway and Cabin Bold for the Fallout: London style, Font
Awesome Free), icon packs and crosshair catalog next to the DLL, with their license files. See fusionui's
`THIRD_PARTY.md`.

## Fetched at build time (not in this repository)

| Package | License |
|---|---|
| CommonLibF4 (`lib/commonlibf4` submodule) | MIT |
| spdlog, nlohmann/json, Dear ImGui, stb (through fusionui), doctest (tests only) | MIT (stb: MIT or public domain) |

F4SE and Fallout 4 are not part of this project.
