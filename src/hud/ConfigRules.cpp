#include "hud/ConfigRules.h"

#include <algorithm>
#include <array>
#include <format>

namespace fusionhud::config {
    namespace {
        constexpr Setting Toggle(std::string_view section, std::string_view key, Words label, Words help, bool on,
                                 Applies applies = Applies::Live) {
            return {section, key, label, help, Kind::Toggle, on ? "1" : "0", 0, 1, 1, {}, applies};
        }
        constexpr Setting Pick(std::string_view section, std::string_view key, Words label, Words help,
                               std::string_view fallback, std::span<const Choice> choices) {
            return {section, key, label, help, Kind::Choice, fallback, 0, 0, 0, choices};
        }
        constexpr Setting Color(std::string_view section, std::string_view key, Words label, Words help,
                                std::string_view fallback, std::string_view selects) {
            return {section, key, label, help, Kind::Color, fallback, 0, 255, 1, {}, Applies::Live, selects};
        }
        constexpr Setting Int(std::string_view section, std::string_view key, Words label, Words help,
                              std::string_view fallback, double min, double max, Applies applies) {
            return {section, key, label, help, Kind::Int, fallback, min, max, 1, {}, applies};
        }
        constexpr Setting Float(std::string_view section, std::string_view key, Words label, Words help,
                                std::string_view fallback, double min, double max, double step, Applies applies) {
            return {section, key, label, help, Kind::Float, fallback, min, max, step, {}, applies};
        }
        // A hotkey on the Keybindings page (keybinds::Add), its keyboard and controller keys edited here too.
        constexpr Setting Hotkey(std::string_view id, Words label, Words help) { return {"", id, label, help, Kind::Key}; }
        constexpr Setting Action(std::string_view id, Words label, Words help) {
            return {"", id, label, help, Kind::Action};
        }

        constexpr std::array elementChoices{Choice{"on", Text("$FusionHUD_OptOn", "On")}, Choice{"hud", Text("$FusionHUD_OptHudOnly", "HUD Only")}, Choice{"hints", Text("$FusionHUD_OptPipBoyHotkeyHintsOnly", "Pip-Boy Hotkey Hints Only")}, Choice{"off", Text("$FusionHUD_OptOff", "Off")}};
        constexpr std::array hintsOnly{
            Override{"Workshop", "bEnabled", false}, Override{"AreaLoot", "bEnabled", false},
            // The workbench's own switches act even with its list off, as HUD Only knows.
            Override{"Workbench", "bAdvancedModDescriptions", false}, Override{"Workbench", "bConfirmPanel", false},
            Override{"Workbench", "bCraftQuantity", false}, Override{"Workbench", "bQuickFree", false}, Override{"Workbench", "bScrapItems", false},
            Override{"Status", "bEnabled", false}, Override{"Status", "bObjectivePopups", true}, Override{"Notifications", "bEnabled", false}, Override{"LocationName", "bEnabled", false}, Override{"Subtitles", "bEnabled", false}, Override{"Experience", "bEnabled", false}, Override{"WeaponCondition", "bEnabled", false}, Override{"Clock", "bEnabled", false}, Override{"DeathTracker", "bDeaths", false}, Override{"DeathTracker", "bKnockdowns", false},
            Override{"Crosshair", "bEnabled", false}, Override{"DamageNumbers", "bEnabled", false}, Override{"ItemHover", "bEnabled", false},
            Override{"ItemHover", "bStats", false}, Override{"Healthbars", "bEnemies", false},
            Override{"Healthbars", "bAllies", false}, Override{"Healthbars", "bNeutrals", false},
            Override{"TargetPanel", "bEnabled", false}, Override{"QuickLoot", "bEnabled", false}, Override{"QuickLoot", "bHideCompletely", false},
            Override{"QuickLoot", "bStats", false}, Override{"PipboyTabs", "bEnabled", false},
            Override{"InspectCard", "bEnabled", false}, Override{"InspectRename", "bEnabled", false}, Override{"Heal", "bEnabled", false}, Override{"AidUse", "bEnabled", false}, Override{"SleepWait", "bEnabled", false}, Override{"LooksMenu", "bEnabled", false}, Override{"SpecialMenu", "bEnabled", false}, Override{"PerkChart", "bEnabled", false}, Override{"Favorites", "bEnabled", false}, Override{"MessageBoxes", "bEnabled", false}, Override{"Dialogue", "bEnabled", false}, Override{"Books", "bEnabled", false}, Override{"MainMenu", "bEnabled", false}, Override{"PauseMenu", "bEnabled", false}, Override{"Transfer", "bEnabled", false}, Override{"ItemLists", "bEnabled", false},Override{"DeathScreen", "bEnabled", false}, Override{"LoadScreen", "bEnabled", false}, Override{"Lockpicking", "bEnabled", false}, Override{"Terminals", "bEnabled", false}, Override{"VATS", "bEnabled", false}, Override{"Scope", "bEnabled", false}, Override{"Workbench", "bEnabled", false}, Override{"QuickBoy", "bEnabled", false}, Override{"QuickBoy", "bPadSwitchesView", false},
        };

        // Conditions stay: Fallout 76 shows them.
        constexpr std::array fallout76Only{
            Override{"ItemLists", "bColumnWeight", false}, Override{"ItemLists", "bColumnValue", false},
            Override{"ItemLists", "bColumnValuePerWeight", false}, Override{"ItemLists", "bColumnCount", false},
            Override{"ItemLists", "bColumnStackWeight", false}, Override{"ItemLists", "bColumnDamage", false},
            Override{"ItemLists", "bColumnDPS", false}, Override{"ItemLists", "bColumnArmor", false}, Override{"ItemLists", "bColumnFireRate", false},
            Override{"ItemLists", "bColumnRange", false}, Override{"ItemLists", "bColumnAccuracy", false},
            Override{"ItemLists", "bColumnHealth", false}, Override{"ItemLists", "bColumnRads", false}, Override{"ItemLists", "bColumnSpeed", false},
            Override{"ItemLists", "bColumnDividers", false}, Override{"ItemLists", "bRadBadge", false},
            Override{"ItemLists", "bFavoriteNumbers", false}, Override{"ItemLists", "bCardDPS", false},
            Override{"ItemLists", "bCardValuePerWeight", false}, Override{"ItemLists", "bCardFormID", false}, Override{"ItemLists", "bSearch", false},
            Override{"PipboyList", "bListEnhancements", false}, Override{"ReadTracking", "bEnabled", false},
            Override{"QuickLoot", "bListEnhancements", false}, Override{"QuickLoot", "bStats", false}, Override{"QuickLoot", "bPinQuestItems", false},
            Override{"QuickLoot", "bPinLegendary", false}, Override{"QuickLoot", "bPinCaps", false}, Override{"QuickLoot", "bPinAmmo", false},
            Override{"ItemHover", "bStats", false},
            Override{"ItemHover", "bValuePerWeight", false}, Override{"ItemHover", "bAmmo", false}, Override{"AidUse", "bEnabled", false},
            Override{"TargetPanel", "bEnabled", false}, Override{"Compass", "bEnabled", false}, Override{"Status", "bShowEquippedWeapon", false},
            Override{"Status", "bShowAmmoName", false}, Override{"Status", "bShowGrenadeName", false},
            Override{"Crosshair", "bWeaponReticles", false}, Override{"Favorites", "bMouseCursor", false},
            Override{"Workbench", "bModSubtitles", false},
            Override{"QuickLoot", "sComponents", false, "none"}, Override{"Icons", "sStyle", false, "none"}, Override{"Favorites", "sWheels", false, "1"},
        };

        constexpr Setting Link(std::string_view section, std::string_view key, Words label) {
            return {section, key, label, "", Kind::Link};
        }

        constexpr std::array styles{Choice{"auto", Text("$FusionHUD_OptAutomatic", "Automatic")}, Choice{"fo76", Text("$FusionHUD_OptFallout76", "Fallout 76")}, Choice{"fo76minimal", Text("$FusionHUD_OptFallout76Minimal", "Fallout 76 Minimal")},
                                    Choice{"fo4", Text("$FusionHUD_OptFallout4", "Fallout 4")}, Choice{"london", Text("$FusionHUD_OptFalloutLondon", "Fallout: London")},
                                    Choice{"fnv",Text("$FusionHUD_OptFallout3NewVegas", "Fallout 3 / New Vegas")}, Choice{"skyrim", Text("$FusionHUD_OptSkyrim", "Skyrim")}, Choice{"starfield", Text("$FusionHUD_OptStarfield", "Starfield")}};

        constexpr std::array colorSchemes{Choice{"hud", Text("$FusionHUD_OptHUDColor", "HUD Color")}, Choice{"dark", Text("$FusionHUD_OptDark", "Dark")}, Choice{"fo76", Text("$FusionHUD_OptFallout76", "Fallout 76")},
                                          Choice{"starfield", Text("$FusionHUD_OptStarfield", "Starfield")}, Choice{"custom", Text("$FusionHUD_OptCustom", "Custom")}};
        // Keys follow fusionui::colorblind::kPalettes.
        constexpr std::array colorblindModes{Choice{"off", Text("$FusionHUD_OptOff", "Off")}, Choice{"okabe-ito", Text("$FusionHUD_OptOkabeIto", "Okabe-Ito")},
                                             Choice{"tol-bright", Text("$FusionHUD_OptTolBright", "Tol Bright")}, Choice{"tol-muted", Text("$FusionHUD_OptTolMuted", "Tol Muted")}};

        constexpr std::array iconColors{Choice{"colored", Text("$FusionHUD_OptColorized", "Colorized")}, Choice{"monochrome", Text("$FusionHUD_OptMonochrome", "Monochrome")}};

        constexpr std::array globals{
            Pick("General", "sElements", Text("$FusionHUD_OptFusionHUDElements", "Fusion HUD Elements"), Text("$FusionHUD_OptGeneral_sElements_Help", "On draws every feature; HUD Only keeps Fallout 4's own menus and Pip-Boy; Hints Only keeps just the Pip-Boy hint bar; Off draws nothing."),
                 "on", elementChoices),
            Toggle("General", "bFallout76Only", Text("$FusionHUD_OptFallout76Only", "Fallout 76 Features Only"), Text("$FusionHUD_OptGeneral_bFallout76Only_Help", "Hides what Fallout 76 does not have: item list columns (condition stays), item icons, search, sorting extras, folders, junk components, extra card rows, the target details panel and the advanced compass. Your settings are kept for when you turn it off."), false),
            Pick("General", "sStyle", Text("$FusionHUD_OptStyle", "Style"), Text("$FusionHUD_OptGeneral_sStyle_Help", "Layout, fonts and frames of the HUD; Automatic follows the converted game whose world you are in, then the Pip-Boy you wear or a mod's choice, else Fallout 76."),
                 "auto", styles),
            Toggle("General", "bStyleFollowsPipboy", Text("$FusionHUD_OptStyleFollowsPipBoy", "Style Follows Pip-Boy"), Text("$FusionHUD_OptGeneral_bStyleFollowsPipboy_Help", "With Style on Automatic, the style follows the Pip-Boy model you wear."),
                   true),
            Pick("General", "sColorScheme", Text("$FusionHUD_OptColorScheme", "Color Scheme"), Text("$FusionHUD_OptGeneral_sColorScheme_Help", "Your HUD color, Fallout 76's golds and creams in the Fallout 76 styles, Starfield's whites and greys in every style, or Custom: your own colors in every Fusion window. A Custom color wins over Colorblind, the highlight color and the background color; a team or Quick-Boy color you set yourself stays."),
                 "hud", colorSchemes),
            Pick("General", "sColorblind", Text("$FusionHUD_OptColorblind", "Colorblind"), Text("$FusionHUD_OptGeneral_sColorblind_Help", "Enemies, friends, quests and map locations in colors every color vision tells apart, in every style and in Fusion Map. Your HUD color and color scheme stay."),
                 "off", colorblindModes),
            Setting{"General", "sHighlightColor", Text("$FusionHUD_OptHighlightColor", "Highlight Color"), Text("$FusionHUD_OptGeneral_sHighlightColor_Help", "Titles and selection highlights of the Fallout 76 styles. Automatic is a darker shade of the HUD color (Fallout 76's gold under its color scheme)."),
                    Kind::Highlight, "auto"},
            Int("General", "iShadowOpacity", Text("$FusionHUD_OptShadowOpacity", "Shadow Opacity"), Text("$FusionHUD_OptGeneral_iShadowOpacity_Help", "Fallout 4 style: how dark the HUD's drop shadow is, in percent."), "100", 0, 100, Applies::Live),
            Toggle("General", "bCrtEffect", Text("$FusionHUD_OptHUDCrtEffect", "HUD CRT Effect"), Text("$FusionHUD_OptGeneral_bCrtEffect_Help", "Scanlines, glow, a rolling bar and a faint flicker over the HUD, dialogue, prompts, message boxes and Fusion Map's minimap, as on the Pip-Boy's screen."), false),
            Action("hud.layout", Text("$FusionHUD_OptEditHUDLayout", "Edit HUD Layout"), Text("$FusionHUD_OptHudLayout_Help", "Move, resize and hide HUD pieces over sample content.")),
        };

        constexpr std::array statusMaster{
            Toggle("Status", "bEnabled", Text("$FusionHUD_OptHealthStatus", "Health Status"), Text("$FusionHUD_OptStatus_bEnabled_Help", "The native health, action point and status meters, compass and quest tracker."), true),
        };
        constexpr std::array distanceUnits{Choice{"metric", Text("$FusionHUD_OptMetric", "Metric")}, Choice{"imperial", Text("$FusionHUD_OptImperial", "Imperial")}, Choice{"generic", Text("$FusionHUD_OptGeneric", "Generic")}};
        constexpr std::array temperatureUnits{Choice{"auto", Text("$FusionHUD_OptAutomatic", "Automatic")}, Choice{"imperial", Text("$FusionHUD_OptImperial", "Imperial")}, Choice{"metric", Text("$FusionHUD_OptMetric", "Metric")}};
        constexpr std::array autoOnOff{Choice{"auto", Text("$FusionHUD_OptAutomatic", "Automatic")}, Choice{"on", Text("$FusionHUD_OptOn", "On")}, Choice{"off", Text("$FusionHUD_OptOff", "Off")}};
        constexpr std::array statusMeters{
            Toggle("Status", "bDynamicGrenadeIcon", Text("$FusionHUD_OptDynamicGrenadeIcon", "Dynamic Grenade Icon"), Text("$FusionHUD_OptStatus_bDynamicGrenadeIcon_Help", "Draw the grenade counter's icon from the equipped grenade or mine itself."), true),
            Toggle("Status", "bShowEquippedWeapon", Text("$FusionHUD_OptShowEquippedWeapon", "Show Equipped Weapon"), Text("$FusionHUD_OptStatus_bShowEquippedWeapon_Help", "A picture of the equipped gun, modded weapons too, beside the clip and reserve counts. Needs no durability mod."), false),
            Toggle("Status", "bShowAmmoName", Text("$FusionHUD_OptShowAmmoType", "Show Ammo Type"), Text("$FusionHUD_OptStatus_bShowAmmoName_Help", "The name of the rounds your gun loads, beside the clip and reserve counts. It follows weapon mods that change the ammo."), false),
            Toggle("Status", "bShowGrenadeName", Text("$FusionHUD_OptShowGrenadeName", "Show Grenade Name"), Text("$FusionHUD_OptStatus_bShowGrenadeName_Help", "The name of the equipped grenade or mine, beside its count."), false),
            Toggle("Status", "bReverseBars", Text("$FusionHUD_OptReverseBars", "Reverse AP and Needs Bars"), Text("$FusionHUD_OptStatus_bReverseBars_Help", "The AP, needs and weapon condition bars fill from the opposite end, so they empty in the other direction. The Pip-Boy's condition bars follow it. Native Equipment Condition's \"Flip Weapon CND bar\" sets the condition bar too."), false),
            Pick("Status", "sMagickaBar", Text("$FusionHUD_OptMagickaBar", "Magicka Bar"), Text("$FusionHUD_OptStatus_sMagickaBar_Help", "A magicka bar beside health and AP for mods with a magic system."),
                 "auto", autoOnOff),
            Pick("Status", "sHygieneMeter", Text("$FusionHUD_OptHygieneMeter", "Hygiene Meter"), Text("$FusionHUD_OptStatus_sHygieneMeter_Help", "Advanced Needs 76's hygiene, or any mod's, as a meter beside hunger and thirst. Automatic: shown unless HUDFramework is installed, which needs mods use for widgets of their own."),
                 "auto", autoOnOff),
            Pick("Status", "sBodyTemperature", Text("$FusionHUD_OptBodyTemperature", "Body Temperature"), Text("$FusionHUD_OptStatus_sBodyTemperature_Help", "Nuclear Winter's body temperature, or any mod's, as a number beside the needs meters. Automatic: shown unless HUDFramework is installed, which needs mods use for widgets of their own."),
                 "auto", autoOnOff),
            Pick("Status", "sOutsideTemperature", Text("$FusionHUD_OptOutsideTemperature", "Outside Temperature"), Text("$FusionHUD_OptStatus_sOutsideTemperature_Help", "The temperature around you from Nuclear Winter, or any mod, beside the needs meters. Automatic: shown unless HUDFramework is installed, which needs mods use for widgets of their own."),
                 "auto", autoOnOff),
            Pick("Status", "sWindSpeed", Text("$FusionHUD_OptWindSpeed", "Wind Speed"), Text("$FusionHUD_OptStatus_sWindSpeed_Help", "The wind speed around you from Nuclear Winter, or any mod, beside the needs meters. Automatic: shown unless HUDFramework is installed, which needs mods use for widgets of their own."),
                 "auto", autoOnOff),
            Pick("Status", "sTemperatureUnits", Text("$FusionHUD_OptTemperatureUnits", "Temperature and Wind Units"), Text("$FusionHUD_OptStatus_sTemperatureUnits_Help", "Imperial: °F and mph. Metric: °C and km/h. Automatic follows Nuclear Winter's own setting, imperial without it."),
                 "auto", temperatureUnits),
            Toggle("Status", "bDotIcons", Text("$FusionHUD_OptDamageOverTimeIcons", "Damage-over-Time Icons"), Text("$FusionHUD_OptStatus_bDotIcons_Help", "Fire, poison, bleed, radiation and cryo icons beside your health bar and the target's while they burn you or it, as in Fallout 76."), true),
            Toggle("Status", "bHealthBarSegments", Text("$FusionHUD_OptHealthBarSegments", "Health Bar Segments"), Text("$FusionHUD_OptStatus_bHealthBarSegments_Help", "Fallout 76 styles: dark lines split the health bar into five parts. Off: a plain bar."), true),
            Toggle("Status", "bEdgeHitFlash", Text("$FusionHUD_OptScreenEdgeHitFlash", "Screen-Edge Hit Flash"), Text("$FusionHUD_OptStatus_bEdgeHitFlash_Help", "When you are hit, the screen edge on the attacker's side flashes red, as in Fallout 76. Fallout 4's own direction arcs stay."), true),
            Toggle("Status", "bStockWidgets", Text("$FusionHUD_OptLimbAndPowerWarnings", "Limb and Power Warnings in Style"), Text("$FusionHUD_OptStatus_bStockWidgets_Help", "Fallout 4's crippled-limb Vault Boy takes the style's colour, and the power armor no-power warning shows as a plate in the style's look. Off: Fallout 4's own."), true),
            Toggle("Status", "bCarryWeightAlways", Text("$FusionHUD_OptCarryWeightAlways", "Carry Weight Outside Survival"), Text("$FusionHUD_OptStatus_bCarryWeightAlways_Help", "Your carry weight and limit by the bottom-right meters in every difficulty. Off: only in Survival or with a needs mod other than Tales from Appalachia."), false),
            Link("ContextualHUD", "sCarryWeight", Text("$FusionHUD_OptCarryWeight", "Carry Weight")),
            Float("Status", "fCarryWeightWarning", Text("$FusionHUD_OptCarryWeightWarning", "Carry Weight Warning %"), Text("$FusionHUD_OptStatus_fCarryWeightWarning_Help", "The carry weight turns yellow from this share of your limit, and red once you are over it."), "90", 1, 100, 1, Applies::Live),
            Float("Status", "fLimbFigureSeconds", Text("$FusionHUD_OptLimbFigureSeconds", "Hide Crippled-Limb Vault Boy After"), Text("$FusionHUD_OptStatus_fLimbFigureSeconds_Help", "Seconds the crippled-limb Vault Boy stays up while a limb stays crippled; it comes back when another limb is crippled or healed. 0: Fallout 4's own, up until every limb is healed."), "0", 0, 60, 1, Applies::Live),
        };
        constexpr std::array immersion{
            Toggle("Status", "bHideAmmo", Text("$FusionHUD_OptHideAmmoCounter", "Hide Ammo Counter"), Text("$FusionHUD_OptStatus_bHideAmmo_Help", "Immersion: never show the clip and reserve numbers."), false),
            Toggle("Status", "bHideGrenades", Text("$FusionHUD_OptHideGrenadeCounter", "Hide Grenade Counter"), Text("$FusionHUD_OptStatus_bHideGrenades_Help", "Immersion: never show the grenade or mine count."), false),
            Toggle("Status", "bHideNeeds", Text("$FusionHUD_OptHideNeeds", "Hide Needs Meters"), Text("$FusionHUD_OptStatus_bHideNeeds_Help5", "Immersion: never show the hunger, thirst, sleep and hygiene meters or the temperature and wind readouts."), false),
        };
        // Keys follow contextual::kKeys; the master's off is Always.
        constexpr std::array contextualMaster{
            Toggle("ContextualHUD", "bEnabled", Text("$FusionHUD_OptFadeHUDWhenNotNeeded", "Fade HUD When Not Needed"), Text("$FusionHUD_OptContextualHUD_bEnabled_Help2", "Parts set to Contextual fade out until they matter. Off, they always show; parts set to Hidden stay hidden."), false),
        };
        constexpr std::array contextualModes{Choice{"always", Text("$FusionHUD_OptAlways", "Always")}, Choice{"contextual", Text("$FusionHUD_OptContextual", "Contextual")}, Choice{"hidden", Text("$FusionHUD_OptHidden", "Hidden")}};
        constexpr std::array contextualElements{
            Pick("ContextualHUD", "sHealth", Text("$FusionHUD_OptHealth", "Health"), Text("$FusionHUD_OptContextualHUD_sHealth_Help", "Contextual: shows while health is not full and after it changes (radiation included)."), "contextual", contextualModes),
            Pick("ContextualHUD", "sActionPoints", Text("$FusionHUD_OptActionPoints", "Action Points"), Text("$FusionHUD_OptContextualHUD_sActionPoints_Help", "Contextual: shows while AP is not full and after it changes."),
                 "contextual", contextualModes),
            Pick("ContextualHUD", "sRads", Text("$FusionHUD_OptRadiation", "Radiation"), Text("$FusionHUD_OptContextualHUD_sRads_Help", "Contextual: shows after rads change and while they are high."),
                 "contextual", contextualModes),
            Pick("ContextualHUD", "sAmmo", Text("$FusionHUD_OptAmmoAndOverheat", "Ammo and Overheat"), Text("$FusionHUD_OptContextualHUD_sAmmo_Help", "Contextual: shows when the clip or reserve changes or you draw a weapon."),
                 "contextual", contextualModes),
            Pick("ContextualHUD", "sCondition", Text("$FusionHUD_OptWeaponCondition", "Weapon Condition"), Text("$FusionHUD_OptContextualHUD_sCondition_Help", "Contextual: shows when the condition changes or you draw a weapon."), "contextual",
                 contextualModes),
            Pick("ContextualHUD", "sGrenades", Text("$FusionHUD_OptGrenadeCounter", "Grenade Counter"), Text("$FusionHUD_OptContextualHUD_sGrenades_Help", "Contextual: shows when the grenade count changes or you draw a weapon."),
                 "contextual", contextualModes),
            Pick("ContextualHUD", "sNeeds", Text("$FusionHUD_OptNeedsMeters", "Needs Meters"), Text("$FusionHUD_OptContextualHUD_sNeeds_Help2", "Contextual: shows after needs change and while one runs low or you are tired."), "contextual",
                 contextualModes),
            Pick("ContextualHUD", "sCarryWeight", Text("$FusionHUD_OptCarryWeight", "Carry Weight"), Text("$FusionHUD_OptContextualHUD_sCarryWeight_Help", "Contextual: shows after your carry weight changes and while you are near or over your limit."), "contextual",
                 contextualModes),
            Pick("ContextualHUD", "sEffects", Text("$FusionHUD_OptStatusEffectIcons", "Status Effect Icons"), Text("$FusionHUD_OptContextualHUD_sEffects_Help", "Contextual: shows when an effect is added or removed."),
                 "contextual", contextualModes),
            Pick("ContextualHUD", "sMagicka", Text("$FusionHUD_OptMagicka", "Magicka"), Text("$FusionHUD_OptContextualHUD_sMagicka_Help", "Contextual: shows while magicka is not full and after it changes."),
                 "contextual", contextualModes),
            Pick("ContextualHUD", "sCompass", Text("$FusionHUD_OptCompass", "Compass"), Text("$FusionHUD_OptContextualHUD_sCompass_Help", "Contextual: shows with the whole HUD and when an objective is added or completed."),
                 "always", contextualModes),
            Pick("ContextualHUD", "sCrosshair", Text("$FusionHUD_OptCrosshair", "Crosshair"), Text("$FusionHUD_OptContextualHUD_sCrosshair_Help", "Contextual: shows with the whole HUD and over something you can use or command."), "always", contextualModes),
            Pick("ContextualHUD", "sQuests", Text("$FusionHUD_OptQuestTracker", "Quest Tracker"), Text("$FusionHUD_OptContextualHUD_sQuests_Help", "Contextual: shows when an objective is added or completed."),
                 "contextual", contextualModes),
            Pick("ContextualHUD", "sExperience", Text("$FusionHUD_OptXPAndLevel", "XP and Level"), Text("$FusionHUD_OptContextualHUD_sExperience_Help", "Contextual: shows while an XP gain or level-up plays."),
                 "contextual", contextualModes),
            Pick("ContextualHUD", "sHintBar", Text("$FusionHUD_OptHotkeyHintBar", "Hotkey Hint Bar"), Text("$FusionHUD_OptContextualHUD_sHintBar_Help", "Contextual: shows when its hints change; menus always keep it up."),
                 "contextual", contextualModes),
        };
        constexpr std::array contextualTiming{
            Float("ContextualHUD", "fFadeDelay", Text("$FusionHUD_OptDelayBeforeFading", "Delay Before Fading"), Text("$FusionHUD_OptContextualHUD_fFadeDelay_Help", "Seconds an element stays up after the last thing that needed it."), "4", 0, 30, 0.5, Applies::Live),
            Float("ContextualHUD", "fFadeDuration", Text("$FusionHUD_OptFadeDuration", "Fade Duration"), Text("$FusionHUD_OptContextualHUD_fFadeDuration_Help", "Seconds to fade an element out or back in."), "0.5", 0, 5, 0.1,
                  Applies::Live),
        };
        constexpr std::array contextualThresholds{
            Float("ContextualHUD", "fHealthShowBelow", Text("$FusionHUD_OptHealthShowBelow", "Health: Show Only Below %"), Text("$FusionHUD_OptContextualHUD_fHealthShowBelow_Help", "Above 0, contextual health ignores every other trigger (damage, weapons, combat) and shows only while it is under this share of its maximum; 100 shows it on any loss. 0 keeps the usual triggers."), "0", 0, 100, 5, Applies::Live),
            Float("ContextualHUD", "fActionPointsShowBelow", Text("$FusionHUD_OptActionPointsShowBelow", "Action Points: Show Only Below %"), Text("$FusionHUD_OptContextualHUD_fActionPointsShowBelow_Help", "Above 0, contextual AP ignores every other trigger (weapons, combat, sprinting) and shows only while it is under this share of its maximum; 100 shows it on any loss. 0 keeps the usual triggers."), "0", 0, 100, 5, Applies::Live),
        };
        // Hidden holds with the Contextual HUD off too, so its rows do not wait for the switch.
        constexpr std::array contextualGroups{Group{Text("$FusionHUD_OptElementsAlwaysContextualHidden", "Elements (Always / Contextual / Hidden)"), contextualElements, true},
                                              Group{Text("$FusionHUD_OptStrictHealthAndAP", "Strict Health and AP"), contextualThresholds},
                                              Group{Text("$FusionHUD_OptImmersion", "Immersion"), immersion, true},
                                              Group{Text("$FusionHUD_OptTiming", "Timing"), contextualTiming}};
        constexpr std::array questTracker{
            Toggle("Status", "bQuestDetails", Text("$FusionHUD_OptQuestTrackerDetails", "Quest Tracker Details"), Text("$FusionHUD_OptStatus_bQuestDetails_Help", "Fallout 76's tracker extras: an icon per quest type, timers that turn red in their last minute, objective meters, and COMPLETED, FAILED, OPTIONAL and OR rows."), true),
            Toggle("Status", "bObjectivePopups", Text("$FusionHUD_OptFallout4ObjectivePopups", "Fallout 4 Objective Popups"), Text("$FusionHUD_OptStatus_bObjectivePopups_Help", "Also show Fallout 4's objective list when objectives change."), false),
        };
        constexpr std::array statusGroups{Group{Text("$FusionHUD_OptMeters", "Meters"), statusMeters}};
        constexpr std::array questTrackerGroups{Group{Text("$FusionHUD_OptQuestTracker", "Quest Tracker"), questTracker}};
        constexpr std::array powerArmorHud{
            Toggle("Status", "bPowerArmorNormalHud", Text("$FusionHUD_OptPowerArmorNormalHud", "Normal HUD in Power Armor"), Text("$FusionHUD_OptStatus_bPowerArmorNormalHud_Help", "Hide the power armor helmet's own HUD (its dials and visor display) and show this HUD as outside the armor, with a fusion core gauge: charge, spare cores and a warning when the core is empty."), false),
        };
        constexpr std::array powerArmorHudGroups{Group{Text("$FusionHUD_OptPowerArmor", "Power Armor"), powerArmorHud}};
        constexpr std::array weaponConditionMaster{
            Toggle("WeaponCondition", "bEnabled", Text("$FusionHUD_OptWeaponCondition", "Weapon Condition"), Text("$FusionHUD_OptWeaponCondition_bEnabled_Help", "Show the equipped weapon's condition when a mod reports it."), true),
        };
        constexpr std::array conditionLabels{
            Choice{"style", Text("$FusionHUD_OptCndStyle", "Style Default")},
            Choice{"icon", Text("$FusionHUD_OptCndIcon", "Icon Only")},
            Choice{"text", Text("$FusionHUD_OptCndText", "Text Only")},
            Choice{"both", Text("$FusionHUD_OptCndBoth", "Icon and Text")},
            Choice{"none", Text("$FusionHUD_OptCndNone", "Neither")}};
        constexpr std::array conditionStyles{Choice{"bar", Text("$FusionHUD_OptBar", "Bar")}, Choice{"weapon", Text("$FusionHUD_OptWeapon", "Weapon")},
                                             Choice{"nv", Text("$FusionHUD_OptNewVegas", "New Vegas")}};
        constexpr std::array conditionDirections{Choice{"auto", Text("$FusionHUD_OptAutomatic", "Automatic")}, Choice{"left", Text("$FusionHUD_OptFillFromLeft", "Fill from Left")},
                                                 Choice{"right", Text("$FusionHUD_OptFillFromRight", "Fill from Right")}};
        constexpr std::array weaponCondition{
            Pick("WeaponCondition", "sStyle", Text("$FusionHUD_OptConditionDisplay", "Condition Display"), Text("$FusionHUD_OptWeaponCondition_sStyle_Help", "Show a bar or a weapon image that darkens as condition drops. New Vegas uses a continuous bar with a threshold notch in the Fallout 3 / New Vegas HUD. Other HUD styles use their normal bar."),
                 "bar", conditionStyles),
            Pick("WeaponCondition", "sDirection", Text("$FusionHUD_OptConditionDirection", "Condition Bar Direction"), Text("$FusionHUD_OptWeaponCondition_sDirection_Help", "Which end the condition bar fills from, separate from the other bars. Automatic follows the HUD style and Reverse AP and Needs Bars. A weapon picture darkens from the other end."),
                 "auto", conditionDirections),
            Pick("WeaponCondition", "sLabel", Text("$FusionHUD_OptConditionLabel", "Bar Label"), Text("$FusionHUD_OptConditionLabelHelp", "Choose the icon and text shown with the condition bar."), "style", conditionLabels),
            Toggle("WeaponCondition", "bShowPercent", Text("$FusionHUD_OptCndPercent", "Show Percentage"), Text("$FusionHUD_OptCndPercentHelp", "Show remaining condition, including values above 100%."), false),
            Toggle("WeaponCondition", "bSwapSides", Text("$FusionHUD_OptCndSwap", "Swap Sides"), Text("$FusionHUD_OptCndSwapHelp", "Exchange the positions of the label and percentage without reversing the bar."), false),
        };
        constexpr std::array weaponConditionGroups{Group{Text("$FusionHUD_OptDisplay", "Display"), weaponCondition}};
        constexpr std::array clockMaster{
            Toggle("Clock", "bEnabled", Text("$FusionHUD_OptClock", "Day, Date & Time"), Text("$FusionHUD_OptClock_bEnabled_Help", "The game's weekday, date and time in an upper corner of the HUD. Move, resize or hide it in each style with Edit HUD Layout."), false),
        };
        constexpr std::array clockCorners{Choice{"right", Text("$FusionHUD_OptUpperRight", "Upper Right")}, Choice{"left", Text("$FusionHUD_OptUpperLeft", "Upper Left")}};
        constexpr std::array clockTimes{Choice{"12", Text("$FusionHUD_Opt12Hour", "12-Hour (AM / PM)")}, Choice{"24", Text("$FusionHUD_Opt24Hour", "24-Hour")}};
        constexpr std::array clockRows{
            Pick("Clock", "sCorner", Text("$FusionHUD_OptCorner", "Corner"), Text("$FusionHUD_OptClock_sCorner_Help", "The upper corner it sits in. What the style shows there, such as the quest tracker, moves down."), "right", clockCorners),
            Toggle("Clock", "bWeekday", Text("$FusionHUD_OptWeekday", "Weekday"), Text("$FusionHUD_OptClock_bWeekday_Help", "Show the day of the week."), true),
            Toggle("Clock", "bDate", Text("$FusionHUD_OptDate", "Date"), Text("$FusionHUD_OptClock_bDate_Help", "Show the day, month and year."), true),
            Toggle("Clock", "bTime", Text("$FusionHUD_OptTime", "Time"), Text("$FusionHUD_OptClock_bTime_Help", "Show the time of day."), true),
            Pick("Clock", "sTimeFormat", Text("$FusionHUD_OptTimeFormat", "Time Format"), Text("$FusionHUD_OptClock_sTimeFormat_Help", "2:05 PM or 14:05."), "12", clockTimes),
        };
        constexpr std::array clockGroups{Group{Text("$FusionHUD_OptDisplay", "Display"), clockRows}};
        constexpr std::array deathTrackerRows{
            Toggle("DeathTracker", "bDeaths", Text("$FusionHUD_OptShowDeaths", "Show Deaths"), Text("$FusionHUD_OptDeathTracker_bDeaths_Help", "Every time your character died, at the left edge of the HUD. Kept per character outside the save, so loading an older save never takes a death back."), false),
            Toggle("DeathTracker", "bKnockdowns", Text("$FusionHUD_OptShowKnockdowns", "Show Times Knocked Down"), Text("$FusionHUD_OptDeathTracker_bKnockdowns_Help", "Times you went down and waited for a revive. Only a mod that knocks you down counts them, such as B21 Respawn."), false),
        };
        constexpr std::array deathTrackerGroups{Group{Text("$FusionHUD_OptDisplay", "Display"), deathTrackerRows}};
        constexpr std::array experienceMaster{
            Toggle("Experience", "bEnabled", Text("$FusionHUD_OptFusionXPBar", "Fusion XP Bar"), Text("$FusionHUD_OptExperience_bEnabled_Help", "Draw XP gains and level-ups in the HUD's style instead of Fallout 4's XP meter."), true),
        };

        constexpr std::array advancedCompassMaster{
            Toggle("Compass", "bEnabled", Text("$FusionHUD_OptAdvancedCompass", "Advanced Compass"), Text("$FusionHUD_OptCompass_bEnabled_Help", "Turns on every option below and adds distances to quest and location markers."), false),
        };
        constexpr std::array compassColors{Choice{"hud", Text("$FusionHUD_OptHUDColor", "HUD Color")}, Choice{"white", Text("$FusionHUD_OptWhite", "White")}, Choice{"green", Text("$FusionHUD_OptGreen", "Green")},
                                           Choice{"cyan", Text("$FusionHUD_OptCyan", "Cyan")}, Choice{"blue", Text("$FusionHUD_OptBlue", "Blue")}, Choice{"yellow", Text("$FusionHUD_OptYellow", "Yellow")},
                                           Choice{"purple", Text("$FusionHUD_OptPurple", "Purple")}, Choice{"custom", Text("$FusionHUD_OptCustom", "Custom")}};
        constexpr std::array neutralFilters{Choice{"all", Text("$FusionHUD_OptEveryNonHostileNPC", "Every Non-Hostile NPC")}, Choice{"notable", Text("$FusionHUD_OptNamedMerchantsAndEssential", "Named, Merchants and Essential")}};
        constexpr std::array heightArrows{Choice{"off", Text("$FusionHUD_OptOff", "Off")}, Choice{"focused", Text("$FusionHUD_OptFocusedMarkerOnly", "Focused Marker Only")}, Choice{"all", Text("$FusionHUD_OptEveryMarker", "Every Marker")}};
        constexpr std::array arrowStyles{Choice{"modern", Text("$FusionHUD_OptModernArrows", "Modern Arrows")}, Choice{"vanilla", Text("$FusionHUD_OptFallout4Chevrons", "Fallout 4 Chevrons")}};
        // Every row below is an Advanced Compass option: it shows only while [Compass] bEnabled is on.
        constexpr std::array compassLabels{
            Toggle("Compass", "bQuestLabels", Text("$FusionHUD_OptQuestLabels", "Quest Labels"), Text("$FusionHUD_OptCompass_bQuestLabels_Help", "Quest markers show the tracked objective's text."), false),
            Toggle("Compass", "bEnemyDistance", Text("$FusionHUD_OptEnemyDistance", "Enemy Distance"), Text("$FusionHUD_OptCompass_bEnemyDistance_Help", "Hostiles on the compass show their distance."), false),
            Toggle("Compass", "bEnemyNames", Text("$FusionHUD_OptEnemyNames", "NPC Names"), Text("$FusionHUD_OptCompass_bEnemyNames_Help", "Enemies, your team, allies and neutral NPCs on the compass show their name."), false),
            Toggle("Compass", "bEnemyLevels", Text("$FusionHUD_OptEnemyLevels", "Enemy Levels"), Text("$FusionHUD_OptCompass_bEnemyLevels_Help", "Hostiles on the compass show their level."), false),
            Toggle("Compass", "bLocationNames", Text("$FusionHUD_OptLocationNames", "Location Names"), Text("$FusionHUD_OptCompass_bLocationNames_Help", "Each location's name over its compass marker."), false),
        };
        constexpr std::array compassHeight{
            Pick("Compass", "sHeightArrows", Text("$FusionHUD_OptHeightArrows", "Height Arrows"), Text("$FusionHUD_OptCompass_sHeightArrows_Help", "A small arrow beside a marker's distance when it is above or below you."), "off", heightArrows),
            Pick("Compass", "sArrowStyle", Text("$FusionHUD_OptHeightArrowStyle", "Height Arrow Style"), Text("$FusionHUD_OptCompass_sArrowStyle_Help", "Solid modern arrows, or Fallout 4's own chevrons."), "modern",
                 arrowStyles),
        };
        constexpr std::array compassTeam{
            Toggle("Compass", "bTeam", Text("$FusionHUD_OptTeamOnCompass", "Team on Compass"), Text("$FusionHUD_OptCompass_bTeam_Help", "Your team and companions get their own dot color."), false),
            Pick("Compass", "sTeamColor", Text("$FusionHUD_OptTeamColor", "Team Color"), Text("$FusionHUD_OptCompass_sTeamColor_Help", "The team dots' color."), "cyan", compassColors),
            Color("Compass", "iTeamColor", Text("$FusionHUD_OptCustomTeamColor", "Custom Team Color"), Text("$FusionHUD_OptCompass_iTeamColor_Help", "Used when Team Color is Custom; picking a color selects it."),
                  "5EDBFF", "sTeamColor=custom"),
        };
        constexpr std::array compassFollowers{
            Toggle("Compass", "bFollowers", Text("$FusionHUD_OptFollowersOnCompass", "Followers on Compass"), Text("$FusionHUD_OptCompass_bFollowers_Help", "Dots for nearby friendly actors."), false),
            Pick("Compass", "sFollowerColor", Text("$FusionHUD_OptFollowerColor", "Follower Color"), Text("$FusionHUD_OptCompass_sFollowerColor_Help", "The follower dots' color."), "green", compassColors),
            Color("Compass", "iFollowerColor", Text("$FusionHUD_OptCustomFollowerColor", "Custom Follower Color"), Text("$FusionHUD_OptCompass_iFollowerColor_Help", "Used when Follower Color is Custom; picking a color selects it."), "6EE06E", "sFollowerColor=custom"),
        };
        constexpr std::array compassNeutrals{
            Toggle("Compass", "bNeutrals", Text("$FusionHUD_OptNeutralNPCsOnCompass", "Neutral NPCs on Compass"), Text("$FusionHUD_OptCompass_bNeutrals_Help", "Dots for nearby neutral NPCs."), false),
            Pick("Compass", "sNeutralFilter", Text("$FusionHUD_OptNeutralNPCsShown", "Neutral NPCs Shown"), Text("$FusionHUD_OptCompass_sNeutralFilter_Help", "Every non-hostile NPC, or only named characters, merchants and essential characters."), "all", neutralFilters),
            Pick("Compass", "sNeutralColor", Text("$FusionHUD_OptNeutralColor", "Neutral Color"), Text("$FusionHUD_OptCompass_sNeutralColor_Help", "The neutral dots' color."), "yellow", compassColors),
            Color("Compass", "iNeutralColor", Text("$FusionHUD_OptCustomNeutralColor", "Custom Neutral Color"), Text("$FusionHUD_OptCompass_iNeutralColor_Help", "Used when Neutral Color is Custom; picking a color selects it."), "FFE14D", "sNeutralColor=custom"),
        };
        constexpr std::array compassPowerArmor{
            Toggle("Compass", "bPowerArmor", Text("$FusionHUD_OptPowerArmorOnCompass", "Power Armor on Compass"), Text("$FusionHUD_OptCompass_bPowerArmor_Help", "A marker with distance on the power armor you last stepped out of."), false),
        };
        constexpr std::array corpseFilters{Choice{"kills", Text("$FusionHUD_OptYourAndYourFollowersKills", "Your and Your Followers' Kills")}, Choice{"all", Text("$FusionHUD_OptEveryCorpseWithLoot", "Every Corpse with Loot")}};
        constexpr std::array compassCorpses{
            Toggle("Compass", "bCorpses", Text("$FusionHUD_OptCorpsesOnCompass", "Corpses on Compass"), Text("$FusionHUD_OptCompass_bCorpses_Help", "A marker with its distance on each nearby corpse that still holds loot."), false),
            Pick("Compass", "sCorpseFilter", Text("$FusionHUD_OptCorpsesShown", "Corpses Shown"), Text("$FusionHUD_OptCompass_sCorpseFilter_Help", "Only corpses you or your followers killed this session, or every corpse with loot."), "kills", corpseFilters),
        };
        constexpr std::array compassBasics{
            Link("ContextualHUD", "sCompass", Text("$FusionHUD_OptCompass", "Compass")),
            Toggle("Status", "bCompassLocationIcons", Text("$FusionHUD_OptCompassLocationIcons", "Compass Location Icons"), Text("$FusionHUD_OptStatus_bLocationIcons_Help", "Locations show their map icon on the compass instead of Fallout 3 / New Vegas triangles."), true),
            Pick("Status", "sDistanceUnits", Text("$FusionHUD_OptDistanceUnits", "Distance Units"), Text("$FusionHUD_OptStatus_sDistanceUnits_Help", "How compass and world marker distances read: metres, feet and miles, or game units."),
                 "metric", distanceUnits),
            Toggle("Compass", "bShowDistances", Text("$FusionHUD_OptShowDistances", "Show Distances"),
                   Text("$FusionHUD_OptCompass_bShowDistances_Help", "Distances on the compass: quest, location, enemy, power armor, corpse and mod markers (such as vehicles). Off hides every one, with or without Advanced Compass."), true),
        };
        constexpr std::array advancedCompassGroups{Group{Text("$FusionHUD_OptCompass", "Compass"), compassBasics, true},
                                                   Group{Text("$FusionHUD_OptLabels", "Labels"), compassLabels}, Group{Text("$FusionHUD_OptHeightArrows", "Height Arrows"), compassHeight},
                                                   Group{Text("$FusionHUD_OptTeam", "Team"), compassTeam}, Group{Text("$FusionHUD_OptFollowers", "Followers"), compassFollowers},
                                                   Group{Text("$FusionHUD_OptNeutralNPCs", "Neutral NPCs"), compassNeutrals}, Group{Text("$FusionHUD_OptPowerArmor", "Power Armor"), compassPowerArmor},
                                                   Group{Text("$FusionHUD_OptCorpses", "Corpses"), compassCorpses}};
        // Keys follow hudrules::kWorldMarkerSettings.
        constexpr std::array worldMarkers{
            Toggle("WorldMarkers", "bQuest", Text("$FusionHUD_OptQuestTargets", "Quest Targets"), Text("$FusionHUD_OptWorldMarkers_bQuest_Help", "Markers over quest targets in the world, in the style's own art."), true),
            Toggle("WorldMarkers", "bCustom", Text("$FusionHUD_OptCustomMarker", "Custom Marker"), Text("$FusionHUD_OptWorldMarkers_bCustom_Help", "The marker you placed on the map, in the world."), true),
            Toggle("WorldMarkers", "bLocations", Text("$FusionHUD_OptLocations", "Locations"), Text("$FusionHUD_OptWorldMarkers_bLocations_Help", "Markers over nearby locations in the world."), true),
            Toggle("WorldMarkers", "bCompanions", Text("$FusionHUD_OptCompanions", "Companions"), Text("$FusionHUD_OptWorldMarkers_bCompanions_Help", "Markers over your companions and Dogmeat in the world."), true),
            Toggle("WorldMarkers", "bPowerArmor", Text("$FusionHUD_OptPowerArmor", "Power Armor"), Text("$FusionHUD_OptWorldMarkers_bPowerArmor_Help", "The marker over your power armor in the world."), true),
            Toggle("WorldMarkers", "bEnemies", Text("$FusionHUD_OptEnemies", "Enemies"), Text("$FusionHUD_OptWorldMarkers_bEnemies_Help", "Markers over enemies and the target you are tracking in the world."), true),
            Toggle("WorldMarkers", "bRecon", Text("$FusionHUD_OptReconTargets", "Recon Targets"), Text("$FusionHUD_OptWorldMarkers_bRecon_Help", "Markers over enemies a recon scope tagged."), true),
        };
        constexpr std::array worldMarkerQuests{
            Float("WorldMarkers", "fQuestDistance", Text("$FusionHUD_OptQuestMarkerDistance", "Quest Marker Distance"), Text("$FusionHUD_OptWorldMarkers_fQuestDistance_Help", "How far away quest targets stay visible, in game units; they fade with distance. 0 keeps the game's own distance (2000), 200000 covers the whole map."), "0", 0, 200000, 5000, Applies::Live),
        };
        constexpr std::array worldMarkerGroups{Group{Text("$FusionHUD_OptQuestTargets", "Quest Targets"), worldMarkerQuests}};

        constexpr std::array crosshairMaster{
            Toggle("Crosshair", "bEnabled", Text("$FusionHUD_OptFusionCrosshair", "Fusion Crosshair"), Text("$FusionHUD_OptCrosshair_bEnabled_Help", "Draw the crosshair in the Crosshair Style below, with its transitions and spread animation. Off, Fallout 4 or a crosshair mod draws its own."), true),
        };
        // Keys follow core::hud::ParseCrosshairSet; Auto is the HUD style's own.
        constexpr std::array crosshairSets{Choice{"auto", Text("$FusionHUD_OptAuto", "Auto")}, Choice{"fo76", Text("$FusionHUD_OptFallout76", "Fallout 76")}, Choice{"fo4", Text("$FusionHUD_OptFallout4", "Fallout 4")},
                                           Choice{"fnv", Text("$FusionHUD_OptFallout3NewVegas", "Fallout 3 / New Vegas")}, Choice{"skyrim", Text("$FusionHUD_OptSkyrim", "Skyrim")},
                                           Choice{"starfield", Text("$FusionHUD_OptStarfield", "Starfield")}};
        constexpr std::array hitMarkers{Choice{"auto", Text("$FusionHUD_OptAuto", "Auto")}, Choice{"fo76", Text("$FusionHUD_OptFallout76", "Fallout 76")}, Choice{"fo4", Text("$FusionHUD_OptFallout4", "Fallout 4")},
                                        Choice{"fo3nv", Text("$FusionHUD_OptFallout3NewVegas", "Fallout 3 / New Vegas")}, Choice{"skyrim", Text("$FusionHUD_OptSkyrim", "Skyrim")},
                                        Choice{"starfield", Text("$FusionHUD_OptStarfield", "Starfield")}};
        // Keys follow hudrules::ParseCameraCrosshair.
        constexpr std::array cameraCrosshair{Choice{"default", Text("$FusionHUD_OptSameAsAbove", "Same as Above")}, Choice{"drawn", Text("$FusionHUD_OptWeaponDrawn", "Weapon Drawn")},
                                             Choice{"hidden", Text("$FusionHUD_OptHidden", "Hidden")}};
        constexpr std::array crosshair{
            Pick("Crosshair", "sStyle", Text("$FusionHUD_OptCrosshairStyle", "Crosshair Style"), Text("$FusionHUD_OptCrosshair_sStyle_Help", "Whose crosshairs show. Auto follows the HUD style; a game keeps its crosshairs in every style, so New Vegas crosshairs can go with the Fallout 4 style."), "auto", crosshairSets),
            Toggle("Crosshair", "bAlwaysDot", Text("$FusionHUD_OptAlwaysUseDotCrosshair", "Always Use Dot Crosshair"), Text("$FusionHUD_OptCrosshair_bAlwaysDot_Help", "Show only the small centre dot, never the other crosshairs."), false),
            Toggle("Crosshair", "bHideHolsteredDot", Text("$FusionHUD_OptHideDotWhenHolstered", "Hide Dot When Holstered"), Text("$FusionHUD_OptCrosshair_bHideHolsteredDot_Help", "With the weapon put away, show no crosshair instead of the centre dot."), false),
            Toggle("Crosshair", "bHideCrosshair", Text("$FusionHUD_OptHideCrosshair", "Hide Crosshair"), Text("$FusionHUD_OptCrosshair_bHideCrosshair_Help", "Hide the aiming crosshair and its spread."), false),
            Toggle("Crosshair", "bHideDot", Text("$FusionHUD_OptHideDotCrosshair", "Hide Dot Crosshair"), Text("$FusionHUD_OptCrosshair_bHideDot_Help", "Hide the plain centre dot."), false),
            Pick("Crosshair", "sFirstPerson", Text("$FusionHUD_OptCrosshairFirstPerson", "First Person"), Text("$FusionHUD_OptCrosshair_sFirstPerson_Help", "The crosshair in first person. Same as Above follows the switches above; Weapon Drawn shows none with the weapon put away (activate and command still show); Hidden draws none at all."), "default", cameraCrosshair),
            Pick("Crosshair", "sThirdPerson", Text("$FusionHUD_OptCrosshairThirdPerson", "Third Person"), Text("$FusionHUD_OptCrosshair_sThirdPerson_Help", "The crosshair in third person. Same as Above follows the switches above; Weapon Drawn shows none with the weapon put away (activate and command still show); Hidden draws none at all."), "default", cameraCrosshair),
            Toggle("Crosshair", "bNoBloom", Text("$FusionHUD_OptDisableBloom", "Disable Bloom"), Text("$FusionHUD_OptCrosshair_bNoBloom_Help", "Keep the crosshair at its resting size, with no spread; accuracy is unchanged."), false),
            Toggle("Crosshair", "bWeaponReticles", Text("$FusionHUD_OptWeaponAwareCrosshair", "Weapon-Aware Crosshair"), Text("$FusionHUD_OptCrosshair_bWeaponReticles_Help", "Change the crosshair to suit the weapon in hand (rifle, shotgun, sniper, laser and more), drawn in the HUD style's own look. Pistols and melee keep the style's usual crosshair."), false),
            Pick("Crosshair", "sHitMarker", Text("$FusionHUD_OptHitMarkerStyle", "Hit Marker Style"), Text("$FusionHUD_OptCrosshair_sHitMarker_Help", "Whose hit, crit and kill markers show. Auto follows the HUD style; a game overrides it."), "auto", hitMarkers),
            Toggle("Crosshair", "bKillMarker", Text("$FusionHUD_OptKillMarkers", "Kill Markers"), Text("$FusionHUD_OptCrosshair_bKillMarker_Help", "Mark your killing blows. Off, a kill shows as a plain hit."), true),
        };
        constexpr std::array crosshairGroups{Group{Text("$FusionHUD_OptCrosshair", "Crosshair"), crosshair}};
        constexpr std::array damageMaster{
            Toggle("DamageNumbers", "bEnabled", Text("$FusionHUD_OptFloatingDamageNumbers", "Floating Damage Numbers"), Text("$FusionHUD_OptDamageNumbers_bEnabled_Help", "Show the health damage of each hit as a number."), true),
        };
        constexpr std::array damageColors{Choice{"hud", Text("$FusionHUD_OptHUDColor", "HUD Color")}, Choice{"red", Text("$FusionHUD_OptRed", "Red")}};
        constexpr std::array damageAnimations{Choice{"style", Text("$FusionHUD_OptDamageAnimStyle", "Style Default")}, Choice{"bounce", Text("$FusionHUD_OptBounce", "Bounce")}};
        constexpr std::array damageNumbers{
            Pick("DamageNumbers", "sColor", Text("$FusionHUD_OptDamageNumberColor", "Damage Number Color"), Text("$FusionHUD_OptDamageNumbers_sColor_Help", "The numbers in your HUD colour or the game's warning red."), "hud", damageColors),
            Float("DamageNumbers", "fScale", Text("$FusionHUD_OptDamageNumberSize", "Damage Number Size"), Text("$FusionHUD_OptDamageNumbers_fScale_Help", "How big the numbers are. 1.0 is the style's own size."), "1", 0.5, 3, 0.1, Applies::Live),
            Pick("DamageNumbers", "sAnimation", Text("$FusionHUD_OptDamageNumberAnimation", "Damage Number Animation"), Text("$FusionHUD_OptDamageNumbers_sAnimation_Help", "Style Default keeps the style's own. Bounce throws each number off the hit to one side, where it arcs and falls away."), "style", damageAnimations),
        };
        constexpr std::array damageGroups{Group{Text("$FusionHUD_OptDamageNumbers", "Damage Numbers"), damageNumbers}};
        constexpr std::array floatingHealthbars{
            Toggle("Healthbars", "bEnemies", Text("$FusionHUD_OptShowOnEnemies", "Show on Enemies"), Text("$FusionHUD_OptHealthbars_bEnemies_Help", "Floating health, name, level and stars over visible enemies."), false),
            Toggle("Healthbars", "bAllies", Text("$FusionHUD_OptShowOnAllies", "Show on Allies"), Text("$FusionHUD_OptHealthbars_bAllies_Help", "Floating healthbars for companions, teammates and settlers."), false),
            Toggle("Healthbars", "bNeutrals", Text("$FusionHUD_OptShowOnNeutral", "Show on Neutral"), Text("$FusionHUD_OptHealthbars_bNeutrals_Help", "Floating healthbars for other non-hostile actors. Hides the top target bar while enabled."), false),
            Toggle("Healthbars", "bOnlyAfterDamage", Text("$FusionHUD_OptOnlyAfterDamage", "Only After Damage"),
                   Text("$FusionHUD_OptHealthbars_bOnlyAfterDamage_Help", "A bar appears only once you or your allies hurt that actor, or an ally is hurt, and hides again when it is back to full health and out of combat."),
                   false),
            Toggle("Healthbars", "bUppercaseNames", Text("$FusionHUD_OptUppercaseNames", "Names in Capitals"),
                   Text("$FusionHUD_OptHealthbars_bUppercaseNames_Help", "Names over floating healthbars in capital letters, in any language that has them."), false),
        };
        constexpr std::array healthbarColors{
            Toggle("Healthbars", "bTeamColor", Text("$FusionHUD_OptUseTeamColor", "Use Team Color"), Text("$FusionHUD_OptHealthbars_bTeamColor_Help", "Use a dedicated healthbar color for the player's team."), false),
            Color("Healthbars", "iTeamColor", Text("$FusionHUD_OptTeamColor", "Team Color"), Text("$FusionHUD_OptHealthbars_iTeamColor_Help", "The color of team members' healthbars, names and badges."), "5EDBFF", "bTeamColor=1"),
        };
        constexpr std::array healthbarGroups{Group{Text("$FusionHUD_OptTeamColorAlsoTheMainTargetBar", "Team Color (also the main target bar)"), healthbarColors, true}};
        constexpr std::array targetPanelMaster{
            Toggle("TargetPanel", "bEnabled", Text("$FusionHUD_OptShowExpandedPanel", "Show Expanded Panel"), Text("$FusionHUD_OptTargetPanel_bEnabled_Help", "Show health numbers and resistances in a box under the target's bar."), true),
        };
        constexpr std::array targetPanel{
            Toggle("TargetPanel", "bWeapon", Text("$FusionHUD_OptEquippedWeapon", "Equipped Weapon"), Text("$FusionHUD_OptTargetPanel_bWeapon_Help", "The target's equipped weapon on a row under its health numbers and resistances."), true),
        };
        constexpr std::array targetPanelLinks{Link("Healthbars", "iTeamColor", Text("$FusionHUD_OptTeamColor", "Team Color"))};
        constexpr std::array targetPanelGroups{Group{Text("$FusionHUD_OptView", "View"), targetPanel}, Group{Text("$FusionHUD_OptShared", "Shared"), targetPanelLinks, true}};
        constexpr std::array vatsMaster{
            Toggle("VATS", "bEnabled", Text("$FusionHUD_OptVATS", "V.A.T.S."), Text("$FusionHUD_OptVATS_bEnabled_Help", "V.A.T.S. in the HUD's style: hit chances, body part health and queued shots."),
                   true, Applies::NextUse),
        };
        constexpr std::array scopeMaster{
            Toggle("Scope", "bEnabled", Text("$FusionHUD_OptScopes", "Scopes"), Text("$FusionHUD_OptScope_bEnabled_Help", "The Hold Breath hint, breath meter and zoom in the HUD's style while scoped."),
                   false, Applies::NextUse),
        };

        constexpr std::array quickLootMaster{
            Toggle("QuickLoot", "bEnabled", Text("$FusionHUD_OptFusionQuickLoot", "Fusion Quick Loot"), Text("$FusionHUD_OptQuickLoot_bEnabled_Help", "Draw the quick-loot list and button prompts in the HUD's style."), true),
        };
        constexpr std::array lootComponents{Choice{"selected", Text("$FusionHUD_OptSelectedItemOnly", "Selected Item Only")},
                                            Choice{"inline", Text("$FusionHUD_OptBesideTheName", "Beside the Name")},
                                            Choice{"below", Text("$FusionHUD_OptBelowTheName", "Below the Name")},
                                            Choice{"none", Text("$FusionHUD_OptNone", "None")}};
        constexpr std::array quickLoot{
            Toggle("QuickLoot", "bStats", Text("$FusionHUD_OptQuickLootItemStats", "Quick Loot Item Stats"), Text("$FusionHUD_OptQuickLoot_bStats_Help", "A card under the quick-loot list with the selected item's weight, value and condition."), false),
            Toggle("QuickLoot", "bFitToItems", Text("$FusionHUD_OptQuickLootFitToItems", "Fit to Items"), Text("$FusionHUD_OptQuickLoot_bFitToItems_Help", "The quick-loot list is only as tall as what it holds, area loot included. An empty list keeps one row, or none with Empty Row off."), true),
            Toggle("QuickLoot", "bEmptyRow", Text("$FusionHUD_OptQuickLootEmptyRow", "Empty Row"), Text("$FusionHUD_OptQuickLoot_bEmptyRow_Help", "With nothing to loot, Fit to Items keeps the list's frame one row tall. Off, only the name and buttons show."), true),
            Int("QuickLoot", "iRows", Text("$FusionHUD_OptQuickLootRows", "Rows Shown"), Text("$FusionHUD_OptQuickLoot_iRows_Help", "How many items the quick-loot list shows at once, 5 to 12."), "5", 5, 12, Applies::Live),
            Pick("QuickLoot", "sComponents", Text("$FusionHUD_OptQuickLootComponents", "Junk Components"), Text("$FusionHUD_OptQuickLoot_sComponents_Help", "Where quick loot lists what junk scraps into: for the selected item only, on every row beside or below its name, or nowhere."), "below", lootComponents),
            Toggle("QuickLoot", "bPinQuestItems", Text("$FusionHUD_OptQuickLootPinQuestItems", "Quest Items First"), Text("$FusionHUD_OptQuickLoot_bPinQuestItems_Help", "Quest items lead the quick-loot list, whatever the sort order."), true),
            Toggle("QuickLoot", "bPinLegendary", Text("$FusionHUD_OptQuickLootPinLegendary", "Legendary Items First"), Text("$FusionHUD_OptQuickLoot_bPinLegendary_Help", "Legendary items follow quest items at the top of the quick-loot list."), true),
            Toggle("QuickLoot", "bPinCaps", Text("$FusionHUD_OptQuickLootPinCaps", "Bottle Caps First"), Text("$FusionHUD_OptQuickLoot_bPinCaps_Help", "Bottle caps follow quest and legendary items, before everything else."), true),
            Toggle("QuickLoot", "bPinAmmo", Text("$FusionHUD_OptQuickLootPinAmmo", "Ammo First"), Text("$FusionHUD_OptQuickLoot_bPinAmmo_Help", "Ammo leads the quick-loot list, after quest items, legendary items and caps when those come first."), false),
        };
        constexpr std::array quickLootLists{
            Toggle("QuickLoot", "bListEnhancements", Text("$FusionHUD_OptSortingSearchAndColumns", "Sorting, Search and Columns"), Text("$FusionHUD_OptQuickLoot_bListEnhancements_Help", "Quick loot's order, search and columns."), true, Applies::NextUse),
            Link("ItemLists", "bEnabled", Text("$FusionHUD_OptItemLists", "Item Lists")),
        };
        constexpr std::array quickLootImmersion{
            Toggle("QuickLoot", "bHideCompletely", Text("$FusionHUD_OptDisableQuickLootCompletely", "Disable Quick Loot Completely"), Text("$FusionHUD_OptQuickLoot_bHideCompletely_Help", "Immersion: no container list at all; the activate key opens the transfer menu."), false, Applies::NextUse),
        };
        constexpr std::array quickLootGroups{Group{Text("$FusionHUD_OptQuickLoot", "Quick Loot"), quickLoot}, Group{Text("$FusionHUD_OptImmersion", "Immersion"), quickLootImmersion, true},
                                             Group{Text("$FusionHUD_OptItemLists", "Item Lists"), quickLootLists, true}};
        constexpr std::array areaLootMaster{
            Toggle("AreaLoot", "bEnabled", Text("$FusionHUD_OptAreaLoot", "Area Loot"), Text("$FusionHUD_OptAreaLoot_bEnabled_Help", "Looting a corpse also lists the loot of every nearby corpse, as in Fallout 76."), true),
        };
        constexpr std::array areaLoot{
            Toggle("AreaLoot", "bQuickLoot", Text("$FusionHUD_OptAreaLootInQuickLoot", "Area Loot in Quick Loot"), Text("$FusionHUD_OptAreaLoot_bQuickLoot_Help", "Include nearby corpses in quick loot."), true),
            Toggle("AreaLoot", "bStackItems", Text("$FusionHUD_OptStackAreaLoot", "Stack Area Loot"), Text("$FusionHUD_OptAreaLoot_bStackItems_Help", "Combine matching items from nearby corpses into one row."), false, Applies::NextUse),
            Float("AreaLoot", "fDistance", Text("$FusionHUD_OptAreaLootDistance", "Area Loot Distance"), Text("$FusionHUD_OptAreaLoot_fDistance_Help", "Game units from you. Fallout 76 uses 2100."), "2100", 500, 4096, 100,
                  Applies::Live),
        };
        constexpr std::array areaLootGroups{Group{Text("$FusionHUD_OptAreaLoot", "Area Loot"), areaLoot}};
        constexpr std::array corpseHighlightMaster{
            Toggle("CorpseHighlight", "bEnabled", Text("$FusionHUD_OptCorpseHighlight", "Corpse Highlight"), Text("$FusionHUD_OptCorpseHighlight_bEnabled_Help", "Nearby corpses that still hold loot glow in the HUD style's look."), true),
        };
        constexpr std::array unhighlightChoices{Choice{"inspect", Text("$FusionHUD_OptWhenOpened", "When Opened")}, Choice{"loot", Text("$FusionHUD_OptWhenTakenFrom", "When Taken From")},
                                                Choice{"empty", Text("$FusionHUD_OptWhenEmpty", "When Empty")}};
        constexpr std::array corpseHighlight{
            Pick("CorpseHighlight", "sUnhighlight", Text("$FusionHUD_OptStopHighlighting", "Stop Highlighting"), Text("$FusionHUD_OptCorpseHighlight_sUnhighlight_Help", "When a corpse stops glowing: once opened, once taken from, or once empty."), "inspect", unhighlightChoices),
            Pick("CorpseHighlight", "sFilter", Text("$FusionHUD_OptCorpsesHighlighted", "Corpses Highlighted"), Text("$FusionHUD_OptCorpseHighlight_sFilter_Help", "Only corpses you or your followers killed this session, or every corpse with loot."), "kills", corpseFilters),
        };
        constexpr std::array corpseHighlightGroups{Group{Text("$FusionHUD_OptCorpseHighlight", "Corpse Highlight"), corpseHighlight}};
        constexpr std::array itemHoverMaster{
            Toggle("ItemHover", "bEnabled", Text("$FusionHUD_OptItemHoverDetails", "Item Hover Details"), Text("$FusionHUD_OptItemHover_bEnabled_Help", "Show item-type icons and junk components on world pickups."), true),
        };
        constexpr std::array itemHover{
            Toggle("ItemHover", "bStats", Text("$FusionHUD_OptItemHoverStats", "Item Hover Stats"), Text("$FusionHUD_OptItemHover_bStats_Help", "A card under a world pickup's name with its stats, weight and value."), true),
        };
        constexpr std::array itemCard{
            Toggle("ItemHover", "bValuePerWeight", Text("$FusionHUD_OptValuePerWeight", "Value per Weight"), Text("$FusionHUD_OptItemHover_bValuePerWeight_Help", "Caps per unit of weight on the item card, beside its value; weightless items show none."), true),
            Toggle("ItemHover", "bAmmo", Text("$FusionHUD_OptAmmo", "Ammo"), Text("$FusionHUD_OptItemHover_bAmmo_Help", "A gun's ammo on the item card, as the gun is modded, and how many you carry."), true),
            Toggle("ItemHover", "bPowerArmorCondition", Text("$FusionHUD_OptPowerArmorCondition", "Power Armor Condition"), Text("$FusionHUD_OptItemHover_bPowerArmorCondition_Help", "A power armor piece's own condition as the CND meter on world pickups and quick-loot rows when no condition mod reports one."), true),
        };
        constexpr std::array itemHoverGroups{Group{Text("$FusionHUD_OptWorldItems", "World Items"), itemHover},
                                             Group{Text("$FusionHUD_OptItemCardAlsoQuickLoot", "Item Card (also Quick Loot)"), itemCard, true}};
        constexpr std::array transferMaster{
            Toggle("Transfer", "bEnabled", Text("$FusionHUD_OptTransferWindow", "Transfer Window"), Text("$FusionHUD_OptTransfer_bEnabled_Help", "Containers, companions and vendors in the HUD's style."),
                   true, Applies::NextUse),
        };
        constexpr std::array transferLists{
            Toggle("Transfer", "bListEnhancements", Text("$FusionHUD_OptContainersBarter", "Containers & Barter"), Text("$FusionHUD_OptTransfer_bListEnhancements_Help", "Item list enhancements in both panels of the transfer window."), true,
                   Applies::NextUse),
            Toggle("Transfer", "bVendorListEnhancements", Text("$FusionHUD_OptCurrencyVendors", "Currency Vendors"), Text("$FusionHUD_OptTransfer_bVendorListEnhancements_Help", "Item list enhancements in other mods' currency trade menus (Tales' scrip and gold)."),
                   true, Applies::NextUse),
            Link("ItemLists", "bEnabled", Text("$FusionHUD_OptItemLists", "Item Lists")),
        };
        constexpr std::array tradeModes{Choice{"instant", Text("$FusionHUD_OptTradeInstant", "Instant")}, Choice{"barter", Text("$FusionHUD_OptTradeBarter", "Barter")}};
        constexpr std::array transferTrade{
            Setting{"Transfer", "sTrade", Text("$FusionHUD_OptTrade", "Trade"), Text("$FusionHUD_OptTransfer_sTrade_Help", "Instant buys or sells each item at once. Barter gathers items from both sides into one offer, and only the difference in caps changes hands when you accept it."),
                    Kind::Choice, "instant", 0, 0, 0, tradeModes, Applies::NextUse},
        };
        constexpr std::array transferPreview{
            Toggle("Transfer", "bLargePreview", Text("$FusionHUD_OptTransferLargePreview", "Large Item Preview"), Text("$FusionHUD_OptTransfer_bLargePreview_Help", "Shows the selected item's 3D model large, behind its stats. Off keeps it small, above them."), true),
        };
        constexpr std::array transferGroups{Group{Text("$FusionHUD_OptItemPreview", "Item Preview"), transferPreview},
                                            Group{Text("$FusionHUD_OptVendors", "Vendors"), transferTrade},
                                            Group{Text("$FusionHUD_OptItemLists", "Item Lists"), transferLists, true}};
        constexpr std::array itemListsMaster{
            Toggle("ItemLists", "bEnabled", Text("$FusionHUD_OptItemLists", "Item Lists"), Text("$FusionHUD_OptItemLists_bEnabled_Help", "Item icons, stat columns, sorting, search and the keyring in the item lists below."),
                   true, Applies::NextUse),
        };
        constexpr std::array itemIconStyles{Choice{"dynamic", Text("$FusionHUD_OptIconsDynamic", "Dynamic")}, Choice{"fusion", Text("$FusionHUD_OptIconsFusion", "Fusion")},
                                            Choice{"fallui", Text("$FusionHUD_OptIconsFallUI", "FallUI")}, Choice{"none", Text("$FusionHUD_OptNone", "None")}};
        constexpr std::array itemIconRows{
            Setting{"Icons", "sStyle", Text("$FusionHUD_OptItemIcons", "Item Icons"), Text("$FusionHUD_OptIcons_sStyle_Help", "Dynamic draws each item's own picture. Fusion draws its icon from the Fusion Icon Libraries you have installed, else Fusion HUD's flat icon for its FIS tag or item type. FallUI draws a tagged item's icon from the FallUI icon libraries you have installed, else Fusion. None draws no item icons."),
                    Kind::Choice, "dynamic", 0, 0, 0, itemIconStyles, Applies::NextUse},
            Action("icons.rebuild", Text("$FusionHUD_OptRebuildItemIcons", "Rebuild Item Icons"), Text("$FusionHUD_OptRebuildItemIcons_Help", "Draw every Dynamic item icon again from the item's model, as it looks now.")),
            Setting{"Icons", "sFallUILibrary", Text("$FusionHUD_OptFallUILibrary", "FallUI Library"), Text("$FusionHUD_OptIcons_sFallUILibrary_Help", "Which FallUI icon libraries FallUI icons come from: every library you have installed, or only one."),
                    Kind::IconSource, "auto", 0, 0, 0, {}, Applies::NextUse},
            Int("Icons", "iSize", Text("$FusionHUD_OptIconSize", "Icon Size"), Text("$FusionHUD_OptIcons_iSize_Help", "Item icons in every list row, in percent. Rows grow to fit a larger icon; the stock Pip-Boy and workbench rows and the Fallout 76 quick loot keep their height, so there the icon stops at it."),
                "100", 50, 200, Applies::Live),
            Pick("General", "sIconColors", Text("$FusionHUD_OptIconColors", "Icon Colors"), Text("$FusionHUD_OptGeneral_sIconColors_Help", "Colorized gives item icons their category's colour, and FallUI icons their library's colours; Monochrome draws them in one ink."),
                 "colored", iconColors),
            Setting{"General", "sIconColorSet", Text("$FusionHUD_OptIconColorSet", "Icon Color Set"), Text("$FusionHUD_OptGeneral_sIconColorSet_Help", "The colours of Colored icons, from a file in F4SE/Plugins/FusionHUD/ColorSets."),
                    Kind::ColorSet, "Default"},
        };
        constexpr std::array itemIconsGroups{Group{Text("$FusionHUD_OptItemIcons", "Item Icons"), itemIconRows}};
        constexpr std::array itemListRows{
            Link("Icons", "sStyle", Text("$FusionHUD_OptItemIcons", "Item Icons")),
            Link("Icons", "sFallUILibrary", Text("$FusionHUD_OptFallUILibrary", "FallUI Library")),
            Link("Icons", "iSize", Text("$FusionHUD_OptIconSize", "Icon Size")),
            Link("General", "sIconColors", Text("$FusionHUD_OptIconColors", "Icon Colors")),
            Link("General", "sIconColorSet", Text("$FusionHUD_OptIconColorSet", "Icon Color Set")),
            Toggle("ItemLists", "bRadBadge", Text("$FusionHUD_OptRadBadge", "Rad Badge"), Text("$FusionHUD_OptItemLists_bRadBadge_Help", "Aid that gives rads gets a radiation mark on its icon, or after its name without icons: green when it heals far more than it irradiates, yellow at even, red when it only irradiates."),
                   true),
            Toggle("ItemLists", "bFavoriteNumbers", Text("$FusionHUD_OptFavoriteNumbers", "Favorite Numbers"), Text("$FusionHUD_OptItemLists_bFavoriteNumbers_Help", "Beside a favorite's heart, the number key of its favorites slot."),
                   true),
            Toggle("ItemLists", "bItemLocks", Text("$FusionHUD_OptItemLocks", "Item Locks"), Text("$FusionHUD_OptItemLists_bItemLocks_Help", "Lock your own items in the Pip-Boy, Inspect or a trade (L, rebindable on the Keybindings page). A locked item shows a padlock and can't be sold, stored, dropped or scrapped until you unlock it. Off, locks are kept but ignored."),
                   true),
            Toggle("ItemLists", "bShownWeight", Text("$FusionHUD_OptShownWeight", "Shown Weight"),
                   Text("$FusionHUD_OptItemLists_bShownWeight_Help", "SHOWN WT under the Pip-Boy, container, trade and choice lists: the weight of the items the list shows."),
                   true),
        };
        constexpr Words kColumnHelp = Text("$FusionHUD_OptItemLists_bColumn_Help", "This column in every item list. Off, it leaves the headings, the column pages and the sort cycle; an order already set to it still sorts.");
        constexpr std::array itemListColumns{
            Toggle("ItemLists", "bColumnWeight", Text("$FusionHUD_OptColumnWeight", "Weight (WT)"), kColumnHelp, true),
            Toggle("ItemLists", "bColumnValue", Text("$FusionHUD_OptColumnValue", "Value (VAL)"), kColumnHelp, true),
            Toggle("ItemLists", "bColumnValuePerWeight", Text("$FusionHUD_OptColumnValuePerWeight", "Value per Weight (V/W)"), kColumnHelp, true),
            Toggle("ItemLists", "bColumnCount", Text("$FusionHUD_OptColumnCount", "Count (QTY)"), kColumnHelp, true),
            Toggle("ItemLists", "bColumnStackWeight", Text("$FusionHUD_OptColumnStackWeight", "Stack Weight (SWT)"), kColumnHelp, true),
            Toggle("ItemLists", "bColumnDamage", Text("$FusionHUD_OptColumnDamage", "Damage (DMG)"), kColumnHelp, true),
            Toggle("ItemLists", "bColumnDPS", Text("$FusionHUD_OptColumnDPS", "Damage per Second (DPS)"), kColumnHelp, true),
            Toggle("ItemLists", "bColumnArmor", Text("$FusionHUD_OptColumnArmor", "Armor (ARM)"), kColumnHelp, true),
            Toggle("ItemLists", "bColumnFireRate", Text("$FusionHUD_OptColumnFireRate", "Fire Rate (ROF)"), kColumnHelp, true),
            Toggle("ItemLists", "bColumnRange", Text("$FusionHUD_OptColumnRange", "Range (RNG)"), kColumnHelp, true),
            Toggle("ItemLists", "bColumnAccuracy", Text("$FusionHUD_OptColumnAccuracy", "Accuracy (ACC)"), kColumnHelp, true),
            Toggle("ItemLists", "bColumnHealth", Text("$FusionHUD_OptColumnHealth", "Health (HP)"), kColumnHelp, true),
            Toggle("ItemLists", "bColumnRads", Text("$FusionHUD_OptColumnRads", "Rads (RAD)"), kColumnHelp, true),
            Toggle("ItemLists", "bColumnSpeed", Text("$FusionHUD_OptColumnSpeed", "Melee Speed (SPD)"), kColumnHelp, true),
            Setting{"ItemLists", "sColumnNames", Text("$FusionHUD_OptColumnNames", "Column Names"), Text("$FusionHUD_OptItemLists_sColumnNames_Help", "Your own headings, as comma-separated ID>Label pairs: DMG>Damage, V/W>Ratio. IDs: WT VAL V/W QTY SWT DMG DPS ARM ROF RNG ACC HP RAD SPD."),
                    Kind::Text, ""},
            Int("ItemLists", "iColumnsPerPage", Text("$FusionHUD_ColumnsPerPage", "Columns per Page"), Text("$FusionHUD_ColumnsPerPageHelp", "Show 3 to 6 data columns in trade, container and repair lists. More columns use tighter spacing."), "3", 3, 6, Applies::Live),
            Toggle("ItemLists", "bColumnDividers", Text("$FusionHUD_OptColumnDividers", "Column Dividers"), Text("$FusionHUD_OptItemLists_bColumnDividers_Help", "Thin lines between the columns, through the headings."), false),
        };
        constexpr std::array itemListCard{
            Toggle("ItemLists", "bCardDPS", Text("$FusionHUD_OptCardDPS", "DPS Row"), Text("$FusionHUD_OptItemLists_bCardDPS_Help", "A weapon's damage per second on item cards that have none; a weapon without a fire rate gets none."), true),
            Toggle("ItemLists", "bCardValuePerWeight", Text("$FusionHUD_OptCardValuePerWeight", "Value per Weight Row"), Text("$FusionHUD_OptItemLists_bCardValuePerWeight_Help", "Value divided by weight on item cards; weightless items get none."), true),
            Toggle("ItemLists", "bCardFormID", Text("$FusionHUD_OptCardFormID", "Form ID Row"), Text("$FusionHUD_OptItemLists_bCardFormID_Help", "The item's form ID and the plugin it comes from on item cards, for modding and console commands."), false),
        };
        // Values follow lists::Sort.
        constexpr std::array sortColumns{Choice{"0", Text("$FusionHUD_OptGameOrder", "Game Order")},
                                         Choice{"1", Text("$FusionHUD_OptSortByName", "Name")},
                                         Choice{"2", Text("$FusionHUD_OptColumnWeight", "Weight (WT)")},
                                         Choice{"3", Text("$FusionHUD_OptColumnValue", "Value (VAL)")},
                                         Choice{"4", Text("$FusionHUD_OptColumnValuePerWeight", "Value per Weight (V/W)")},
                                         Choice{"5", Text("$FusionHUD_OptColumnCount", "Count (QTY)")},
                                         Choice{"6", Text("$FusionHUD_OptColumnStackWeight", "Stack Weight (SWT)")},
                                         Choice{"7", Text("$FusionHUD_OptColumnDamage", "Damage (DMG)")},
                                         Choice{"8", Text("$FusionHUD_OptColumnDPS", "Damage per Second (DPS)")},
                                         Choice{"9", Text("$FusionHUD_OptColumnArmor", "Armor (ARM)")},
                                         Choice{"10", Text("$FusionHUD_OptColumnFireRate", "Fire Rate (ROF)")},
                                         Choice{"11", Text("$FusionHUD_OptColumnRange", "Range (RNG)")},
                                         Choice{"12", Text("$FusionHUD_OptColumnAccuracy", "Accuracy (ACC)")},
                                         Choice{"13", Text("$FusionHUD_OptColumnHealth", "Health (HP)")},
                                         Choice{"14", Text("$FusionHUD_OptColumnRads", "Rads (RAD)")},
                                         Choice{"15", Text("$FusionHUD_OptColumnSpeed", "Melee Speed (SPD)")}};
        constexpr std::array itemListOrder{
            Toggle("ItemLists", "bSearch", Text("$FusionHUD_OptSearch", "Search"), Text("$FusionHUD_OptItemLists_bSearch_Help", "Ctrl+F (or the left stick outside trades) searches the list by name."),
                   true, Applies::NextUse),
            Setting{"ItemLists", "iSort", Text("$FusionHUD_OptDefaultItemOrder", "Default Item Order"), Text("$FusionHUD_OptItemLists_iSort_Help2", "What lists are sorted by when they open."),
                    Kind::Choice, "0", 0, 0, 0, sortColumns, Applies::NextUse},
            Toggle("ItemLists", "bDescending", Text("$FusionHUD_OptLargestFirst", "Largest First"), Text("$FusionHUD_OptItemLists_bDescending_Help", "The default order runs high to low."), false, Applies::NextUse),
            Toggle("ItemLists", "bRememberSort", Text("$FusionHUD_OptRememberItemOrder", "Remember Item Order"), Text("$FusionHUD_OptItemLists_bRememberSort_Help", "Each list reopens with the order last picked there, for the rest of the game session."), true,
                   Applies::NextUse),
        };
        constexpr std::array itemListsCovered{
            Link("PipboyList", "bListEnhancements", Text("$FusionHUD_OptPipBoyItemList", "Pip-Boy Item List")),
            Link("Transfer", "bListEnhancements", Text("$FusionHUD_OptContainersBarter", "Containers & Barter")),
            Link("Transfer", "bVendorListEnhancements", Text("$FusionHUD_OptCurrencyVendors", "Currency Vendors")),
            Link("QuickLoot", "bListEnhancements", Text("$FusionHUD_OptQuickLoot", "Quick Loot")),
        };
        constexpr std::array itemListsGroups{Group{Text("$FusionHUD_OptRows", "Rows"), itemListRows}, Group{Text("$FusionHUD_OptColumns", "Columns"), itemListColumns},
                                             Group{Text("$FusionHUD_OptItemCard", "Item Card"), itemListCard},
                                             Group{Text("$FusionHUD_OptSearchOrder", "Search & Order"), itemListOrder},
                                             Group{Text("$FusionHUD_OptListsCovered", "Lists Covered"), itemListsCovered}};
        constexpr std::array itemSorterMaster{
            Toggle("ItemSorter", "bEnabled", Text("$FusionHUD_OptFISItemSorter", "FIS Item Sorter"), Text("$FusionHUD_OptItemSorter_bEnabled_Help", "Support for FIS (FallUI Item Sorter): an item's [Tag] sets its category, icon colour and place in the list, and leaves its name. Items without a tag are unchanged."),
                   true, Applies::NextUse),
        };
        constexpr std::array itemSorterRows{
            Toggle("ItemSorter", "bShowTags", Text("$FusionHUD_OptShowTags", "Show Tags"), Text("$FusionHUD_OptItemSorter_bShowTags_Help", "Keep the [Tag] in front of item names."), false, Applies::NextUse),
            Toggle("ItemSorter", "bCategorySort", Text("$FusionHUD_OptGroupByCategory", "Group by Category"), Text("$FusionHUD_OptItemSorter_bCategorySort_Help", "Lists keep each FIS category together, in FIS's order. Sorting by a number column (weight, value, damage ...) sorts the whole list instead."),
                   true, Applies::NextUse),
            Toggle("ItemSorter", "bAutoTag", Text("$FusionHUD_OptTagUntaggedItems", "Tag Untagged Items"), Text("$FusionHUD_OptItemSorter_bAutoTag_Help", "With FIS installed but no naming plugin (its Light mode), items are tagged from FIS's own rule files, in the game's language."),
                   true, Applies::NextUse),
            Link("Icons", "sStyle", Text("$FusionHUD_OptItemIcons", "Item Icons")),
        };
        constexpr std::array itemSorterGroups{Group{Text("$FusionHUD_OptRows", "Rows"), itemSorterRows}};

        constexpr std::array pipboyTabsMaster{
            Toggle("PipboyTabs", "bEnabled", Text("$FusionHUD_OptFallout76PipBoyTabs", "Fallout 76 Pip-Boy Tabs"), Text("$FusionHUD_OptPipboyTabs_bEnabled_Help", "Fallout 76's extra Pip-Boy tabs on ITEM, DATA and STAT, and scrolling item cards."), true, Applies::Restart),
        };
        constexpr std::array pipboyTabs{
            Toggle("PipboyTabs", "bQuestTabs", Text("$FusionHUD_OptQuestTabs", "Quest Tabs"), Text("$FusionHUD_OptPipboyTabs_bQuestTabs_Help", "Fallout 76's quest category tabs on DATA. Off, DATA keeps the game's own tabs."), true, Applies::Restart),
            Toggle("PipboyTabs", "bQuestGames", Text("$FusionHUD_OptQuestGames", "Group Quests by Game"), Text("$FusionHUD_OptPipboyTabs_bQuestGames_Help", "With quests of several games loaded, each quest list has a heading per game. Needs Quest Tabs."), true, Applies::NextUse),
            Int("PipboyTabs", "iNewItemCount", Text("$FusionHUD_OptItemsListedOnNEW", "Items Listed on NEW"), Text("$FusionHUD_OptPipboyTabs_iNewItemCount_Help", "How many recent pickups the NEW tab lists."), "20", 1,
                100, Applies::Restart),
        };
        constexpr std::array pipboyTabsGroups{Group{Text("$FusionHUD_OptTabs", "Tabs"), pipboyTabs}};
        constexpr std::array pipboyListMaster{
            Toggle("PipboyList", "bListEnhancements", Text("$FusionHUD_OptPipBoyItemList", "Pip-Boy Item List"), Text("$FusionHUD_OptPipboyList_bListEnhancements_Help", "Columns, sorting, search and folders in the Pip-Boy's inventory lists. Off, the game's own list with item icons."), false, Applies::NextUse),
        };
        constexpr std::array pipboyListLinks{Link("ItemLists", "bEnabled", Text("$FusionHUD_OptItemLists", "Item Lists")),
                                             Link("ItemLists", "iSort", Text("$FusionHUD_OptDefaultItemOrder", "Default Item Order"))};
        constexpr std::array folderPlacements{Choice{"first", Text("$FusionHUD_OptAboveItems", "Above Items")}, Choice{"last", Text("$FusionHUD_OptBelowItems", "Below Items")}};
        constexpr std::array pipboyListFolders{
            Toggle("PipboyList", "bFolders", Text("$FusionHUD_OptFolders", "Folders"), Text("$FusionHUD_OptPipboyList_bFolders_Help", "A tab whose items fall into two or more sub-categories shows one folder per sub-category: FIS's groups for tagged items, Fusion's own for the rest. A search looks through the whole tab."),
                   true),
            Pick("PipboyList", "sFolderPlacement", Text("$FusionHUD_OptFolderPlacement", "Folder Placement"), Text("$FusionHUD_OptPipboyList_sFolderPlacement_Help", "Folders go above or below the items that belong to none."),
                 "first", folderPlacements),
            Toggle("PipboyList", "bFolderBackOnCancel", Text("$FusionHUD_OptBackOnCancel", "Back on Cancel"), Text("$FusionHUD_OptPipboyList_bFolderBackOnCancel_Help", "Tab or B leaves an open folder. Off, they close the Pip-Boy as usual and only the Back row leaves."),
                   true),
        };
        constexpr std::array pipboyListKeys{
            Toggle("PipboyList", "bKeyring", Text("$FusionHUD_Keyring", "Keyring"), Text("$FusionHUD_OptPipboyList_bKeyring_Help", "Keys fold into one Keyring row in the Pip-Boy's item list; select it to open or close it. Works with the game's own list too. With the item list's Folders on, keys go in the Keys folder instead."),
                   true, Applies::NextUse),
        };
        constexpr std::array numberAlignments{Choice{"left", Text("$FusionHUD_CndLeft", "Left")},
                                              Choice{"center", Text("$FusionHUD_CndCenter", "Center")},
                                              Choice{"right", Text("$FusionHUD_CndRight", "Right")}};
        constexpr std::array pipboyListCondition{
            Toggle("PipboyList", "bPaperDollCondition", Text("$FusionHUD_OptPaperDollCondition", "Paperdoll Condition"), Text("$FusionHUD_OptPipboyList_bPaperDollCondition_Help", "A condition mod's CND as a bar by each resist number on the INV page's paperdoll: the lowest of the worn pieces covering that body part."),
                   true),
            Toggle("PipboyList", "bConditionNumbers", Text("$FusionHUD_OptConditionNumbers", "Condition Numbers"), Text("$FusionHUD_OptPipboyList_bConditionNumbers_Help", "Show condition percentages in the Pip-Boy, repair menu and equipment cards."),
                   false),
            Pick("PipboyList", "sConditionNumberAlign", Text("$FusionHUD_CndAlign", "Condition Percentage Alignment"),
                 Text("$FusionHUD_CndAlignHelp", "Align the percentage inside condition bars independently of the fill direction."),
                 "center", numberAlignments),
            Pick("PipboyList", "sConditionDirection", Text("$FusionHUD_OptConditionDirection", "Condition Bar Direction"), Text("$FusionHUD_OptPipboyList_sConditionDirection_Help", "Which end the Pip-Boy's condition bars fill from: the selected item's and the paperdoll's. Automatic follows Reverse AP and Needs Bars."),
                 "auto", conditionDirections),
        };
        constexpr std::array pipboyListGroups{Group{Text("$FusionHUD_OptKeys", "Keys"), pipboyListKeys, true},
                                              Group{Text("$FusionHUD_OptCondition", "Condition"), pipboyListCondition, true},
                                              Group{Text("$FusionHUD_OptFolders", "Folders"), pipboyListFolders},
                                              Group{Text("$FusionHUD_OptSharedListOptions", "Shared List Options"), pipboyListLinks, true}};
        constexpr std::array readTrackingMaster{
            Toggle("ReadTracking", "bEnabled", Text("$FusionHUD_OptReadTracking", "Read Tracking"), Text("$FusionHUD_OptReadTracking_bEnabled_Help", "Read notes, holotapes and magazines draw dimmed in the Pip-Boy list with a suffix; reading or playing one there marks it read."), true),
        };
        constexpr std::array readTrackingRows{
            Int("ReadTracking", "iReadOpacity", Text("$FusionHUD_OptReadItemOpacity", "Read Item Opacity"), Text("$FusionHUD_OptReadTracking_iReadOpacity_Help", "How bright a read item draws, in percent."), "50", 0, 100, Applies::Live),
            Setting{"ReadTracking", "sReadSuffix", Text("$FusionHUD_OptReadSuffix", "Read Suffix"), Text("$FusionHUD_OptReadTracking_sReadSuffix_Help", "Added after a read item's name. The default follows the game's language."), Kind::Text, " (Read)"},
            Setting{"ReadTracking", "sMarkedSuffix", Text("$FusionHUD_OptPinnedSuffix", "Pinned Suffix"), Text("$FusionHUD_OptReadTracking_sMarkedSuffix_Help", "Added after a pinned item's name. A pinned item stays bright and reading it never marks it read."), Kind::Text, " (Pinned)"},
        };
        constexpr std::array readTrackingKeys{
            Hotkey("readToggleKey", Text("$FusionHUD_OptReadUnreadKey", "Read / Unread Key"), Text("$FusionHUD_OptReadTracking_sToggleKey_Help", "Marks the selected note, holotape or book read or unread. View + LB on a pad.")),
            Hotkey("readMarkKey", Text("$FusionHUD_OptPinKey", "Pin Key"), Text("$FusionHUD_OptReadTracking_sMarkKey_Help", "Pins the selected note, holotape or book, for config holotapes and notes that repeat: it stays bright and reading it never marks it read. View + RB on a pad.")),
        };
        constexpr std::array readTrackingGroups{Group{Text("$FusionHUD_OptRows", "Rows"), readTrackingRows}, Group{Text("$FusionHUD_OptKeys", "Keys"), readTrackingKeys}};
        constexpr std::array inspectCardMaster{
            Toggle("InspectCard", "bEnabled", Text("$FusionHUD_OptInspectCard", "Inspect Card"), Text("$FusionHUD_OptInspectCard_bEnabled_Help", "Fallout 76's item card when inspecting, and its stats card at workbenches."),
                   true, Applies::NextUse),
        };
        constexpr std::array inspectRenameMaster{
            Toggle("InspectRename", "bEnabled", Text("$FusionHUD_OptRenameInInspect", "Rename in Inspect"), Text("$FusionHUD_OptInspectRename_bEnabled_Help", "Rename a weapon or armor while inspecting it in the Pip-Boy."), true),
        };
        constexpr std::array quickBoyMaster{
            Toggle("QuickBoy", "bEnabled", Text("$FusionHUD_OptQuickBoy", "Quick-Boy"), Text("$FusionHUD_OptQuickBoy_bEnabled_Help", "Allow the Quick-Boy view: the Pip-Boy drawn flat in front of you."), true),
        };
        constexpr std::array quickBoyStyles{Choice{"0", Text("$FusionHUD_OptOffset", "Offset")}, Choice{"1", Text("$FusionHUD_EngFullscreen", "Fullscreen")}};
        constexpr std::array quickBoyView{
            Toggle("QuickBoy", "bOpenInQuickBoy", Text("$FusionHUD_OptOpenInQuickBoy", "Open in Quick-Boy"), Text("$FusionHUD_OptQuickBoy_bOpenInQuickBoy_Help", "Open the Pip-Boy in Quick-Boy; off opens the arm Pip-Boy."), true),
            Pick("QuickBoy", "iStyle", Text("$FusionHUD_OptQuickBoyStyle", "Quick-Boy Style"), Text("$FusionHUD_OptQuickBoy_iStyle_Help", "Offset sits to one side at Quick-Boy Size. Fullscreen centres it, as large as the screen allows."), "0",
                 quickBoyStyles),
            Toggle("QuickBoy", "bBlackBackground", Text("$FusionHUD_OptQuickBoyBlackBackground", "Black Background"), Text("$FusionHUD_OptQuickBoy_bBlackBackground_Help", "A mostly solid dark shadow behind Quick-Boy, with a faint hint of the world at the edges."), false),
            Toggle("QuickBoy", "bSolidBlackBackground", Text("$FusionHUD_OptQuickBoySolidBlackBackground", "Solid Black Background"), Text("$FusionHUD_OptQuickBoy_bSolidBlackBackground_Help", "Solid black behind Quick-Boy in either style, hiding the world, instead of the dark shadow."), false),
            Toggle("QuickBoy", "bBlurBackground", Text("$FusionHUD_OptQuickBoyBlurBackground", "Blur Background"), Text("$FusionHUD_OptQuickBoy_bBlurBackground_Help", "Blur the world behind Quick-Boy, as behind the arm Pip-Boy."), false, Applies::NextUse),
            Float("QuickBoy", "fOpacity", Text("$FusionHUD_OptQuickBoyOpacity", "Quick-Boy Opacity"), Text("$FusionHUD_OptQuickBoy_fOpacity_Help", "1.0 is solid; lower lets the world show through the whole Quick-Boy, down to 0.3."), "1.0", 0.3, 1.0, 0.05, Applies::NextUse),
            Float("QuickBoy", "fScale", Text("$FusionHUD_OptQuickBoySize", "Quick-Boy Size"), Text("$FusionHUD_OptQuickBoy_fScale_Help", "1.0 is the screen's own size, up to 1.5. Check the edges for clipping."), "1.0",
                  0.75, 1.5, 0.05, Applies::NextUse),
            Toggle("QuickBoy", "bPadSwitchesView", Text("$FusionHUD_OptPadSwitchesView", "View Button Switches View"), Text("$FusionHUD_OptQuickBoy_bPadSwitchesView_Help", "A tap of View switches between the arm Pip-Boy and Quick-Boy while the Pip-Boy has focus. Turn off if another mod uses View."), true),
            Hotkey("quickBoyViewKey", Text("$FusionHUD_OptSwitchPipBoyView", "Switch Pip-Boy View"), Text("$FusionHUD_OptQuickBoy_sViewKey_Help", "Only while the Pip-Boy has focus.")),
        };
        constexpr std::array quickBoyColors{Choice{"0", Text("$FusionHUD_OptMatchPipBoy", "Match Pip-Boy")}, Choice{"2", Text("$FusionHUD_OptMatchHUD", "Match HUD")}, Choice{"1", Text("$FusionHUD_OptOwnColor", "Own Color")}};
        constexpr std::array quickBoyLook{
            Float("QuickBoy", "fBrightness", Text("$FusionHUD_OptQuickBoyBrightness", "Quick-Boy Brightness"), Text("$FusionHUD_OptQuickBoy_fBrightness_Help", "Brighten menu text and icons; 1.0 is the original brightness."), "1.0", 0.5, 3.0, 0.1, Applies::NextUse),
            Pick("QuickBoy", "iColorMode", Text("$FusionHUD_OptQuickBoyColor", "Quick-Boy Color"), Text("$FusionHUD_OptQuickBoy_iColorMode_Help", "The Quick-Boy's colour: your Pip-Boy's, your HUD's, or its own."), "0",
                 quickBoyColors),
            Color("QuickBoy", "iColor", Text("$FusionHUD_OptOwnColor", "Own Color"), Text("$FusionHUD_OptQuickBoy_iColor_Help", "Used when Quick-Boy Color is Own Color; picking a color selects it."), "FFB542",
                  "iColorMode=1"),
            Toggle("QuickBoy", "bCrtEffect", Text("$FusionHUD_OptQuickBoyCrtEffect", "Quick-Boy Pip-Boy Effects"), Text("$FusionHUD_OptQuickBoy_bCrtEffect_Help", "The arm Pip-Boy's scanlines, glow, flicker and picture rolls on Quick-Boy, whatever Pip-Boy Screen Effects is set to."), false, Applies::NextUse),
            Toggle("QuickBoy", "bPowerArmorLook", Text("$FusionHUD_OptQuickBoyPowerArmorLook", "Power Armor Look"), Text("$FusionHUD_OptQuickBoy_bPowerArmorLook_Help", "Quick-Boy looks like the power armor Pip-Boy, in or out of power armor: Match Pip-Boy takes the power armor colour, and Quick-Boy Pip-Boy Effects drops the scanlines."), false, Applies::NextUse),
        };
        constexpr std::array quickBoyGroups{Group{Text("$FusionHUD_OptView", "View"), quickBoyView}, Group{Text("$FusionHUD_OptLook", "Look"), quickBoyLook}};

        constexpr std::array favoritesMaster{
            Toggle("Favorites", "bEnabled", Text("$FusionHUD_OptFavorites", "Favorites"), Text("$FusionHUD_OptFavorites_bEnabled_Help", "The favorites menu in the HUD's style, with a quick inventory to assign slots."),
                   true, Applies::NextUse),
        };
        constexpr std::array favoritesLayouts{Choice{"standard", Text("$FusionHUD_OptStandard", "Standard")}, Choice{"wheel", Text("$FusionHUD_OptWheel", "Wheel")}};
        constexpr std::array wheelCounts{Choice{"1", Text("$FusionHUD_OptOne", "One")}, Choice{"4", Text("$FusionHUD_OptFour", "Four")}, Choice{"6", Text("$FusionHUD_OptSix", "Six")}, Choice{"8", Text("$FusionHUD_OptEight", "Eight")}};
        constexpr std::array favoritesTimes{Choice{"pause", Text("$FusionHUD_OptPause", "Pause")}, Choice{"slow", Text("$FusionHUD_OptSlowTime", "Slow Time")},
                                            Choice{"run", Text("$FusionHUD_OptKeepRunning", "Keep Running")}};
        constexpr std::array favorites{
            Pick("Favorites", "sLayout", Text("$FusionHUD_OptFavoritesLayout", "Favorites Layout"), Text("$FusionHUD_OptFavorites_sLayout_Help", "A favorites wheel with several named wheels, or the style's own favorites menu."),
                   "wheel", favoritesLayouts),
            Pick("Favorites", "sWheels", Text("$FusionHUD_OptWheelCount", "Wheel Count"), Text("$FusionHUD_OptFavorites_sWheels_Help", "How many named wheels the Wheel layout keeps, each with twelve slots."),
                   "4", wheelCounts),
            Pick("Favorites", "sTime", Text("$FusionHUD_OptTimeWhileOpen", "Time While Open"),
                 Text("$FusionHUD_OptFavorites_sTime_Help", "While the favorites menu is open, the game pauses, slows to V.A.T.S. speed, or keeps running."), "pause",
                 favoritesTimes),
            Toggle("Favorites", "bMouseCursor", Text("$FusionHUD_OptFavoritesMouseCursor", "Mouse Cursor"), Text("$FusionHUD_OptFavorites_bMouseCursor_Help", "Point at a favorite with a free mouse cursor and left click to use it."),
                   false, Applies::NextUse),
            Toggle("Favorites", "bHoldToSelect", Text("$FusionHUD_OptHoldToSelect", "Hold to Select"),
                   Text("$FusionHUD_OptFavorites_bHoldToSelect_Help", "Hold the favorites key to open the menu, highlight a favorite and let go to use it; letting go with nothing highlighted just closes it. A tap opens the menu as before."),
                   false),
        };
        constexpr std::array favoritesGroups{Group{Text("$FusionHUD_OptLayout", "Layout"), favorites}};
        constexpr std::array dialogueMaster{
            Toggle("Dialogue", "bEnabled", Text("$FusionHUD_OptDialogueMenu", "Dialogue Menu"), Text("$FusionHUD_OptDialogue_bEnabled_Help", "Dialogue options in the HUD's style."),
                   true, Applies::NextUse),
        };
        constexpr std::array dialogueLayouts{Choice{"auto", Text("$FusionHUD_OptAutomatic", "Automatic")}, Choice{"wheel", Text("$FusionHUD_OptWheel", "Wheel")}, Choice{"list", Text("$FusionHUD_OptList", "List")}};
        constexpr std::array dialogue{
            Pick("Dialogue", "sLayout", Text("$FusionHUD_OptDialogueLayout", "Dialogue Layout"), Text("$FusionHUD_OptDialogue_sLayout_Help", "The dialogue options as a four-way wheel or a numbered list."),
                 "auto", dialogueLayouts),
        };
        constexpr std::array dialogueHistory{
            Toggle("Dialogue", "bHistory", Text("$FusionHUD_OptDialogueHistory", "Dialogue History"),
                   Text("$FusionHUD_OptDialogue_bHistory_Help", "A key shows the lines said earlier in your conversations beside the options. Page Up / Page Down, the mouse wheel or LB / RB scroll it."), true),
            Hotkey("dialogueHistoryKey", Text("$FusionHUD_OptHistoryKey", "History Key"),
                  Text("$FusionHUD_OptDialogue_sHistoryKey_Help", "Shows or hides the dialogue history. A right stick click on a controller unless you change it.")),
        };
        constexpr std::array dialogueGroups{Group{Text("$FusionHUD_OptLayout", "Layout"), dialogue}, Group{Text("$FusionHUD_OptHistory", "History"), dialogueHistory}};
        constexpr std::array booksMaster{
            Toggle("Books", "bEnabled", Text("$FusionHUD_OptBooksNotes", "Books & Notes"), Text("$FusionHUD_OptBooks_bEnabled_Help", "Books and notes read in the HUD's style."),
                   false, Applies::NextUse),
        };
        constexpr std::array sleepWaitMaster{
            Toggle("SleepWait", "bEnabled", Text("$FusionHUD_OptSleepWaitMenu", "Sleep / Wait Menu"), Text("$FusionHUD_OptSleepWait_bEnabled_Help", "The Sleep / Wait menu in the HUD's style, with time presets and a day dial."),
                   true, Applies::NextUse),
        };
        constexpr std::array dayDials{Choice{"auto", Text("$FusionHUD_OptAutomatic", "Automatic")}, Choice{"half", Text("$FusionHUD_OptHalfCircle", "Half Circle")}, Choice{"full", Text("$FusionHUD_OptFullCircle", "Full Circle")},
                                      Choice{"off", Text("$FusionHUD_OptOff", "Off")}};
        constexpr std::array sleepWait{
            Pick("SleepWait", "sDayDial", Text("$FusionHUD_OptDayDial", "Day Dial"), Text("$FusionHUD_OptSleepWait_sDayDial_Help", "The sun and moon dial above the menu, as a half or full circle."),
                 "auto", dayDials),
        };
        constexpr std::array waitKey{Hotkey("waitKey", Text("$FusionHUD_OptWaitKey", "Wait Key"),
                                            Text("$FusionHUD_OptWaitKey_Help", "Opens the game's Wait menu where you stand, no chair needed. Not set until you pick a key. The game still refuses when it would in a chair, such as with enemies nearby."))};
        constexpr std::array sleepWaitGroups{Group{Text("$FusionHUD_OptSleepWait", "Sleep / Wait"), sleepWait}, Group{Text("$FusionHUD_OptKey", "Key"), waitKey, true}};
        constexpr std::array looksMenuMaster{
            Toggle("LooksMenu", "bEnabled", Text("$FusionHUD_OptLooksMenu", "Character Creation"), Text("$FusionHUD_OptLooksMenu_bEnabled_Help", "Character creation, the barber and the surgeon in the HUD's style."),
                   true, Applies::NextUse),
        };
        constexpr std::array looksMenuChoices{Choice{"auto", Text("$FusionHUD_OptAuto", "Auto")}, Choice{"fusion", Text("$FusionHUD_OptIconsFusion", "Fusion")},
                                              Choice{"looksmenu", "LooksMenu"}};
        constexpr std::array faceTextures{Choice{"1024", "1024"}, Choice{"2048", "2048"}};
        constexpr std::array looksMenu{
            Pick("LooksMenu", "sShowLooksMenu", Text("$FusionHUD_OptShowLooksMenu", "Show LooksMenu"),
                 Text("$FusionHUD_OptLooksMenu_sShowLooksMenu_Help", "Which appearance menu opens. Auto uses LooksMenu with CBBE, and Fusion's for a converted game's new character or race."),
                 "auto", looksMenuChoices),
            Toggle("LooksMenu", "bUnlockParts", Text("$FusionHUD_OptUnlockParts", "Unlock Hair & Head Parts"),
                   Text("$FusionHUD_OptLooksMenu_bUnlockParts_Help", "Offers the hairstyles, beards and other head parts that you have yet to earn."), false, Applies::NextUse),
            Toggle("LooksMenu", "bUnlockMakeup", Text("$FusionHUD_OptUnlockMakeup", "Unlock Makeup"),
                   Text("$FusionHUD_OptLooksMenu_bUnlockMakeup_Help", "Offers the makeup, tattoos and other face details that you have yet to earn."), false, Applies::NextUse),
            Setting{"LooksMenu", "sFaceTextures", Text("$FusionHUD_OptFaceTextures", "Face Texture Size"),
                    Text("$FusionHUD_OptLooksMenu_sFaceTextures_Help", "2048 paints faces in finer detail and uses more video memory."), Kind::Choice, "1024", 0, 0, 0, faceTextures, Applies::Restart},
        };
        constexpr std::array looksMenuGroups{Group{Text("$FusionHUD_OptLooksMenu", "Character Creation"), looksMenu}};
        constexpr std::array specialMenuMaster{
            Toggle("SpecialMenu", "bEnabled", Text("$FusionHUD_OptSpecialMenu", "SPECIAL Menu"),
                   Text("$FusionHUD_OptSpecialMenu_bEnabled_Help", "Character creation's SPECIAL form in the HUD's style: every stat with its point bar, the points left and the stat's description."),
                   true, Applies::NextUse),
        };
        constexpr std::array perkChartMaster{
            Toggle("PerkChart", "bEnabled", Text("$FusionHUD_OptPerkChart", "Perk Chart"), Text("$FusionHUD_OptPerkChart_bEnabled_Help", "The level-up perk chart in the HUD's style, each after its own game."),
                   false, Applies::NextUse),
        };
        constexpr std::array lockpickingMaster{
            Toggle("Lockpicking", "bEnabled", Text("$FusionHUD_OptLockpicking", "Lockpicking"), Text("$FusionHUD_OptLockpicking_bEnabled_Help", "The lockpicking screen's lock level, bobby pins and Exit hint in the HUD's style."),
                   true, Applies::NextUse),
        };
        constexpr std::array terminalMaster{
            Toggle("Terminals", "bEnabled", Text("$FusionHUD_OptTerminals", "Terminals"), Text("$FusionHUD_OptTerminals_bEnabled_Help", "Terminals in the HUD's style, with pages, menu items and the hacking game."),
                   true, Applies::NextUse),
        };
        constexpr std::array terminalDisplays{Choice{"monitor", Text("$FusionHUD_OptOnTheMonitor", "On the Monitor")}, Choice{"fullscreen", Text("$FusionHUD_OptFullScreen", "Full Screen")}};
        constexpr std::array terminalColors{Choice{"0", Text("$FusionHUD_OptAutomatic", "Automatic")}, Choice{"1", Text("$FusionHUD_OptOwnColor", "Own Color")}};
        constexpr std::array terminalDisplay{
            Pick("Terminals", "sDisplay", Text("$FusionHUD_OptTerminalDisplay", "Terminal Display"),
                 Text("$FusionHUD_OptTerminals_sDisplay_Help", "On the terminal's own screen, in your Pip-Boy colour, or flat over the whole screen in the HUD colour."),
                 "monitor", terminalDisplays),
            Pick("Terminals", "iColorMode", Text("$FusionHUD_OptTerminalColor", "Terminal Color"),
                 Text("$FusionHUD_OptTerminals_iColorMode_Help", "Automatic is your Pip-Boy's color on the terminal's own screen and on the Pip-Boy, and the HUD's in full screen. Own Color is one color for every terminal."),
                 "0", terminalColors),
            Color("Terminals", "iColor", Text("$FusionHUD_OptOwnColor", "Own Color"), Text("$FusionHUD_OptTerminals_iColor_Help", "Used when Terminal Color is Own Color; picking a color selects it."), "12FF15",
                  "iColorMode=1"),
            Toggle("Terminals", "bScreenEffect", Text("$FusionHUD_OptTerminalScreenEffect", "Screen Effect"),
                   Text("$FusionHUD_OptTerminals_bScreenEffect_Help", "On the monitor: the terminal's scanlines, flicker and Pip-Boy tint. Off draws a clean screen in the HUD colour."),
                   true, Applies::NextUse),
            Toggle("Terminals", "bInstant", Text("$FusionHUD_OptInstantTerminals", "Instant Terminals"),
                   Text("$FusionHUD_OptTerminals_bInstant_Help", "A terminal opens full screen where you stand: no walk-up or seat, so power armor works at every terminal. Locks, hacking, holotapes and scripts stay the game's."),
                   false, Applies::NextUse),
        };
        constexpr std::array terminalGroups{Group{Text("$FusionHUD_OptTerminals", "Terminals"), terminalDisplay}};
        constexpr std::array workshopMaster{
            Toggle("Workshop", "bEnabled", Text("$FusionHUD_OptWorkshopMenu", "Workshop Menu"), Text("$FusionHUD_OptWorkshop_bEnabled_Help", "The workshop build menu in the HUD's style, with a 3D preview."),
                   true, Applies::NextUse),
        };
        constexpr std::array workshopCamera{
            Toggle("Workshop", "bBuildCamera", Text("$FusionHUD_OptBuildCamera", "Build Camera"), Text("$FusionHUD_OptWorkshop_bBuildCamera_Help", "A free camera while you build; V or View toggles it. It can leave the build area, but you still build only inside it."),
                   true, Applies::NextUse),
            Toggle("Workshop", "bBuildCameraFastToggle", Text("$FusionHUD_OptBuildCameraFastToggle", "Toggle Camera Speed"), Text("$FusionHUD_OptWorkshop_bBuildCameraFastToggle_Help", "Press Sprint (D-pad right on a pad) once to fly fast and again to slow down. Off: fast only while you hold it."),
                   true, Applies::NextUse),
            Hotkey("buildCameraKey", Text("$FusionHUD_OptToggleBuildCamera", "Toggle Build Camera"), Text("$FusionHUD_OptWorkshop_sBuildCameraKey_Help", "Besides V, while building.")),
            Hotkey("buildSkyCameraKey", Text("$FusionHUD_OptOverheadBuildCamera", "Overhead Build Camera"), Text("$FusionHUD_OptWorkshop_sBuildSkyCameraKey_Help", "Look down from inside the build area.")),
            Hotkey("buildCameraControlsKey", Text("$FusionHUD_OptBuildCameraMenuControls", "Build Camera / Menu Controls"), Text("$FusionHUD_OptWorkshop_sBuildCameraControlsKey_Help", "Keep the free camera in place while browsing the build menu.")),
        };
        constexpr std::array placementModes{Choice{"snap", Text("$FusionHUD_PlacementSnap", "Snap")}, Choice{"collide", Text("$FusionHUD_PlacementCollide", "Collide")}, Choice{"free", Text("$FusionHUD_PlacementFree", "Free")}};
        constexpr std::array workshopStyle{
            Toggle("Workshop", "bFo76Style", Text("$FusionHUD_OptFO76BuildMenu", "FO76 Build Menu in Every Style"), Text("$FusionHUD_OptWorkshop_bFo76Style_Help", "Off: the build menu is drawn in your HUD style, so with a Fallout 76 style nothing changes. For Fallout 4's own build menu, turn off Workshop Menu."),
                   true, Applies::NextUse),
            Toggle("Workshop", "bPreview", Text("$FusionHUD_OptWorkshopPreview", "3D Preview"),
                   Text("$FusionHUD_OptWorkshop_bPreview_Help", "The selected object turns in 3D beside the menu. Off: no model is loaded or drawn, and Sim Settlements 2's panels may use that space."),
                   true, Applies::Live),
            Toggle("Workshop", "bModifyOnQ", Text("$FusionHUD_OptModifyOnQ", "Q Switches Build / Modify"), Text("$FusionHUD_OptWorkshop_bModifyOnQ_Help", "Q switches between Build and Modify as in Fallout 76, and M tags for search."),
                   true, Applies::Live),
            Toggle("Workshop", "bRefusalReasons", Text("$FusionHUD_OptRefusalReasons", "Why a Build Was Refused"), Text("$FusionHUD_OptWorkshop_bRefusalReasons_Help", "A refused Build says why (materials, perks, budget, placement) in a box that fades after a few seconds."),
                   true, Applies::Live),
            Float("Workshop", "fMaxGrabDistance", Text("$FusionHUD_OptMaxGrabDistance", "Held Object Reach"), Text("$FusionHUD_OptWorkshop_fMaxGrabDistance_Help", "How far the mouse wheel or the left stick pushes a held object away, in game units. Fallout 4 stops at 750; the build area still limits it."),
                  "6144", 1024, 16384, 512, Applies::NextUse),
            Pick("Workshop", "sPlacementMode", Text("$FusionHUD_OptPlacementMode", "Placement Mode"),
                 Text("$FusionHUD_OptWorkshop_sPlacementMode_Help", "Snap, Collide or Free while you place or hold an object. Cycle Placement Mode changes it as you build; it is saved, so it holds in every workshop and after a restart."),
                 "snap", placementModes),
            Hotkey("placementCycleKey", Text("$FusionHUD_OptCyclePlacement", "Cycle Placement Mode"),
                 Text("$FusionHUD_OptWorkshop_sPlacementKey_Help", "While placing or holding an object, cycles Snap (Fallout 4's rules), Collide (no snapping, must-snap waived) and Free (no snapping; floating, clipping, unsupported, terrain, water and overlap waived inside the build area). X on a pad. The mode is kept when you leave the workshop and saved.")),
            Toggle("Workshop", "bUndo", Text("$FusionHUD_OptUndo", "Undo / Redo"),
                   Text("$FusionHUD_OptWorkshop_bUndo_Help", "Undo and redo what you built, moved, rotated, scrapped or stored in this settlement, up to 200 steps, until you load a game. Undoing a scrap builds the object again and charges its cost again; wires can't come back."),
                   false, Applies::NextUse),
            Hotkey("workshopUndoKey", Text("$FusionHUD_OptUndoKey", "Undo"), Text("$FusionHUD_OptWorkshop_sUndoKey_Help", "In workshop mode.")),
            Hotkey("workshopRedoKey", Text("$FusionHUD_OptRedoKey", "Redo"), Text("$FusionHUD_OptWorkshop_sRedoKey_Help", "In workshop mode.")),
            Toggle("Workshop", "bLayers", Text("$FusionHUD_OptLayers", "Layers"),
                   Text("$FusionHUD_OptWorkshop_bLayers_Help", "Modify gets LAYERS: up to 15 named layers per settlement. What you build or move joins the active one; a layer can be highlighted, hidden while you build and renamed. Kept in the save."),
                   false, Applies::NextUse),
            Toggle("Workshop", "bClone", Text("$FusionHUD_OptClone", "Clone Objects"),
                   Text("$FusionHUD_OptWorkshop_bClone_Help", "In Modify, a key copies the object you hold or look at."), false, Applies::Live),
            Hotkey("workshopCloneKey", Text("$FusionHUD_OptCloneKey", "Clone"),
                 Text("$FusionHUD_OptWorkshop_sCloneKey_Help", "In Modify, copies the object you hold or look at: a held object is dropped where it is, then you hold a new one of the same kind, turned the same way, to place at its cost.")),
            Toggle("Workshop", "bCleanWorkshop", Text("$FusionHUD_CleanWorkshop", "Clean Workshop"),
                   Text("$FusionHUD_OptWorkshop_bCleanWorkshop_Help", "Options gets Clean Workshop at a settlement: after asking, it scraps everything in the build area you could scrap by hand. It can't be undone and clears the undo history."),
                   true, Applies::Live),
        };
        constexpr std::array workshopSession{
            Toggle("Workshop", "bFreeBuild", Text("$FusionHUD_OptFreeBuild", "Free Build"),
                   Text("$FusionHUD_OptWorkshop_bFreeBuild_Help", "While you build, nothing costs materials and a scrap gives nothing back, without god mode."),
                   false, Applies::NextUse),
            Toggle("Workshop", "bInvisible", Text("$FusionHUD_OptWorkshopInvisible", "Invisible to Enemies"),
                   Text("$FusionHUD_OptWorkshop_bInvisible_Help", "While you build, enemies lose track of you, as with a Stealth Boy."), false, Applies::NextUse),
            Toggle("Workshop", "bNoFallDamage", Text("$FusionHUD_OptNoFallDamage", "No Fall Damage"),
                   Text("$FusionHUD_OptWorkshop_bNoFallDamage_Help", "While you build and for 5 seconds after."), false, Applies::NextUse),
            Toggle("Workshop", "bUnlimitedCarry", Text("$FusionHUD_OptUnlimitedCarry", "Unlimited Carry Weight"),
                   Text("$FusionHUD_OptWorkshop_bUnlimitedCarry_Help", "While you build you are never over-encumbered."), false, Applies::NextUse),
            Toggle("Workshop", "bClearWeather", Text("$FusionHUD_OptClearWeather", "Clear Weather"),
                   Text("$FusionHUD_OptWorkshop_bClearWeather_Help", "Outdoors, the sky clears while you build and the weather comes back when you stop."), false, Applies::NextUse),
            Toggle("Workshop", "bFreezeTime", Text("$FusionHUD_OptFreezeTime", "Freeze Time"),
                   Text("$FusionHUD_OptWorkshop_bFreezeTime_Help", "While you build, the clock and everyone else stand still."), false, Applies::NextUse),
        };
        constexpr std::array workshopGroups{Group{Text("$FusionHUD_OptBuildMenu", "Build Menu"), workshopStyle},
                                            Group{Text("$FusionHUD_OptWhileBuilding", "While Building"), workshopSession},
                                            Group{Text("$FusionHUD_OptBuildCamera", "Build Camera"), workshopCamera}};
        constexpr std::array workbenchOriginal{
            Toggle("Workbench", "bUseOriginalMenus", Text("$FusionHUD_OptUseOriginalWorkbenchMenus", "Use Fallout 4's Workbench Menus"),
                   Text("$FusionHUD_OptWorkbench_bUseOriginalMenus_Help",
                        "Fallout 4's own menus at every workbench, with nothing from Fusion HUD. Inspecting from the Pip-Boy keeps its own setting."),
                   false, Applies::NextUse),
        };
        constexpr std::array originalWorkbench{Override{"Workbench", "bEnabled", false}, Override{"Workbench", "bAdvancedModDescriptions", false},
                                               Override{"Workbench", "bConfirmPanel", false}, Override{"Workbench", "bCraftQuantity", false},
                                               Override{"Workbench", "bQuickFree", false},
                                               Override{"Workbench", "bScrapItems", false}};
        constexpr std::array workbenchMaster{
            Toggle("Workbench", "bEnabled", Text("$FusionHUD_OptWorkbenchItemList", "Workbench Item List"), Text("$FusionHUD_OptWorkbench_bEnabled_Help", "The workbench's item list in the HUD's style."),
                   true, Applies::NextUse),
        };
        constexpr std::array workbenchHighlights{Choice{"stencil", Text("$FusionHUD_OptFallout76Outline", "Fallout 76 Outline")}, Choice{"vanilla", Text("$FusionHUD_OptFallout4Hatched", "Fallout 4 Hatched")},
                                                 Choice{"none", Text("$FusionHUD_OptNone", "None")}};
        constexpr std::array workbench{
            Pick("Workbench", "sHighlight", Text("$FusionHUD_OptWorkbenchHighlight", "Workbench Highlight"), Text("$FusionHUD_OptWorkbench_sHighlight_Help", "How the selected part is marked at mod stations."),
                 "stencil", workbenchHighlights),
            Toggle("Workbench", "bAdvancedModDescriptions", Text("$FusionHUD_OptAdvancedModDescriptions", "Advanced Mod Descriptions"),
                   Text("$FusionHUD_OptWorkbench_bAdvancedModDescriptions_Help", "Each stat's change on the item card and the highlighted mod's effects, as in FO76."),
                   true, Applies::Live),
            Toggle("Workbench", "bConfirmPanel", Text("$FusionHUD_OptWorkbenchConfirmPanel", "Workbench Confirm Panel"),
                   Text("$FusionHUD_OptWorkbench_bConfirmPanel_Help", "Scrap, craft and repair confirms as FO76's panel: have / need colours, tag and lock icons, condition before and after."),
                   true, Applies::Live),
            Toggle("Workbench", "bCraftQuantity", Text("$FusionHUD_OptCraftQuantity", "Set Quantity (Experimental)"),
                   Text("$FusionHUD_OptWorkbench_bCraftQuantity_Help", "Crafting more than one, or scrapping a stack of more than five, asks how many; the bench repeats its own step."),
                   false, Applies::Live),
            Toggle("Workbench", "bQuickFree", Text("$FusionHUD_OptQuickFreeBuilds", "Free Builds Skip Confirm"),
                   Text("$FusionHUD_OptWorkbench_bQuickFree_Help", "A build that costs no components and lacks no perk goes at once, without a confirm. Scrapping still asks."),
                   true, Applies::Live),
            Toggle("Workbench", "bScrapItems", Text("$FusionHUD_OptScrapItems", "Scrap Items"),
                   Text("$FusionHUD_OptWorkbench_bScrapItems_Help", "Z, or View on a pad, switches a weapons or armor bench's item list to your junk: Scrap takes one item apart, T or Y scraps every unlocked stack. Locked and quest items are kept."),
                   true, Applies::Live),
        };
        constexpr std::array workbenchList{
            Toggle("Workbench", "bSearch", Text("$FusionHUD_OptSearch", "Search"),
                   Text("$FusionHUD_OptWorkbench_bSearch_Help", "Ctrl+F, or the left stick on a pad, searches the item, mod and recipe lists by name and subtitle; Escape clears it."),
                   true, Applies::Live),
            Toggle("Workbench", "bCraftableOnly", Text("$FusionHUD_CraftableOnly", "Craftable Only"),
                   Text("$FusionHUD_OptWorkbench_bCraftableOnly_Help", "Mod and recipe lists start each visit with only what you can build now. Q, or View on a pad, switches it for the rest of the session."),
                   false, Applies::Live),
            Int("Workbench", "iPerkCards", Text("$FusionHUD_PerkCards", "Perk Cards"),
                Text("$FusionHUD_OptWorkbench_iPerkCards_Help", "How many required-perk cards the highlighted mod shows, 2 to 8; Fallout 4 shows 2."), "6", 2, 8, Applies::Live),
            Toggle("Workbench", "bModSubtitles", Text("$FusionHUD_OptModDescriptions", "Descriptions Under Mod Names"),
                   Text("$FusionHUD_OptWorkbench_bModSubtitles_Help", "Each mod's description as a dim line under its name at weapon, armor, power armor and robot benches."),
                   true, Applies::Live),
        };
        constexpr std::array workbenchGroups{Group{Text("$FusionHUD_OptOriginalMenus", "Original Menus"), workbenchOriginal, true},
                                             Group{Text("$FusionHUD_OptList", "List"), workbenchList},
                                             Group{Text("$FusionHUD_OptModStationsWithTheItemListOffToo", "Mod Stations (with the item list off too)"), workbench, true}};

        constexpr std::array mainMenuMaster{
            Toggle("MainMenu", "bEnabled", Text("$FusionHUD_OptMainMenu", "Main Menu"), Text("$FusionHUD_OptMainMenu_bEnabled_Help", "The title menu in the HUD's style, with its save list and settings pages."),
                   true, Applies::NextUse),
        };
        constexpr std::array saveLists{Choice{"extended", Text("$FusionHUD_OptExtended", "Extended")}, Choice{"vanilla", Text("$FusionHUD_OptVanilla", "Vanilla")}};
        constexpr std::array saveList{
            Pick("MainMenu", "sSaveList", Text("$FusionHUD_OptSaveList", "Save List"), Text("$FusionHUD_OptMainMenu_sSaveList_Help", "The Fallout 4 style's save page: ten saves (Extended) or Fallout 4's three."),
                 "extended", saveLists),
        };
        constexpr std::array menuThemes{Choice{"", Text("$FusionHUD_OptGameDefault", "Game default")}, Choice{"fnv", Text("$FusionHUD_OptNewVegas", "New Vegas")}, Choice{"fo3", Text("$FusionHUD_OptFallout3", "Fallout 3")}, Choice{"skyrim", Text("$FusionHUD_OptSkyrim", "Skyrim")}, Choice{"random", Text("$FusionHUD_OptRandom", "Random")}};
        constexpr std::array menuTheme{
            Pick("MainMenu", "sMenuMusic", Text("$FusionHUD_OptTitleTheme", "Title Theme"), Text("$FusionHUD_OptMainMenu_sMenuMusic_Help", "Which converted game's title music and background the title menu uses. Ignored without a conversion that ships one."),
                 "", menuThemes),
            Toggle("MainMenu", "bTitlePicture", Text("$FusionHUD_OptTitlePicture", "Title Picture"), Text("$FusionHUD_OptMainMenu_bTitlePicture_Help", "The converted game's title picture and logo. Off shows Fallout 4's title video; the music stays."),
                   true),
        };
        constexpr std::array menuNews{
            Toggle("MainMenu", "bHideNews", Text("$FusionHUD_OptHideNews", "Hide News"), Text("$FusionHUD_OptMainMenu_bHideNews_Help", "Hide the news message at the title menu's top right."), true),
        };
        constexpr std::array mainMenuGroups{Group{Text("$FusionHUD_OptSaveListTitleAndPauseMenus", "Save List (title and pause menus)"), saveList}, Group{Text("$FusionHUD_OptConvertedGames", "Converted Games"), menuTheme},
                                            Group{Text("$FusionHUD_OptNewsWithMainMenuOffToo", "News (with Main Menu off too)"), menuNews, true}};
        constexpr std::array gameOptions{
            std::string_view{"Window Mode (Restart)"}, std::string_view{"Resolution (Restart)"}, std::string_view{"VSync (Restart)"},
            std::string_view{"Texture Quality (Restart)"}, std::string_view{"Water Quality (Restart)"}, std::string_view{"God Rays"},
            std::string_view{"Shadow Quality (Restart)"}, std::string_view{"Shadow Distance"}, std::string_view{"Depth of Field"},
            std::string_view{"Third-Person Field of View"}, std::string_view{"First-Person Field of View"},
            std::string_view{"Gun and Hands Field of View"}, std::string_view{"Motion Blur"},
            std::string_view{"Lens Flare"}, std::string_view{"Ambient Occlusion"}, std::string_view{"Anti-Aliasing (Restart)"},
            std::string_view{"Anisotropic Filtering (Restart)"}, std::string_view{"Decal Quality (Restart)"},
            std::string_view{"Grass Density (Restart)"}, std::string_view{"Screen Space Reflections"}, std::string_view{"Wetness"},
            std::string_view{"Rain Occlusion"}, std::string_view{"Vertical Look Sensitivity"},
        };
        constexpr std::array pauseMenuMaster{
            Toggle("PauseMenu", "bEnabled", Text("$FusionHUD_OptPauseMenu", "Pause Menu"), Text("$FusionHUD_OptPauseMenu_bEnabled_Help", "The pause menu in the HUD's style, with its save / load list and settings pages."),
                   true, Applies::NextUse),
        };
        constexpr std::array pauseMenuLinks{Link("MainMenu", "sSaveList", Text("$FusionHUD_OptSaveList", "Save List"))};
        constexpr std::array pauseMenuGroups{Group{Text("$FusionHUD_OptShared", "Shared"), pauseMenuLinks, true}};
        constexpr std::array loadScreenMaster{
            Toggle("LoadScreen", "bEnabled", Text("$FusionHUD_OptLoadScreen", "Load Screen"), Text("$FusionHUD_OptLoadScreen_bEnabled_Help", "The loading screen's tip, level and spinner in the HUD's style."),
                   true, Applies::NextUse),
        };
        constexpr std::array deathScreenMaster{
            Toggle("DeathScreen", "bEnabled", Text("$FusionHUD_OptDeathScreen", "Death Screen"), Text("$FusionHUD_OptDeathScreen_bEnabled_Help", "A death screen in the HUD's style."),
                   true, Applies::NextUse),
        };
        constexpr std::array messageBoxMaster{
            Toggle("MessageBoxes", "bEnabled", Text("$FusionHUD_OptMessageBoxes", "Message Boxes"), Text("$FusionHUD_OptMessageBoxes_bEnabled_Help", "Confirms and script message boxes in the HUD's style."),
                   true, Applies::NextUse),
        };
        constexpr std::array messageBoxes{
            Toggle("MessageBoxes", "bScrollBody", Text("$FusionHUD_OptScrollLongMessages", "Scroll Long Messages"),
                   Text("$FusionHUD_OptMessageBoxes_bScrollBody_Help", "A message too long for its box scrolls with Page Up / Down, the right stick or the wheel, with a scroll bar. Off cuts it at the box's edge."),
                   true, Applies::NextUse),
        };
        constexpr std::array quickConfirm{
            Toggle("MessageBoxes", "bQuickConfirm", Text("$FusionHUD_OptQuickConfirm", "Quick Confirm"),
                   Text("$FusionHUD_OptMessageBoxes_bQuickConfirm_Help", "Buying, selling, crafting, adding mods and scrapping go through at once, without an \"are you sure\" box. Quantity sliders still ask how many. Legendary or favorited items, objects holding items, stealing and other mods' boxes still ask."),
                   false),
            Toggle("MessageBoxes", "bQuickConfirmTrading", Text("$FusionHUD_OptQuickConfirmTrading", "Trading and Take All"),
                   Text("$FusionHUD_OptMessageBoxes_bQuickConfirmTrading_Help", "Buying, selling, completing a trade and taking everything from a container. A trade that would leave you short or give caps away still asks."),
                   true),
            Toggle("MessageBoxes", "bQuickConfirmWorkbench", Text("$FusionHUD_OptQuickConfirmWorkbench", "Workbenches"),
                   Text("$FusionHUD_OptMessageBoxes_bQuickConfirmWorkbench_Help", "Crafting, cooking, chemistry, adding mods and scrapping an item at a workbench. Legendary, favorited and locked items still ask before they are scrapped."),
                   true),
            Toggle("MessageBoxes", "bQuickConfirmWorkshop", Text("$FusionHUD_OptQuickConfirmWorkshop", "Workshop"),
                   Text("$FusionHUD_OptMessageBoxes_bQuickConfirmWorkshop_Help", "Scrapping, storing and repairing settlement objects. An object with items inside still asks."),
                   true),
        };
        constexpr std::array messageBoxGroups{Group{Text("$FusionHUD_OptMessageBoxes", "Message Boxes"), messageBoxes},
                                              Group{Text("$FusionHUD_OptQuickConfirm", "Quick Confirm"), quickConfirm, true}};

        constexpr std::array messagesMaster{
            Toggle("Notifications", "bEnabled", Text("$FusionHUD_OptFusionMessages", "Fusion Messages"), Text("$FusionHUD_OptNotifications_bEnabled_Help", "Draw HUD messages, objective popups and quest notices in the HUD's style."), true),
        };
        constexpr std::array rewardPresentations{Choice{"auto", Text("$FusionHUD_OptAutomatic", "Automatic")}, Choice{"traditional", Text("$FusionHUD_OptTraditional", "Traditional")},
                                                 Choice{"banner", Text("$FusionHUD_OptRewardBanner", "Reward Banner")}};
        constexpr std::array rewardItemArt{Choice{"model", Text("$FusionHUD_OptItemArtModel", "3D Model")}, Choice{"icon", Text("$FusionHUD_OptItemArtIcon", "Icon")},
                                           Choice{"none", Text("$FusionHUD_OptNone", "None")}};
        constexpr std::array rewards{
            Pick("Notifications", "sRewardPresentation", Text("$FusionHUD_OptRewardPresentation", "Reward Presentation"), Text("$FusionHUD_OptNotifications_sRewardPresentation_Help", "How mod rewards show: the game's pickup message or Fallout 76's reward banner."),
                 "auto", rewardPresentations),
            Pick("Notifications", "sRewardItemArt", Text("$FusionHUD_OptRewardItemArt", "Reward Banner Item"), Text("$FusionHUD_OptNotifications_sRewardItemArt_Help", "What the reward banner shows with a legendary or unique item's name: its turning 3D model, its icon, or nothing."),
                 "model", rewardItemArt),
            Toggle("Notifications", "bCurrencyPopups", Text("$FusionHUD_OptCurrencyPopups", "Currency Popups"), Text("$FusionHUD_OptNotifications_bCurrencyPopups_Help", "A \"+N\" popup beside the currency icon when you gain caps, or a mod's own currency."), true),
            Toggle("Notifications", "bCurrencyColors", Text("$FusionHUD_OptCurrencyColors", "Colored Currency Icons"), Text("$FusionHUD_OptNotifications_bCurrencyColors_Help", "Currency popups draw each currency's icon in its own colors (caps: a red cap with a white logo) instead of the HUD color."), false),
        };
        constexpr std::array messagesLinks{Link("Status", "bObjectivePopups", Text("$FusionHUD_OptFallout4ObjectivePopups", "Fallout 4 Objective Popups"))};
        constexpr std::array messagesGroups{Group{Text("$FusionHUD_OptRewards", "Rewards"), rewards, true},
                                            Group{Text("$FusionHUD_OptShared", "Shared"), messagesLinks, true}};
        constexpr std::array locationNameMaster{
            Toggle("LocationName", "bEnabled", Text("$FusionHUD_OptFusionLocationName", "Fusion Location Name"), Text("$FusionHUD_OptLocationName_bEnabled_Help", "Draw the place name shown on entering a location in the HUD's style."), true),
        };
        constexpr std::array subtitlesMaster{
            Toggle("Subtitles", "bEnabled", Text("$FusionHUD_OptFusionSubtitles", "Fusion Subtitles"), Text("$FusionHUD_OptSubtitles_bEnabled_Help", "Draw subtitles in the HUD's style instead of the game's."), true),
        };
        constexpr std::array subtitlesLook{
            Toggle("Subtitles", "bBackground", Text("$FusionHUD_OptSubtitleBackground", "Subtitle Background"), Text("$FusionHUD_OptSubtitles_bBackground_Help", "A dark, soft-edged background behind subtitles."), false),
        };
        constexpr std::array subtitlesGroups{Group{Text("$FusionHUD_OptLook", "Look"), subtitlesLook}};

        constexpr std::array pipboyEngine{std::string_view{"Pip-Boy Screen Effects"}};

        constexpr std::array categories{
            Category{"look", Text("$FusionHUD_OptLookAndColors", "Look & Colors"), "\xEF\x94\xBF", {}, true},                                             // palette
            Category{"hud", Text("$FusionHUD_OptHealthAndMeters", "Health & Meters"), "\xEF\x88\x9E"},                                                        // heart-pulse
            Category{"compass", Text("$FusionHUD_OptCompassAndQuests", "Compass & Quests"), "\xEF\x85\x8E"},                                                // compass
            Category{"combat", Text("$FusionHUD_OptCombat", "Combat"), "\xEF\x81\x9B"},                     // crosshairs
            Category{"looting", Text("$FusionHUD_OptLooting", "Looting"), "\xEF\x92\x9E"},                  // box-open
            Category{"inventory", Text("$FusionHUD_OptInventoryAndTrading", "Inventory & Trading"), "\xEF\x97\x8D"},                                                  // weight-hanging
            Category{"pipboy", Text("$FusionHUD_OptPipBoy", "Pip-Boy"), "\xEF\x84\x8B", pipboyEngine},      // tablet
            Category{"menus", Text("$FusionHUD_OptMenusAndDialogue", "Menus & Dialogue"), "\xEF\x83\x89"},                                                    // bars
            Category{"crafting", Text("$FusionHUD_OptCraftingAndBuilding", "Crafting & Building"), "\xEF\x9B\xA3"},                                                 // hammer
            Category{"notifications", Text("$FusionHUD_OptMessagesAndSubtitles", "Messages & Subtitles"), "\xEF\x83\xB3"},                                              // bell
            Category{"screens", Text("$FusionHUD_OptTitleAndGameOptions", "Title & Game Options"), "\xEF\x84\x88"},                                                // desktop
        };

        constexpr std::array healMaster{
            Toggle("Heal", "bEnabled", Text("$FusionHUD_OptHealHotkey", "Heal Hotkey"), Text("$FusionHUD_OptHeal_bEnabled_Help", "A key (H) and D-pad Right use your best healing item, as in Fallout 76."), true),
        };
        constexpr std::array healKey{Hotkey("healKey", Text("$FusionHUD_OptHealKey", "Heal Key"), Text("$FusionHUD_OptHeal_sKey_Help", "D-pad Right on a controller unless you change it."))};
        constexpr std::array healView{Toggle("Heal", "bPopup", Text("$FusionHUD_OptDPadPopup", "D-Pad Popup"), Text("$FusionHUD_OptHeal_bPopup_Help", "Using the heal key shows a D-pad with the pressed direction lit and how many of the item are left, as in Fallout 76."), true)};
        constexpr std::array aidUseMaster{
            Toggle("AidUse", "bEnabled", Text("$FusionHUD_OptAidUse", "Use Aid Items in the World"), Text("$FusionHUD_OptAidUse_bEnabled_Help", "Looking at food, a drink or another aid item, R (X on a gamepad) takes it and uses one, as R plays a holotape. E still takes it and holding E still grabs it."), true),
        };
        constexpr std::array healGroups{Group{Text("$FusionHUD_OptKey", "Key"), healKey}, Group{Text("$FusionHUD_OptView", "View"), healView}};

        constexpr std::array features{
            Feature{"health-status", "Status", Text("$FusionHUD_OptHealthAPAmmo", "Health, AP & Ammo"), Text("$FusionHUD_OptStatus_Summary2", "Health, AP, needs, status icons and the grenade counter."), "hud", statusMaster, statusGroups},
            Feature{"contextual-hud", "ContextualHUD", Text("$FusionHUD_OptHideOrFadeHUD", "Hide or Fade the HUD"), Text("$FusionHUD_OptContextualHUD_Summary", "HUD visibility: elements fade out when not needed and back in when they matter."), "hud", contextualMaster, contextualGroups},
            Feature{"power-armor-hud", "Status", Text("$FusionHUD_OptPowerArmorHUD", "Power Armor HUD"), Text("$FusionHUD_OptPowerArmorHUD_Summary", "The helmet display, or the normal HUD in power armor."), "hud", {}, powerArmorHudGroups},
            Feature{"weapon-condition", "WeaponCondition", Text("$FusionHUD_OptWeaponCondition", "Weapon Condition"), Text("$FusionHUD_OptWeaponCondition_Summary", "The equipped weapon's condition, as a bar or the weapon's own picture."), "hud", weaponConditionMaster, weaponConditionGroups},
            Feature{"xp-bar", "Experience", Text("$FusionHUD_OptXPBar", "XP Bar"), Text("$FusionHUD_OptExperience_Summary", "XP gains and level-ups in the HUD's style."), "hud", experienceMaster, {}},
            Feature{"clock", "Clock", Text("$FusionHUD_OptClock", "Day, Date & Time"), Text("$FusionHUD_OptClock_Summary", "The game's weekday, date and time in an upper corner."), "hud", clockMaster, clockGroups},
            Feature{"death-tracker", "DeathTracker", Text("$FusionHUD_OptDeathTracker", "Death Tracker"), Text("$FusionHUD_OptDeathTracker_Summary", "How many times your character died, and was knocked down. Move or resize it with Edit HUD Layout."), "hud", {}, deathTrackerGroups},
            Feature{"hud-widgets", "", Text("$FusionHUD_OptHudWidgets", "Widgets from Other Mods"), Text("$FusionHUD_OptHudWidgets_Summary", "Move, resize or hide what other mods show with HUDFramework."), "hud", {}, {}},
            Feature{"advanced-compass", "Compass", Text("$FusionHUD_OptCompass", "Compass"), Text("$FusionHUD_OptCompass_Summary", "Distances, labels, height arrows, coloured dots and lootable corpses."), "compass", advancedCompassMaster, advancedCompassGroups, {}, "Compass"},
            Feature{"quest-tracker", "Status", Text("$FusionHUD_OptQuestTracker", "Quest Tracker"), Text("$FusionHUD_OptQuestTracker_Summary", "Objectives on screen, their timers and popups."), "compass", {}, questTrackerGroups},
            Feature{"world-markers", "WorldMarkers", Text("$FusionHUD_OptWorldMarkers", "World Markers"), Text("$FusionHUD_OptWorldMarkers_Summary", "Quest, location, companion and enemy markers in the world."), "compass", worldMarkers, worldMarkerGroups, {}, "World Markers"},
            Feature{"crosshair", "Crosshair", Text("$FusionHUD_OptCrosshair", "Crosshair"), Text("$FusionHUD_OptCrosshair_Summary", "Any game's crosshairs in any style, a dot-only mode and hit markers."), "combat", crosshairMaster, crosshairGroups, {}, "Crosshair"},
            Feature{"damage-numbers", "DamageNumbers", Text("$FusionHUD_OptDamageNumbers", "Damage Numbers"), Text("$FusionHUD_OptDamageNumbers_Summary", "Floating numbers at your hits."), "combat", damageMaster, damageGroups},
            Feature{"floating-healthbars", "Healthbars", Text("$FusionHUD_OptFloatingHealthbars", "Floating Healthbars"), Text("$FusionHUD_OptHealthbars_Summary", "Health, name and level over enemies, allies or neutrals."), "combat", floatingHealthbars, healthbarGroups},
            Feature{"target-panel", "TargetPanel", Text("$FusionHUD_OptTargetDetailsPanel", "Target Details Panel"), Text("$FusionHUD_OptTargetPanel_Summary", "Health numbers and resistances under the target's bar."), "combat", targetPanelMaster, targetPanelGroups},
            Feature{"vats", "VATS", Text("$FusionHUD_OptVATS", "V.A.T.S."), Text("$FusionHUD_OptVATS_Summary", "Hit chances, body part health and queued shots in the HUD's style."), "combat", vatsMaster, {}},
            Feature{"scopes", "Scope", Text("$FusionHUD_OptScopes", "Scopes"), Text("$FusionHUD_OptScope_Summary", "Hold Breath hint, breath meter and zoom while scoped."), "combat", scopeMaster, {}},
            Feature{"heal-hotkey", "Heal", Text("$FusionHUD_OptHealHotkey", "Heal Hotkey"), Text("$FusionHUD_OptHeal_Summary", "One key uses your best healing item."), "combat", healMaster, healGroups},
            Feature{"quick-loot", "QuickLoot", Text("$FusionHUD_OptQuickLoot", "Quick Loot"), Text("$FusionHUD_OptQuickLoot_Summary", "The container quick-loot list and its stats card."), "looting", quickLootMaster, quickLootGroups},
            Feature{"area-loot", "AreaLoot", Text("$FusionHUD_OptAreaLoot", "Area Loot"), Text("$FusionHUD_OptAreaLoot_Summary", "Loot every nearby corpse from one: their rows, or stacked rows."), "looting", areaLootMaster, areaLootGroups},
            Feature{"corpse-highlight", "CorpseHighlight", Text("$FusionHUD_OptCorpseHighlight", "Corpse Highlight"), Text("$FusionHUD_OptCorpseHighlight_Summary", "Nearby corpses with loot glow in the HUD style's look."), "looting", corpseHighlightMaster, corpseHighlightGroups},
            Feature{"item-hover", "ItemHover", Text("$FusionHUD_OptItemsInTheWorld", "Items in the World"), Text("$FusionHUD_OptItemHover_Summary", "Icons, components and a stats card on world pickups."), "looting", itemHoverMaster, itemHoverGroups},
            Feature{"aid-use", "AidUse", Text("$FusionHUD_OptAidUse", "Use Aid Items in the World"), Text("$FusionHUD_OptAidUse_Summary", "R eats, drinks or uses the aid item under the crosshair."), "looting", aidUseMaster, {}},
            Feature{"item-lists", "ItemLists", Text("$FusionHUD_OptItemLists", "Item Lists"), Text("$FusionHUD_OptItemLists_Summary", "Icons, columns, sorting and search in every item list."), "inventory", itemListsMaster, itemListsGroups},
            Feature{"item-icons", "Icons", Text("$FusionHUD_OptItemIcons", "Item Icons"), Text("$FusionHUD_OptIcons_Summary", "How item icons look in every list, the Favorites wheel and the hover card: their own pictures, flat icons or FallUI's, and their colours."), "inventory", {}, itemIconsGroups},
            Feature{"item-sorter", "ItemSorter", Text("$FusionHUD_OptFISItemSorter", "FIS Item Sorter"), Text("$FusionHUD_OptItemSorter_Summary", "FIS (FallUI Item Sorter) tags: clean names, category colours and lists grouped by category."), "inventory", itemSorterMaster, itemSorterGroups},
            Feature{"transfer", "Transfer", Text("$FusionHUD_OptContainersAndVendors", "Containers & Vendors"), Text("$FusionHUD_OptTransfer_Summary", "Containers, companions and vendors in Fallout 76's two-panel window."), "inventory", transferMaster, transferGroups},
            Feature{"pipboy-list", "PipboyList", Text("$FusionHUD_OptPipBoyList", "Pip-Boy List"), Text("$FusionHUD_OptPipboyList_Summary", "The Pip-Boy's item list with icons, columns, sorting and search."), "pipboy", pipboyListMaster, pipboyListGroups},
            Feature{"pipboy-tabs", "PipboyTabs", Text("$FusionHUD_OptPipBoyTabs", "Pip-Boy Tabs"), Text("$FusionHUD_OptPipboyTabs_Summary", "Fallout 76's ITEM, DATA and STAT tabs. Restart to apply."), "pipboy", pipboyTabsMaster, pipboyTabsGroups},
            Feature{"quick-boy", "QuickBoy", Text("$FusionHUD_OptQuickBoy", "Quick-Boy"), Text("$FusionHUD_OptQuickBoy_Summary", "The Pip-Boy drawn flat in front of you, its size and colour."), "pipboy", quickBoyMaster, quickBoyGroups},
            Feature{"read-tracking", "ReadTracking", Text("$FusionHUD_OptReadTracking", "Read Tracking"), Text("$FusionHUD_OptReadTracking_Summary", "Read notes, holotapes and magazines dim in the Pip-Boy list; keys mark them read or pin them."), "pipboy", readTrackingMaster, readTrackingGroups},
            Feature{"inspect-card", "InspectCard", Text("$FusionHUD_OptInspectCard", "Inspect Card"), Text("$FusionHUD_OptInspectCard_Summary", "Fallout 76's item card when inspecting."), "pipboy", inspectCardMaster, {}},
            Feature{"inspect-rename", "InspectRename", Text("$FusionHUD_OptRenameInInspect", "Rename in Inspect"), Text("$FusionHUD_OptInspectRename_Summary", "Rename weapons and armor from the Pip-Boy."), "pipboy", inspectRenameMaster, {}},
            Feature{"favorites", "Favorites", Text("$FusionHUD_OptFavoritesWheel", "Favorites Wheel"), Text("$FusionHUD_OptFavorites_Summary", "The favorites menu: the style's own, or named favorites wheels."), "menus", favoritesMaster, favoritesGroups},
            Feature{"dialogue", "Dialogue", Text("$FusionHUD_OptDialogue", "Dialogue"), Text("$FusionHUD_OptDialogue_Summary", "Dialogue options as a wheel or a list."), "menus", dialogueMaster, dialogueGroups},
            Feature{"terminals", "Terminals", Text("$FusionHUD_OptTerminals", "Terminals"), Text("$FusionHUD_OptTerminals_Summary", "Terminal pages, menus and the hacking game."), "menus", terminalMaster, terminalGroups},
            Feature{"lockpicking", "Lockpicking", Text("$FusionHUD_OptLockpicking", "Lockpicking"), Text("$FusionHUD_OptLockpicking_Summary", "Lock level, bobby pins and hints."), "menus", lockpickingMaster, {}},
            Feature{"books", "Books", Text("$FusionHUD_OptBooksNotes", "Books & Notes"), Text("$FusionHUD_OptBooks_Summary", "Books and notes read in the HUD's style."), "menus", booksMaster, {}},
            Feature{"sleep-wait", "SleepWait", Text("$FusionHUD_OptSleepWait", "Sleep / Wait"), Text("$FusionHUD_OptSleepWait_Summary", "Hours, presets and a day dial."), "menus", sleepWaitMaster, sleepWaitGroups},
            Feature{"message-boxes", "MessageBoxes", Text("$FusionHUD_OptMessageBoxes", "Message Boxes"), Text("$FusionHUD_OptMessageBoxes_Summary", "Confirms and script message boxes."), "menus", messageBoxMaster, messageBoxGroups},
            Feature{"looks-menu", "LooksMenu", Text("$FusionHUD_OptLooksMenu", "Character Creation"), Text("$FusionHUD_OptLooksMenu_Summary", "Faces, hair, body and appearance presets."), "menus", looksMenuMaster, looksMenuGroups},
            Feature{"special-menu", "SpecialMenu", Text("$FusionHUD_OptSpecialMenu", "SPECIAL Menu"), Text("$FusionHUD_OptSpecialMenu_Summary", "Character creation's SPECIAL form: point bars and the points left."), "menus", specialMenuMaster, {}},
            Feature{"perk-chart", "PerkChart", Text("$FusionHUD_OptPerkChart", "Perk Chart"), Text("$FusionHUD_OptPerkChart_Summary", "The level-up perk chart in each style's own look."), "menus", perkChartMaster, {}},
            Feature{"workbench", "Workbench", Text("$FusionHUD_OptWorkbenches", "Workbenches"), Text("$FusionHUD_OptWorkbench_Summary", "The workbench item list, and how the selected part is highlighted."), "crafting", workbenchMaster, workbenchGroups, {}, {}, "bUseOriginalMenus"},
            Feature{"workshop", "Workshop", Text("$FusionHUD_OptWorkshop", "Workshop"), Text("$FusionHUD_OptWorkshop_Summary", "Fallout 76's build menu with tiles, requirements and a 3D preview."), "crafting", workshopMaster, workshopGroups},
            Feature{"hud-messages", "Notifications", Text("$FusionHUD_OptPickupAndQuestMessages", "Pickup & Quest Messages"), Text("$FusionHUD_OptNotifications_Summary", "Item, quest and radio notices in the HUD's style; how rewards show."), "notifications", messagesMaster, messagesGroups},
            Feature{"location-name", "LocationName", Text("$FusionHUD_OptLocationName", "Location Name"), Text("$FusionHUD_OptLocationName_Summary", "The place name on entering a location."), "notifications", locationNameMaster, {}},
            Feature{"subtitles", "Subtitles", Text("$FusionHUD_OptSubtitles", "Subtitles"), Text("$FusionHUD_OptSubtitles_Summary", "Dialogue and general subtitles in the HUD's style."), "notifications", subtitlesMaster, subtitlesGroups},
            Feature{"main-menu", "MainMenu", Text("$FusionHUD_OptMainMenu", "Main Menu"), Text("$FusionHUD_OptMainMenu_Summary", "The title menu with its save list and settings pages."), "screens", mainMenuMaster, mainMenuGroups},
            Feature{"pause-menu", "PauseMenu", Text("$FusionHUD_OptPauseMenu", "Pause Menu"), Text("$FusionHUD_OptPauseMenu_Summary", "The pause menu with its save / load list and settings pages."), "screens", pauseMenuMaster, pauseMenuGroups},
            Feature{"load-screen", "LoadScreen", Text("$FusionHUD_OptLoadScreen", "Load Screen"), Text("$FusionHUD_OptLoadScreen_Summary", "The loading tip, level and spinner."), "screens", loadScreenMaster, {}},
            Feature{"death-screen", "DeathScreen", Text("$FusionHUD_OptDeathScreen", "Death Screen"), Text("$FusionHUD_OptDeathScreen_Summary", "A death screen, with the respawn countdown of a mod that has one."), "screens", deathScreenMaster, {}},
            Feature{"game-options", "", Text("$FusionHUD_OptGraphicsAndMouse", "Graphics & Mouse"), Text("$FusionHUD_OptGameGraphics_Summary", "Field of view, resolution, shadows and other settings of the game itself."), "screens", {}, {}, gameOptions},
        };

        // What players call a thing that its own name and help do not say. English: the translated name matches by itself.
        constexpr std::array searchWords{
            std::pair<std::string_view, std::string_view>{"General/sStyle", "theme skin look font"},
            std::pair<std::string_view, std::string_view>{"General/sColorScheme", "theme custom colors"},
            std::pair<std::string_view, std::string_view>{"General/sColorblind", "accessibility color blind"},
            std::pair<std::string_view, std::string_view>{"/hud.layout", "move resize scale size position hud widgets"},
            std::pair<std::string_view, std::string_view>{"General/sElements", "disable hud turn off vanilla menus"},
            std::pair<std::string_view, std::string_view>{"General/bFallout76Only", "simple advanced columns fo76 vanilla"},
            std::pair<std::string_view, std::string_view>{"health-status", "hp vitals stamina"},
            std::pair<std::string_view, std::string_view>{"power-armor-hud", "helmet visor dials"},
            std::pair<std::string_view, std::string_view>{"contextual-hud", "immersive immersion hide hud fade dynamic"},
            std::pair<std::string_view, std::string_view>{"ContextualHUD/sCompass", "hide compass remove disable"},
            std::pair<std::string_view, std::string_view>{"ContextualHUD/sCrosshair", "hide reticle"},
            std::pair<std::string_view, std::string_view>{"ContextualHUD/sQuests", "hide objectives"},
            std::pair<std::string_view, std::string_view>{"xp-bar", "experience level up"},
            std::pair<std::string_view, std::string_view>{"clock", "clock hour calendar day am pm watch"},
            std::pair<std::string_view, std::string_view>{"hud-widgets", "hudframework widget swf position scale sim settlements"},
            std::pair<std::string_view, std::string_view>{"advanced-compass", "radar"},
            std::pair<std::string_view, std::string_view>{"Compass/bShowDistances", "hide remove numbers metres meters range radar markers"},
            std::pair<std::string_view, std::string_view>{"quest-tracker", "objectives missions"},
            std::pair<std::string_view, std::string_view>{"world-markers", "objective waypoint floating icons"},
            std::pair<std::string_view, std::string_view>{"WorldMarkers/fQuestDistance", "objective quest marker range far"},
            std::pair<std::string_view, std::string_view>{"WorldMarkers/bQuest", "objective marker"},
            std::pair<std::string_view, std::string_view>{"crosshair", "reticle hitmarker"},
            std::pair<std::string_view, std::string_view>{"Crosshair/sHitMarker", "hitmarker"},
            std::pair<std::string_view, std::string_view>{"damage-numbers", "dmg hit numbers"},
            std::pair<std::string_view, std::string_view>{"floating-healthbars", "enemy hp bar health bar healthbar nameplate"},
            std::pair<std::string_view, std::string_view>{"Healthbars/bOnlyAfterDamage", "damaged hurt hit combat hide hp health bar healthbar nameplate"},
            std::pair<std::string_view, std::string_view>{"target-panel", "enemy hp resistance"},
            std::pair<std::string_view, std::string_view>{"vats", "vats"},
            std::pair<std::string_view, std::string_view>{"scopes", "sniper aim"},
            std::pair<std::string_view, std::string_view>{"heal-hotkey", "stimpak stimpack"},
            std::pair<std::string_view, std::string_view>{"quick-loot", "quickloot"},
            std::pair<std::string_view, std::string_view>{"area-loot", "arealoot aoe nearby"},
            std::pair<std::string_view, std::string_view>{"item-hover", "pickup tooltip item card"},
            std::pair<std::string_view, std::string_view>{"transfer", "trade barter shop merchant"},
            std::pair<std::string_view, std::string_view>{"item-lists", "inventory sort sorting"},
            std::pair<std::string_view, std::string_view>{"item-sorter", "fallui tags"},
            std::pair<std::string_view, std::string_view>{"pipboy-list", "pipboy inventory"},
            std::pair<std::string_view, std::string_view>{"pipboy-tabs", "pipboy"},
            std::pair<std::string_view, std::string_view>{"quick-boy", "quickboy pipboy flat"},
            std::pair<std::string_view, std::string_view>{"General/bCrtEffect", "crt pipboy pip-boy screen effects fx scanlines scan lines flicker glow retro"},
            std::pair<std::string_view, std::string_view>{"QuickBoy/bCrtEffect", "crt quickboy pipboy pip-boy screen effects fx scanlines scan lines flicker glow retro"},
            std::pair<std::string_view, std::string_view>{"favorites", "favourites quick weapon wheel"},
            std::pair<std::string_view, std::string_view>{"Favorites/bHoldToSelect", "release let go press tap quick select radial weapon wheel favourites"},
            std::pair<std::string_view, std::string_view>{"dialogue", "dialog conversation"},
            std::pair<std::string_view, std::string_view>{"looks-menu", "looksmenu face appearance"},
            std::pair<std::string_view, std::string_view>{"workshop", "settlement camp build"},
            std::pair<std::string_view, std::string_view>{"workbench", "crafting craft"},
            std::pair<std::string_view, std::string_view>{"hud-messages", "notifications popups"},
            std::pair<std::string_view, std::string_view>{"subtitles", "captions"},
            std::pair<std::string_view, std::string_view>{"main-menu", "title start"},
            std::pair<std::string_view, std::string_view>{"game-options", "fov graphics mouse sensitivity"},
            std::pair<std::string_view, std::string_view>{"Third-Person Field of View", "fov"},
            std::pair<std::string_view, std::string_view>{"First-Person Field of View", "fov"},
            std::pair<std::string_view, std::string_view>{"Gun and Hands Field of View", "fov viewmodel weapon arms"},
            std::pair<std::string_view, std::string_view>{"Pip-Boy Screen Effects", "pipboy scanlines flicker crt"},
        };

        bool Same(const Setting& row, std::string_view section, std::string_view key) {
            return row.kind != Kind::Link && row.section == section && row.key == key;
        }
    }

    std::span<const Category> Categories() { return categories; }
    std::span<const Setting> Globals() { return globals; }
    std::span<const Feature> Features() { return features; }
    std::span<const Override> HintsOnlyOverrides() { return hintsOnly; }
    std::span<const Override> Fallout76OnlyOverrides() { return fallout76Only; }
    std::span<const Override> OriginalWorkbenchOverrides() { return originalWorkbench; }

    const Feature* HomeOf(std::string_view section, std::string_view key) {
        for (const auto& feature : features) {
            for (const auto& row : feature.masters)
                if (Same(row, section, key)) return &feature;
            for (const auto& group : feature.groups)
                for (const auto& row : group.settings)
                    if (Same(row, section, key)) return &feature;
        }
        return nullptr;
    }

    std::string_view SearchWords(std::string_view id) {
        for (const auto& [name, words] : searchWords)
            if (name == id) return words;
        return {};
    }

    const Setting* Find(std::string_view section, std::string_view key) {
        for (const auto& row : globals)
            if (Same(row, section, key)) return &row;
        for (const auto& feature : features) {
            for (const auto& row : feature.masters)
                if (Same(row, section, key)) return &row;
            for (const auto& group : feature.groups)
                for (const auto& row : group.settings)
                    if (Same(row, section, key)) return &row;
        }
        return nullptr;
    }

    Elements ParseElements(std::string_view value) {
        return value == "off" ? Elements::Off : value == "hints" ? Elements::Hints : value == "hud" ? Elements::Hud : Elements::On;
    }

    std::vector<Override> OverridesFor(Elements mode) {
        std::vector<Override> out;
        if (mode == Elements::On) return out;
        if (mode == Elements::Hud) {
            constexpr std::array<std::string_view, 5> menus{"inventory", "pipboy", "menus", "crafting", "screens"};
            for (const auto& feature : features)
                // Quick loot draws with these two.
                if (std::ranges::contains(menus, feature.category) && feature.id != "item-lists" && feature.id != "item-sorter")
                    for (const auto& row : feature.masters) out.push_back({row.section, row.key, false});
            out.insert(out.end(), originalWorkbench.begin(), originalWorkbench.end());
            out.push_back({"QuickBoy", "bPadSwitchesView", false});
            return out;
        }
        out.assign(hintsOnly.begin(), hintsOnly.end());
        if (mode == Elements::Off) out.push_back({"MessageBoxes", "bQuickConfirm", false});
        if (mode == Elements::Off)
            for (const auto& feature : features)
                for (const auto& row : feature.masters)
                    if (std::ranges::none_of(out, [&](const Override& o) { return o.section == row.section && o.key == row.key; }))
                        out.push_back({row.section, row.key, false});
        return out;
    }

    std::optional<Forced> ForcedValue(Presets presets, std::string_view section, std::string_view key) {
        const auto find = [&](const auto& rows, ForcedBy by) -> std::optional<Forced> {
            for (const auto& row : rows)
                if (row.section == section && row.key == key) return Forced{row, by};
            return std::nullopt;
        };
        if (auto found = find(OverridesFor(presets.elements), ForcedBy::Elements)) return found;
        return presets.fallout76Only ? find(fallout76Only, ForcedBy::Fallout76Only) : std::nullopt;
    }

    std::string PresetName(Presets presets, ForcedBy by) {
        if (by == ForcedBy::Fallout76Only) return fusionhud::i18n::Text("$FusionHUD_OptFallout76Only", "Fallout 76 Features Only");
        return presets.elements == Elements::Off   ? fusionhud::i18n::Text("$FusionHUD_OptFusionHUDOff", "Fusion HUD Off")
               : presets.elements == Elements::Hud ? fusionhud::i18n::Text("$FusionHUD_OptHudOnly", "HUD Only")
                                                   : fusionhud::i18n::Text("$FusionHUD_OptHintsOnly", "Hints Only");
    }

    std::string DisplayLabel(const Setting& row, Presets presets) {
        std::string label = row.label.Shown();
        if (row.kind == Kind::Link) return label;
        const auto forced = ForcedValue(presets, row.section, row.key);
        if (!forced) return label;
        auto value = forced->to.value ? fusionhud::i18n::Text("$FusionHUD_OptOnLower", "on") : fusionhud::i18n::Text("$FusionHUD_OptOffLower", "off");
        for (const auto& choice : row.choices)
            if (choice.value == forced->to.choice) value = choice.label.Shown();
        return label + std::format(" ({}: {})", value, PresetName(presets, forced->by));
    }
}
