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
        constexpr Setting Bind(std::string_view section, std::string_view key, Words label, Words help,
                               std::string_view fallback) {
            return {section, key, label, help, Kind::Key, fallback};
        }
        constexpr Setting Chord(std::string_view section, std::string_view key, Words label, Words help,
                                std::string_view fallback) {
            return {section, key, label, help, Kind::Key, fallback, 0, 0, 0, {}, Applies::Live, {}, true};
        }
        constexpr Setting Reticle(std::string_view key, Words label, Words help) {
            return {"Crosshair", key, label, help, Kind::Crosshair, ""};
        }
        constexpr Setting Action(std::string_view id, Words label, Words help) {
            return {"", id, label, help, Kind::Action};
        }

        constexpr std::array elementChoices{Choice{"on", Text("$FusionHUD_OptOn", "On")}, Choice{"hints", Text("$FusionHUD_OptPipBoyHotkeyHintsOnly", "Pip-Boy Hotkey Hints Only")}, Choice{"off", Text("$FusionHUD_OptOff", "Off")}};
        constexpr std::array hintsOnly{
            Override{"Workshop", "bEnabled", false},
            Override{"Status", "bEnabled", false}, Override{"Status", "bObjectivePopups", true}, Override{"Notifications", "bEnabled", false}, Override{"LocationName", "bEnabled", false}, Override{"Subtitles", "bEnabled", false}, Override{"Experience", "bEnabled", false}, Override{"WeaponCondition", "bEnabled", false},
            Override{"Crosshair", "bEnabled", false}, Override{"DamageNumbers", "bEnabled", false}, Override{"ItemHover", "bEnabled", false},
            Override{"ItemHover", "bStats", false}, Override{"Healthbars", "bEnemies", false},
            Override{"Healthbars", "bAllies", false}, Override{"Healthbars", "bNeutrals", false},
            Override{"TargetPanel", "bEnabled", false}, Override{"QuickLoot", "bEnabled", false}, Override{"QuickLoot", "bHideCompletely", false},
            Override{"QuickLoot", "bStats", false}, Override{"PipboyTabs", "bEnabled", false},
            Override{"InspectCard", "bEnabled", false}, Override{"InspectRename", "bEnabled", false}, Override{"Heal", "bEnabled", false}, Override{"SleepWait", "bEnabled", false}, Override{"LooksMenu", "bEnabled", false}, Override{"SpecialMenu", "bEnabled", false}, Override{"PerkChart", "bEnabled", false}, Override{"Favorites", "bEnabled", false}, Override{"MessageBoxes", "bEnabled", false}, Override{"Dialogue", "bEnabled", false}, Override{"Books", "bEnabled", false}, Override{"MainMenu", "bEnabled", false}, Override{"PauseMenu", "bEnabled", false}, Override{"Transfer", "bEnabled", false}, Override{"ItemLists", "bEnabled", false},Override{"DeathScreen", "bEnabled", false}, Override{"LoadScreen", "bEnabled", false}, Override{"Lockpicking", "bEnabled", false}, Override{"Terminals", "bEnabled", false}, Override{"VATS", "bEnabled", false}, Override{"Scope", "bEnabled", false}, Override{"Workbench", "bEnabled", false}, Override{"QuickBoy", "bEnabled", false}, Override{"QuickBoy", "bPadSwitchesView", false},
        };

        constexpr Setting Link(std::string_view section, std::string_view key, Words label) {
            return {section, key, label, "", Kind::Link};
        }

        constexpr std::array styles{Choice{"auto", Text("$FusionHUD_OptAutomatic", "Automatic")}, Choice{"fo76", Text("$FusionHUD_OptFallout76", "Fallout 76")}, Choice{"fo76minimal", Text("$FusionHUD_OptFallout76Minimal", "Fallout 76 Minimal")},
                                    Choice{"fo4", Text("$FusionHUD_OptFallout4", "Fallout 4")}, Choice{"london", Text("$FusionHUD_OptFalloutLondon", "Fallout: London")},
                                    Choice{"fnv",Text("$FusionHUD_OptFallout3NewVegas", "Fallout 3 / New Vegas")}, Choice{"skyrim", Text("$FusionHUD_OptSkyrim", "Skyrim")}, Choice{"starfield", Text("$FusionHUD_OptStarfield", "Starfield")}};

        constexpr std::array colorSchemes{Choice{"hud", Text("$FusionHUD_OptHUDColor", "HUD Color")}, Choice{"dark", Text("$FusionHUD_OptDark", "Dark")}, Choice{"fo76", Text("$FusionHUD_OptFallout76", "Fallout 76")},
                                          Choice{"starfield", Text("$FusionHUD_OptStarfield", "Starfield")}};
        // Keys follow fusionui::colorblind::kPalettes.
        constexpr std::array colorblindModes{Choice{"off", Text("$FusionHUD_OptOff", "Off")}, Choice{"okabe-ito", Text("$FusionHUD_OptOkabeIto", "Okabe-Ito")},
                                             Choice{"tol-bright", Text("$FusionHUD_OptTolBright", "Tol Bright")}, Choice{"tol-muted", Text("$FusionHUD_OptTolMuted", "Tol Muted")}};

        constexpr std::array iconColors{Choice{"colored", Text("$FusionHUD_OptColored", "Colored")}, Choice{"monochrome", Text("$FusionHUD_OptMonochrome", "Monochrome")}};

        constexpr std::array globals{
            Pick("General", "sElements", Text("$FusionHUD_OptFusionHUDElements", "Fusion HUD Elements"), Text("$FusionHUD_OptGeneral_sElements_Help", "On draws every feature; Hints Only keeps just the Pip-Boy hint bar; Off draws nothing."),
                 "on", elementChoices),
            Pick("General", "sStyle", Text("$FusionHUD_OptStyle", "Style"), Text("$FusionHUD_OptGeneral_sStyle_Help", "Layout, fonts and frames of the HUD; Automatic follows the converted game whose world you are in, then the Pip-Boy you wear or a mod's choice, else Fallout 76."),
                 "auto", styles),
            Toggle("General", "bStyleFollowsPipboy", Text("$FusionHUD_OptStyleFollowsPipBoy", "Style Follows Pip-Boy"), Text("$FusionHUD_OptGeneral_bStyleFollowsPipboy_Help", "With Style on Automatic, the style follows the Pip-Boy model you wear."),
                   true),
            Pick("General", "sColorScheme", Text("$FusionHUD_OptColorScheme", "Color Scheme"), Text("$FusionHUD_OptGeneral_sColorScheme_Help", "Your HUD colour, Fallout 76's golds and creams in the Fallout 76 styles, or Starfield's whites and greys in every style."),
                 "hud", colorSchemes),
            Pick("General", "sColorblind", Text("$FusionHUD_OptColorblind", "Colorblind"), Text("$FusionHUD_OptGeneral_sColorblind_Help", "Enemies, friends, quests and map locations in colors every color vision tells apart, in every style and in Fusion Map. Your HUD color and color scheme stay."),
                 "off", colorblindModes),
            Setting{"General", "sHighlightColor", Text("$FusionHUD_OptHighlightColor", "Highlight Color"), Text("$FusionHUD_OptGeneral_sHighlightColor_Help", "Titles and selection highlights of the Fallout 76 styles. Automatic is a darker shade of the HUD color (Fallout 76's gold under its color scheme)."),
                    Kind::Highlight, "auto"},
            Int("General", "iShadowOpacity", Text("$FusionHUD_OptShadowOpacity", "Shadow Opacity"), Text("$FusionHUD_OptGeneral_iShadowOpacity_Help", "Fallout 4 style: how dark the HUD's drop shadow is, in percent."), "100", 0, 100, Applies::Live),
            Pick("General", "sIconColors", Text("$FusionHUD_OptIconColors", "Icon Colors"), Text("$FusionHUD_OptGeneral_sIconColors_Help", "Colored gives item icons their category's colour; Monochrome draws them in one ink."),
                 "colored", iconColors),
            Setting{"General", "sIconColorSet", Text("$FusionHUD_OptIconColorSet", "Icon Color Set"), Text("$FusionHUD_OptGeneral_sIconColorSet_Help", "The colours of Colored icons, from a file in F4SE/Plugins/FusionHUD/ColorSets."),
                    Kind::ColorSet, "Default"},
            Action("hud.layout", Text("$FusionHUD_OptEditHUDLayout", "Edit HUD Layout"), Text("$FusionHUD_OptHudLayout_Help", "Move, resize and hide HUD pieces over sample content.")),
        };

        constexpr std::array statusMaster{
            Toggle("Status", "bEnabled", Text("$FusionHUD_OptHealthStatus", "Health Status"), Text("$FusionHUD_OptStatus_bEnabled_Help", "The native health, action point and status meters, compass and quest tracker."), true),
        };
        constexpr std::array distanceUnits{Choice{"metric", Text("$FusionHUD_OptMetric", "Metric")}, Choice{"imperial", Text("$FusionHUD_OptImperial", "Imperial")}, Choice{"generic", Text("$FusionHUD_OptGeneric", "Generic")}};
        constexpr std::array magickaBars{Choice{"auto", Text("$FusionHUD_OptAutomatic", "Automatic")}, Choice{"on", Text("$FusionHUD_OptOn", "On")}, Choice{"off", Text("$FusionHUD_OptOff", "Off")}};
        constexpr std::array statusMeters{
            Link("ContextualHUD", "bEnabled", Text("$FusionHUD_OptHUDVisibilityAlwaysOrContextual", "HUD Visibility: Always or Contextual")),
            Toggle("Status", "bDynamicGrenadeIcon", Text("$FusionHUD_OptDynamicGrenadeIcon", "Dynamic Grenade Icon"), Text("$FusionHUD_OptStatus_bDynamicGrenadeIcon_Help", "Draw the grenade counter's icon from the equipped grenade or mine itself."), true),
            Pick("Status", "sMagickaBar", Text("$FusionHUD_OptMagickaBar", "Magicka Bar"), Text("$FusionHUD_OptStatus_sMagickaBar_Help", "A magicka bar beside health and AP for mods with a magic system."),
                 "auto", magickaBars),
            Pick("Status", "sDistanceUnits", Text("$FusionHUD_OptDistanceUnits", "Distance Units"), Text("$FusionHUD_OptStatus_sDistanceUnits_Help", "How compass and world marker distances read: metres, feet and miles, or game units."),
                 "metric", distanceUnits),
            Toggle("Status", "bLocationIcons", Text("$FusionHUD_OptCompassLocationIcons", "Compass Location Icons"), Text("$FusionHUD_OptStatus_bLocationIcons_Help", "Locations show their map icon on the compass instead of Fallout 3 / New Vegas triangles."), false),
            Toggle("Status", "bDotIcons", Text("$FusionHUD_OptDamageOverTimeIcons", "Damage-over-Time Icons"), Text("$FusionHUD_OptStatus_bDotIcons_Help", "Fire, poison, bleed, radiation and cryo icons beside your health bar and the target's while they burn you or it, as in Fallout 76."), true),
            Toggle("Status", "bEdgeHitFlash", Text("$FusionHUD_OptScreenEdgeHitFlash", "Screen-Edge Hit Flash"), Text("$FusionHUD_OptStatus_bEdgeHitFlash_Help", "When you are hit, the screen edge on the attacker's side flashes red, as in Fallout 76. Fallout 4's own direction arcs stay."), true),
            Toggle("Status", "bStockWidgets", Text("$FusionHUD_OptStyledStockWidgets", "Styled Stock Widgets"), Text("$FusionHUD_OptStatus_bStockWidgets_Help", "Fallout 4's crippled-limb Vault Boy takes the style's colour, and the power armor no-power warning shows as a plate in the style's look. Off: Fallout 4's own."), true),
            Toggle("Status", "bPowerArmorNormalHud", Text("$FusionHUD_OptPowerArmorNormalHud", "Normal HUD in Power Armor"), Text("$FusionHUD_OptStatus_bPowerArmorNormalHud_Help", "Hide the power armor helmet's own HUD (its dials and visor display) and show this HUD as outside the armor, with a fusion core gauge: charge, spare cores and a warning when the core is empty."), false),
            Toggle("Status", "bQuestDetails", Text("$FusionHUD_OptQuestTrackerDetails", "Quest Tracker Details"), Text("$FusionHUD_OptStatus_bQuestDetails_Help", "Fallout 76's tracker extras: an icon per quest type, timers that turn red in their last minute, objective meters, and COMPLETED, FAILED, OPTIONAL and OR rows."), true),
        };
        constexpr std::array immersion{
            Toggle("Status", "bHideAmmo", Text("$FusionHUD_OptHideAmmoCounter", "Hide Ammo Counter"), Text("$FusionHUD_OptStatus_bHideAmmo_Help", "Immersion: never show the clip and reserve numbers."), false),
            Toggle("Status", "bHideGrenades", Text("$FusionHUD_OptHideGrenadeCounter", "Hide Grenade Counter"), Text("$FusionHUD_OptStatus_bHideGrenades_Help", "Immersion: never show the grenade or mine count."), false),
            Toggle("Status", "bHideNeeds", Text("$FusionHUD_OptHideHungerAndThirst", "Hide Hunger and Thirst"), Text("$FusionHUD_OptStatus_bHideNeeds_Help", "Immersion: never show the hunger and thirst meters."), false),
        };
        // Keys follow contextual::kKeys; the master's off is Always.
        constexpr std::array contextualMaster{
            Toggle("ContextualHUD", "bEnabled", Text("$FusionHUD_OptContextualHUD", "Contextual HUD"), Text("$FusionHUD_OptContextualHUD_bEnabled_Help", "Contextual fades each HUD element out until it matters; off always shows them."), false),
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
            Pick("ContextualHUD", "sNeeds", Text("$FusionHUD_OptHungerAndThirst", "Hunger and Thirst"), Text("$FusionHUD_OptContextualHUD_sNeeds_Help", "Contextual: shows after needs change and while one runs low."), "contextual",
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
        constexpr std::array contextualGroups{Group{Text("$FusionHUD_OptElementsAlwaysContextualHidden", "Elements (Always / Contextual / Hidden)"), contextualElements},
                                              Group{Text("$FusionHUD_OptTiming", "Timing"), contextualTiming}};
        constexpr std::array questTracker{
            Toggle("Status", "bObjectivePopups", Text("$FusionHUD_OptFallout4ObjectivePopups", "Fallout 4 Objective Popups"), Text("$FusionHUD_OptStatus_bObjectivePopups_Help", "Also show Fallout 4's objective list when objectives change."), false),
        };
        constexpr std::array statusGroups{Group{Text("$FusionHUD_OptMeters", "Meters"), statusMeters}, Group{Text("$FusionHUD_OptImmersion", "Immersion"), immersion}, Group{Text("$FusionHUD_OptQuestTracker", "Quest Tracker"), questTracker}};
        constexpr std::array weaponConditionMaster{
            Toggle("WeaponCondition", "bEnabled", Text("$FusionHUD_OptWeaponCondition", "Weapon Condition"), Text("$FusionHUD_OptWeaponCondition_bEnabled_Help", "Show the equipped weapon's condition when a mod reports it."), true),
        };
        constexpr std::array conditionStyles{Choice{"bar", Text("$FusionHUD_OptBar", "Bar")}, Choice{"weapon", Text("$FusionHUD_OptWeapon", "Weapon")}};
        constexpr std::array weaponCondition{
            Pick("WeaponCondition", "sStyle", Text("$FusionHUD_OptConditionDisplay", "Condition Display"), Text("$FusionHUD_OptWeaponCondition_sStyle_Help", "Show condition as the style's bar, or as a picture of the weapon that darkens."),
                 "bar", conditionStyles),
        };
        constexpr std::array weaponConditionGroups{Group{Text("$FusionHUD_OptDisplay", "Display"), weaponCondition}};
        constexpr std::array experienceMaster{
            Toggle("Experience", "bEnabled", Text("$FusionHUD_OptNativeXPBar", "Native XP Bar"), Text("$FusionHUD_OptExperience_bEnabled_Help", "Draw XP gains and level-ups in the HUD's style instead of Fallout 4's XP meter."), true),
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
        constexpr std::array advancedCompassGroups{Group{Text("$FusionHUD_OptLabels", "Labels"), compassLabels}, Group{Text("$FusionHUD_OptHeightArrows", "Height Arrows"), compassHeight},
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

        constexpr std::array crosshairMaster{
            Toggle("Crosshair", "bEnabled", Text("$FusionHUD_OptNativeCrosshair", "Native Crosshair"), Text("$FusionHUD_OptCrosshair_bEnabled_Help", "Use the style's crosshair art, transitions and spread animation."), true),
        };
        constexpr std::array hitMarkers{Choice{"auto", Text("$FusionHUD_OptAuto", "Auto")}, Choice{"fo76", Text("$FusionHUD_OptFallout76", "Fallout 76")}, Choice{"fo4", Text("$FusionHUD_OptFallout4", "Fallout 4")},
                                        Choice{"fo3nv", Text("$FusionHUD_OptFallout3NewVegas", "Fallout 3 / New Vegas")}, Choice{"skyrim", Text("$FusionHUD_OptSkyrim", "Skyrim")},
                                        Choice{"starfield", Text("$FusionHUD_OptStarfield", "Starfield")}};
        constexpr std::array crosshair{
            Toggle("Crosshair", "bAlwaysDot", Text("$FusionHUD_OptAlwaysUseDotCrosshair", "Always Use Dot Crosshair"), Text("$FusionHUD_OptCrosshair_bAlwaysDot_Help", "Show only the small centre dot, never the other crosshairs."), false),
            Toggle("Crosshair", "bHideHolsteredDot", Text("$FusionHUD_OptHideDotWhenHolstered", "Hide Dot When Holstered"), Text("$FusionHUD_OptCrosshair_bHideHolsteredDot_Help", "With the weapon put away, show no crosshair instead of the centre dot."), false),
            Toggle("Crosshair", "bHideCrosshair", Text("$FusionHUD_OptHideCrosshair", "Hide Crosshair"), Text("$FusionHUD_OptCrosshair_bHideCrosshair_Help", "Hide the aiming crosshair and its spread."), false),
            Toggle("Crosshair", "bHideDot", Text("$FusionHUD_OptHideDotCrosshair", "Hide Dot Crosshair"), Text("$FusionHUD_OptCrosshair_bHideDot_Help", "Hide the plain centre dot."), false),
            Toggle("Crosshair", "bNoBloom", Text("$FusionHUD_OptDisableBloom", "Disable Bloom"), Text("$FusionHUD_OptCrosshair_bNoBloom_Help", "Keep the crosshair at its resting size, with no spread; accuracy is unchanged."), false),
            Toggle("Crosshair", "bWeaponReticles", Text("$FusionHUD_OptWeaponAwareCrosshair", "Weapon-Aware Crosshair"), Text("$FusionHUD_OptCrosshair_bWeaponReticles_Help", "Change the crosshair to suit the weapon in hand (rifle, shotgun, sniper, laser and more), drawn in the HUD style's own look. Pistols and melee keep the style's usual crosshair."), false),
            Pick("Crosshair", "sHitMarker", Text("$FusionHUD_OptHitMarkerStyle", "Hit Marker Style"), Text("$FusionHUD_OptCrosshair_sHitMarker_Help", "Whose hit, crit and kill markers show. Auto follows the HUD style; a game overrides it."), "auto", hitMarkers),
            Toggle("Crosshair", "bKillMarker", Text("$FusionHUD_OptKillMarkers", "Kill Markers"), Text("$FusionHUD_OptCrosshair_bKillMarker_Help", "Mark your killing blows. Off, a kill shows as a plain hit."), true),
        };
        constexpr std::array crosshairOverrides{
            Reticle("sGun", Text("$FusionHUD_OptGun", "Gun"), Text("$FusionHUD_OptCrosshair_sGun_Help", "The aiming crosshair with a weapon drawn. Needs Native Crosshair.")),
            Reticle("sDot", Text("$FusionHUD_OptDot", "Dot"), Text("$FusionHUD_OptCrosshair_sDot_Help", "The centre dot with the weapon holstered, or always with Always Use Dot Crosshair.")),
            Reticle("sActivate", Text("$FusionHUD_OptActivate", "Activate"), Text("$FusionHUD_OptCrosshair_sActivate_Help", "Over something you can use, loot or talk to.")),
            Reticle("sCommand", Text("$FusionHUD_OptCommand", "Command"), Text("$FusionHUD_OptCrosshair_sCommand_Help", "Commanding a companion or settler.")),
            Action("crosshair.folder", Text("$FusionHUD_OptOpenCrosshairFolder", "Open Crosshair Folder"), Text("$FusionHUD_OptCrosshairFolder_Help", "Add white transparent PNG or DDS files to a game's folder, then Refresh.")),
        };
        constexpr std::array crosshairGroups{Group{Text("$FusionHUD_OptCrosshair", "Crosshair"), crosshair}, Group{Text("$FusionHUD_OptCrosshairOverrides", "Crosshair Overrides"), crosshairOverrides}};
        constexpr std::array damageMaster{
            Toggle("DamageNumbers", "bEnabled", Text("$FusionHUD_OptFloatingDamageNumbers", "Floating Damage Numbers"), Text("$FusionHUD_OptDamageNumbers_bEnabled_Help", "Show the health damage of each hit as a number."), true),
        };
        constexpr std::array damageColors{Choice{"hud", Text("$FusionHUD_OptHUDColor", "HUD Color")}, Choice{"red", Text("$FusionHUD_OptRed", "Red")}};
        constexpr std::array damageNumbers{
            Pick("DamageNumbers", "sColor", Text("$FusionHUD_OptDamageNumberColor", "Damage Number Color"), Text("$FusionHUD_OptDamageNumbers_sColor_Help", "The numbers in your HUD colour or the game's warning red."), "hud", damageColors),
        };
        constexpr std::array damageGroups{Group{Text("$FusionHUD_OptDamageNumbers", "Damage Numbers"), damageNumbers}};
        constexpr std::array floatingHealthbars{
            Toggle("Healthbars", "bEnemies", Text("$FusionHUD_OptShowOnEnemies", "Show on Enemies"), Text("$FusionHUD_OptHealthbars_bEnemies_Help", "Floating health, name, level and stars over visible enemies."), false),
            Toggle("Healthbars", "bAllies", Text("$FusionHUD_OptShowOnAllies", "Show on Allies"), Text("$FusionHUD_OptHealthbars_bAllies_Help", "Floating healthbars for companions, teammates and settlers."), false),
            Toggle("Healthbars", "bNeutrals", Text("$FusionHUD_OptShowOnNeutral", "Show on Neutral"), Text("$FusionHUD_OptHealthbars_bNeutrals_Help", "Floating healthbars for other non-hostile actors. Hides the top target bar while enabled."), false),
        };
        constexpr std::array healthbarColors{
            Toggle("Healthbars", "bTeamColor", Text("$FusionHUD_OptUseTeamColor", "Use Team Color"), Text("$FusionHUD_OptHealthbars_bTeamColor_Help", "Use a dedicated healthbar color for the player's team."), false),
            Color("Healthbars", "iTeamColor", Text("$FusionHUD_OptTeamColor", "Team Color"), Text("$FusionHUD_OptHealthbars_iTeamColor_Help", "The color of team members' healthbars, names and badges."), "5EDBFF", "bTeamColor=1"),
        };
        constexpr std::array healthbarGroups{Group{Text("$FusionHUD_OptTeamColorAlsoTheMainTargetBar", "Team Color (also the main target bar)"), healthbarColors, true}};
        constexpr std::array targetPanelMaster{
            Toggle("TargetPanel", "bEnabled", Text("$FusionHUD_OptShowExpandedPanel", "Show Expanded Panel"), Text("$FusionHUD_OptTargetPanel_bEnabled_Help", "Show health numbers and resistances in a box under the target's bar."), true),
        };
        constexpr std::array targetPanelLinks{Link("Healthbars", "iTeamColor", Text("$FusionHUD_OptTeamColor", "Team Color"))};
        constexpr std::array targetPanelGroups{Group{Text("$FusionHUD_OptShared", "Shared"), targetPanelLinks, true}};
        constexpr std::array vatsMaster{
            Toggle("VATS", "bEnabled", Text("$FusionHUD_OptVATS", "V.A.T.S."), Text("$FusionHUD_OptVATS_bEnabled_Help", "V.A.T.S. in the HUD's style: hit chances, body part health and queued shots."),
                   true, Applies::NextUse),
        };
        constexpr std::array scopeMaster{
            Toggle("Scope", "bEnabled", Text("$FusionHUD_OptScopes", "Scopes"), Text("$FusionHUD_OptScope_bEnabled_Help", "The Hold Breath hint, breath meter and zoom in the HUD's style while scoped."),
                   false, Applies::NextUse),
        };

        constexpr std::array quickLootMaster{
            Toggle("QuickLoot", "bEnabled", Text("$FusionHUD_OptNativeQuickLoot", "Native Quick Loot"), Text("$FusionHUD_OptQuickLoot_bEnabled_Help", "Draw the quick-loot list and button prompts in the HUD's style."), true),
        };
        constexpr std::array quickLoot{
            Toggle("QuickLoot", "bStats", Text("$FusionHUD_OptQuickLootItemStats", "Quick Loot Item Stats"), Text("$FusionHUD_OptQuickLoot_bStats_Help", "A card under the quick-loot list with the selected item's weight, value and condition."), false),
        };
        constexpr std::array quickLootLists{
            Toggle("QuickLoot", "bListEnhancements", Text("$FusionHUD_OptSortingSearchAndColumns", "Sorting, Search and Columns"), Text("$FusionHUD_OptQuickLoot_bListEnhancements_Help", "Quick loot's order, search and columns."), true, Applies::NextUse),
            Link("ItemLists", "bEnabled", Text("$FusionHUD_OptItemListEnhancements", "Item List Enhancements")),
        };
        constexpr std::array quickLootImmersion{
            Toggle("QuickLoot", "bHideCompletely", Text("$FusionHUD_OptDisableQuickLootCompletely", "Disable Quick Loot Completely"), Text("$FusionHUD_OptQuickLoot_bHideCompletely_Help", "Immersion: no container list at all; the activate key opens the transfer menu."), false, Applies::NextUse),
        };
        constexpr std::array quickLootGroups{Group{Text("$FusionHUD_OptQuickLoot", "Quick Loot"), quickLoot}, Group{Text("$FusionHUD_OptImmersionWithNativeQuickLootOffToo", "Immersion (with Native Quick Loot off too)"), quickLootImmersion, true},
                                             Group{Text("$FusionHUD_OptItemListsNeedsItemListEnhancements", "Item Lists (needs Item List Enhancements)"), quickLootLists, true}};
        constexpr std::array areaLootMaster{
            Toggle("AreaLoot", "bEnabled", Text("$FusionHUD_OptAreaLoot", "Area Loot"), Text("$FusionHUD_OptAreaLoot_bEnabled_Help", "Looting a corpse also lists the loot of every nearby corpse, as in Fallout 76."), true),
        };
        constexpr std::array areaLoot{
            Toggle("AreaLoot", "bQuickLoot", Text("$FusionHUD_OptAreaLootInQuickLoot", "Area Loot in Quick Loot"), Text("$FusionHUD_OptAreaLoot_bQuickLoot_Help", "Include nearby corpses in quick loot."), true),
            Toggle("AreaLoot", "bStackItems", Text("$FusionHUD_OptStackAreaLoot", "Stack Area Loot"), Text("$FusionHUD_OptAreaLoot_bStackItems_Help", "Combine matching items from nearby corpses into one row."), false, Applies::NextUse),
            Float("AreaLoot", "fDistance", Text("$FusionHUD_OptDistance", "Distance"), Text("$FusionHUD_OptAreaLoot_fDistance_Help", "Game units from you. Fallout 76 uses 2100."), "2100", 500, 4096, 100,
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
            Toggle("ItemHover", "bStats", Text("$FusionHUD_OptItemHoverStats", "Item Hover Stats"), Text("$FusionHUD_OptItemHover_bStats_Help", "A card under a world pickup's name with its stats, weight and value."), false),
        };
        constexpr std::array itemHoverGroups{Group{Text("$FusionHUD_OptWorldItems", "World Items"), itemHover}};
        constexpr std::array transferMaster{
            Toggle("Transfer", "bEnabled", Text("$FusionHUD_OptTransferWindow", "Transfer Window"), Text("$FusionHUD_OptTransfer_bEnabled_Help", "Containers, companions and vendors in the HUD's style."),
                   true, Applies::NextUse),
        };
        constexpr std::array transferLists{
            Toggle("Transfer", "bListEnhancements", Text("$FusionHUD_OptContainersBarter", "Containers & Barter"), Text("$FusionHUD_OptTransfer_bListEnhancements_Help", "Item list enhancements in both panels of the transfer window."), true,
                   Applies::NextUse),
            Toggle("Transfer", "bVendorListEnhancements", Text("$FusionHUD_OptCurrencyVendors", "Currency Vendors"), Text("$FusionHUD_OptTransfer_bVendorListEnhancements_Help", "Item list enhancements in other mods' currency trade menus (Tales' scrip and gold)."),
                   true, Applies::NextUse),
            Link("ItemLists", "bEnabled", Text("$FusionHUD_OptItemListEnhancements", "Item List Enhancements")),
        };
        constexpr std::array transferGroups{Group{Text("$FusionHUD_OptItemListsNeedsItemListEnhancements", "Item Lists (needs Item List Enhancements)"), transferLists, true}};
        constexpr std::array itemListsMaster{
            Toggle("ItemLists", "bEnabled", Text("$FusionHUD_OptInventoryEnhancements", "Inventory Enhancements"), Text("$FusionHUD_OptItemLists_bEnabled_Help", "Item icons, stat columns, sorting, search and the keyring in the item lists below."),
                   true, Applies::NextUse),
        };
        constexpr std::array itemListRows{
            Toggle("ItemLists", "bIcons", Text("$FusionHUD_OptItemIcons", "Item Icons"), Text("$FusionHUD_OptItemLists_bIcons_Help", "Each row's item icon."), true, Applies::NextUse),
            Toggle("ItemLists", "bIconColors", Text("$FusionHUD_OptColoredItemIcons", "Colored Item Icons"), Text("$FusionHUD_OptItemLists_bIconColors_Help", "Icons take their item type's colour; off draws them in the row's ink."),
                   true, Applies::NextUse),
            Link("General", "sIconColors", Text("$FusionHUD_OptIconColors", "Icon Colors")),
            Link("General", "sIconColorSet", Text("$FusionHUD_OptIconColorSet", "Icon Color Set")),
        };
        constexpr std::array itemListOrder{
            Toggle("ItemLists", "bSearch", Text("$FusionHUD_OptSearch", "Search"), Text("$FusionHUD_OptItemLists_bSearch_Help", "Ctrl+F (or the left stick outside trades) searches the list by name."),
                   true, Applies::NextUse),
            Int("ItemLists", "iSort", Text("$FusionHUD_OptDefaultItemOrder", "Default Item Order"), Text("$FusionHUD_OptItemLists_iSort_Help", "The sort column lists open with, from 0 (game order) to 14 (radiation)."),
                "0", 0, 14, Applies::NextUse),
            Toggle("ItemLists", "bDescending", Text("$FusionHUD_OptLargestFirst", "Largest First"), Text("$FusionHUD_OptItemLists_bDescending_Help", "The default order runs high to low."), false, Applies::NextUse),
            Toggle("ItemLists", "bRememberSort", Text("$FusionHUD_OptRememberItemOrder", "Remember Item Order"), Text("$FusionHUD_OptItemLists_bRememberSort_Help", "Each list reopens with the order last picked there, for the rest of the game session."), true,
                   Applies::NextUse),
        };
        constexpr std::array itemListsCovered{
            Link("PipboyList", "bEnabled", Text("$FusionHUD_OptPipBoyItemList", "Pip-Boy Item List")),
            Link("Transfer", "bListEnhancements", Text("$FusionHUD_OptContainersBarter", "Containers & Barter")),
            Link("Transfer", "bVendorListEnhancements", Text("$FusionHUD_OptCurrencyVendors", "Currency Vendors")),
            Link("QuickLoot", "bListEnhancements", Text("$FusionHUD_OptQuickLoot", "Quick Loot")),
        };
        constexpr std::array itemListsGroups{Group{Text("$FusionHUD_OptRows", "Rows"), itemListRows}, Group{Text("$FusionHUD_OptSearchOrder", "Search & Order"), itemListOrder},
                                             Group{Text("$FusionHUD_OptListsCovered", "Lists Covered"), itemListsCovered}};
        constexpr std::array itemSorterMaster{
            Toggle("ItemSorter", "bEnabled", Text("$FusionHUD_OptFISItemSorter", "FIS Item Sorter"), Text("$FusionHUD_OptItemSorter_bEnabled_Help", "Support for FIS (FallUI Item Sorter): an item's [Tag] sets its category, icon colour and place in the list, and leaves its name. Items without a tag are unchanged."),
                   true, Applies::NextUse),
        };
        constexpr std::array itemSorterRows{
            Toggle("ItemSorter", "bShowTags", Text("$FusionHUD_OptShowTags", "Show Tags"), Text("$FusionHUD_OptItemSorter_bShowTags_Help", "Keep the [Tag] in front of item names."), false, Applies::NextUse),
            Toggle("ItemSorter", "bCategorySort", Text("$FusionHUD_OptGroupByCategory", "Group by Category"), Text("$FusionHUD_OptItemSorter_bCategorySort_Help", "Lists keep each FIS category together, in FIS's order; the chosen column sorts inside each."),
                   true, Applies::NextUse),
            Toggle("ItemSorter", "bAutoTag", Text("$FusionHUD_OptTagUntaggedItems", "Tag Untagged Items"), Text("$FusionHUD_OptItemSorter_bAutoTag_Help", "With FIS installed but no naming plugin (its Light mode), items are tagged from FIS's own rule files, in the game's language."),
                   true, Applies::NextUse),
            Link("IconLibrary", "bEnabled", Text("$FusionHUD_OptTagIcons", "Tag Icons")),
        };
        constexpr std::array itemSorterGroups{Group{Text("$FusionHUD_OptRows", "Rows"), itemSorterRows}};
        constexpr std::array iconLibraryMaster{
            Toggle("IconLibrary", "bEnabled", Text("$FusionHUD_OptTagIcons", "Tag Icons"), Text("$FusionHUD_OptIconLibrary_bEnabled_Help", "As FallUI's Icon Library: a tagged item shows one icon for its FIS tag instead of its own picture, drawn from Fusion HUD's own icons."),
                   false, Applies::NextUse),
        };
        constexpr std::array iconLibraryLinks{Link("ItemSorter", "bEnabled", Text("$FusionHUD_OptFISItemSorter", "FIS Item Sorter")),
                                              Link("ItemLists", "bIcons", Text("$FusionHUD_OptItemIcons", "Item Icons"))};
        constexpr std::array iconLibraryGroups{Group{Text("$FusionHUD_OptNeedsFISItemSorter", "Needs FIS Item Sorter"), iconLibraryLinks, true}};

        constexpr std::array pipboyTabsMaster{
            Toggle("PipboyTabs", "bEnabled", Text("$FusionHUD_OptFallout76PipBoyTabs", "Fallout 76 Pip-Boy Tabs"), Text("$FusionHUD_OptPipboyTabs_bEnabled_Help", "Fallout 76's extra Pip-Boy tabs on ITEM, DATA and STAT, and scrolling item cards."), true, Applies::Restart),
        };
        constexpr std::array pipboyTabs{
            Int("PipboyTabs", "iNewItemCount", Text("$FusionHUD_OptItemsListedOnNEW", "Items Listed on NEW"), Text("$FusionHUD_OptPipboyTabs_iNewItemCount_Help", "How many recent pickups the NEW tab lists."), "20", 1,
                100, Applies::Restart),
        };
        constexpr std::array pipboyTabsGroups{Group{Text("$FusionHUD_OptTabs", "Tabs"), pipboyTabs}};
        constexpr std::array pipboyListMaster{
            Toggle("PipboyList", "bEnabled", Text("$FusionHUD_OptPipBoyItemList", "Pip-Boy Item List"), Text("$FusionHUD_OptPipboyList_bEnabled_Help", "Item icons, columns, sorting and search in the Pip-Boy's inventory lists."), true, Applies::NextUse),
        };
        constexpr std::array pipboyListLinks{Link("ItemLists", "bEnabled", Text("$FusionHUD_OptItemListEnhancements", "Item List Enhancements")),
                                             Link("ItemLists", "iSort", Text("$FusionHUD_OptDefaultItemOrder", "Default Item Order"))};
        constexpr std::array pipboyListGroups{Group{Text("$FusionHUD_OptSharedListOptions", "Shared List Options"), pipboyListLinks, true}};
        constexpr std::array readTrackingMaster{
            Toggle("ReadTracking", "bEnabled", Text("$FusionHUD_OptReadTracking", "Read Tracking"), Text("$FusionHUD_OptReadTracking_bEnabled_Help", "Read notes, holotapes and magazines draw dimmed in the Pip-Boy list with a suffix; reading or playing one there marks it read."), true),
        };
        constexpr std::array readTrackingRows{
            Int("ReadTracking", "iReadOpacity", Text("$FusionHUD_OptReadItemOpacity", "Read Item Opacity"), Text("$FusionHUD_OptReadTracking_iReadOpacity_Help", "How bright a read item draws, in percent."), "50", 0, 100, Applies::Live),
            Setting{"ReadTracking", "sReadSuffix", Text("$FusionHUD_OptReadSuffix", "Read Suffix"), Text("$FusionHUD_OptReadTracking_sReadSuffix_Help", "Added after a read item's name. The default follows the game's language."), Kind::Text, " (Read)"},
            Setting{"ReadTracking", "sMarkedSuffix", Text("$FusionHUD_OptPinnedSuffix", "Pinned Suffix"), Text("$FusionHUD_OptReadTracking_sMarkedSuffix_Help", "Added after a pinned item's name. A pinned item stays bright and reading it never marks it read."), Kind::Text, " (Pinned)"},
        };
        constexpr std::array readTrackingKeys{
            Chord("ReadTracking", "sToggleKey", Text("$FusionHUD_OptReadUnreadKey", "Read / Unread Key"), Text("$FusionHUD_OptReadTracking_sToggleKey_Help", "Marks the selected note, holotape or book read or unread. View + LB on a pad."), "78,0"),
            Chord("ReadTracking", "sMarkKey", Text("$FusionHUD_OptPinKey", "Pin Key"), Text("$FusionHUD_OptReadTracking_sMarkKey_Help", "Pins the selected note, holotape or book, for config holotapes and notes that repeat: it stays bright and reading it never marks it read. View + RB on a pad."), "78,1"),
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
        constexpr std::array quickBoyView{
            Toggle("QuickBoy", "bOpenInQuickBoy", Text("$FusionHUD_OptOpenInQuickBoy", "Open in Quick-Boy"), Text("$FusionHUD_OptQuickBoy_bOpenInQuickBoy_Help", "Open the Pip-Boy in Quick-Boy; off opens the arm Pip-Boy."), true),
            Float("QuickBoy", "fScale", Text("$FusionHUD_OptQuickBoySize", "Quick-Boy Size"), Text("$FusionHUD_OptQuickBoy_fScale_Help", "1.0 is the screen's own size, up to 1.5. Check the edges for clipping."), "1.0",
                  0.75, 1.5, 0.05, Applies::NextUse),
            Toggle("QuickBoy", "bPadSwitchesView", Text("$FusionHUD_OptPadSwitchesView", "View Button Switches View"), Text("$FusionHUD_OptQuickBoy_bPadSwitchesView_Help", "A tap of View switches between the arm Pip-Boy and Quick-Boy while the Pip-Boy has focus. Turn off if another mod uses View."), true),
            Bind("QuickBoy", "sViewKey", Text("$FusionHUD_OptSwitchPipBoyView", "Switch Pip-Boy View"), Text("$FusionHUD_OptQuickBoy_sViewKey_Help", "Only while the Pip-Boy has focus."), "122,0"),
        };
        constexpr std::array quickBoyColors{Choice{"0", Text("$FusionHUD_OptMatchPipBoy", "Match Pip-Boy")}, Choice{"2", Text("$FusionHUD_OptMatchHUD", "Match HUD")}, Choice{"1", Text("$FusionHUD_OptOwnColor", "Own Color")}};
        constexpr std::array quickBoyLook{
            Float("QuickBoy", "fBrightness", Text("$FusionHUD_OptQuickBoyBrightness", "Quick-Boy Brightness"), Text("$FusionHUD_OptQuickBoy_fBrightness_Help", "Brighten menu text and icons; 1.0 is the original brightness."), "1.0", 0.5, 3.0, 0.1, Applies::NextUse),
            Pick("QuickBoy", "iColorMode", Text("$FusionHUD_OptQuickBoyColor", "Quick-Boy Color"), Text("$FusionHUD_OptQuickBoy_iColorMode_Help", "The Quick-Boy's colour: your Pip-Boy's, your HUD's, or its own."), "0",
                 quickBoyColors),
            Color("QuickBoy", "iColor", Text("$FusionHUD_OptOwnColor", "Own Color"), Text("$FusionHUD_OptQuickBoy_iColor_Help", "Used when Quick-Boy Color is Own Color; picking a color selects it."), "FFB542",
                  "iColorMode=1"),
        };
        constexpr std::array quickBoyGroups{Group{Text("$FusionHUD_OptView", "View"), quickBoyView}, Group{Text("$FusionHUD_OptLook", "Look"), quickBoyLook}};

        constexpr std::array favoritesMaster{
            Toggle("Favorites", "bEnabled", Text("$FusionHUD_OptFavorites", "Favorites"), Text("$FusionHUD_OptFavorites_bEnabled_Help", "The favorites menu in the HUD's style, with a quick inventory to assign slots."),
                   true, Applies::NextUse),
        };
        constexpr std::array favoritesLayouts{Choice{"standard", Text("$FusionHUD_OptStandard", "Standard")}, Choice{"wheel", Text("$FusionHUD_OptWheel", "Wheel")}};
        constexpr std::array wheelCounts{Choice{"4", Text("$FusionHUD_OptFour", "Four")}, Choice{"6", Text("$FusionHUD_OptSix", "Six")}, Choice{"8", Text("$FusionHUD_OptEight", "Eight")}};
        constexpr std::array favorites{
            Pick("Favorites", "sLayout", Text("$FusionHUD_OptFavoritesLayout", "Favorites Layout"), Text("$FusionHUD_OptFavorites_sLayout_Help", "A favorites wheel with several named wheels, or the style's own favorites menu."),
                   "wheel", favoritesLayouts),
            Pick("Favorites", "sWheels", Text("$FusionHUD_OptWheelCount", "Wheel Count"), Text("$FusionHUD_OptFavorites_sWheels_Help", "How many named wheels the Wheel layout keeps, each with twelve slots."),
                   "4", wheelCounts),
            Toggle("Favorites", "bPause", Text("$FusionHUD_OptPauseWhileOpen", "Pause While Open"), Text("$FusionHUD_OptFavorites_bPause_Help", "Pause the game while the favorites menu is open."),
                   true, Applies::NextUse),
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
            Chord("Dialogue", "sHistoryKey", Text("$FusionHUD_OptHistoryKey", "History Key"),
                  Text("$FusionHUD_OptDialogue_sHistoryKey_Help", "Shows or hides the dialogue history. A gamepad uses a right stick click."), "72,0"),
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
        constexpr std::array sleepWaitGroups{Group{Text("$FusionHUD_OptSleepWait", "Sleep / Wait"), sleepWait}};
        constexpr std::array looksMenuMaster{
            Toggle("LooksMenu", "bEnabled", Text("$FusionHUD_OptLooksMenu", "Character Creation"), Text("$FusionHUD_OptLooksMenu_bEnabled_Help", "Character creation, the barber and the surgeon in the HUD's style."),
                   true, Applies::NextUse),
        };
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
        constexpr std::array terminalDisplay{
            Pick("Terminals", "sDisplay", Text("$FusionHUD_OptTerminalDisplay", "Display"),
                 Text("$FusionHUD_OptTerminals_sDisplay_Help", "On the terminal's own screen, in your Pip-Boy colour, or flat over the whole screen in the HUD colour."),
                 "monitor", terminalDisplays),
            Toggle("Terminals", "bScreenEffect", Text("$FusionHUD_OptTerminalScreenEffect", "Screen Effect"),
                   Text("$FusionHUD_OptTerminals_bScreenEffect_Help", "On the monitor: the terminal's scanlines, flicker and Pip-Boy tint. Off draws a clean screen in the HUD colour."),
                   true, Applies::NextUse),
        };
        constexpr std::array terminalGroups{Group{Text("$FusionHUD_OptTerminals", "Terminals"), terminalDisplay}};
        constexpr std::array workshopMaster{
            Toggle("Workshop", "bEnabled", Text("$FusionHUD_OptWorkshopMenu", "Workshop Menu"), Text("$FusionHUD_OptWorkshop_bEnabled_Help", "The workshop build menu in the HUD's style, with a 3D preview."),
                   true, Applies::NextUse),
        };
        constexpr std::array workshopCamera{
            Toggle("Workshop", "bBuildCamera", Text("$FusionHUD_OptBuildCamera", "Build Camera"), Text("$FusionHUD_OptWorkshop_bBuildCamera_Help", "A free camera inside the workshop's build area; V or View toggles it."),
                   true, Applies::NextUse),
            Bind("Workshop", "sBuildCameraKey", Text("$FusionHUD_OptToggleBuildCamera", "Toggle Build Camera"), Text("$FusionHUD_OptWorkshop_sBuildCameraKey_Help", "Besides V, while building."), "119,0"),
            Bind("Workshop", "sBuildSkyCameraKey", Text("$FusionHUD_OptOverheadBuildCamera", "Overhead Build Camera"), Text("$FusionHUD_OptWorkshop_sBuildSkyCameraKey_Help", "Look down from inside the build area."), "120,0"),
            Bind("Workshop", "sBuildCameraControlsKey", Text("$FusionHUD_OptBuildCameraMenuControls", "Build Camera / Menu Controls"), Text("$FusionHUD_OptWorkshop_sBuildCameraControlsKey_Help", "Keep the free camera in place while browsing the build menu."), "121,0"),
        };
        constexpr std::array workshopStyle{
            Toggle("Workshop", "bFo76Style", Text("$FusionHUD_OptFO76BuildMenu", "FO76 Build Menu"), Text("$FusionHUD_OptWorkshop_bFo76Style_Help", "Draw the build menu in FO76's style whatever the HUD style."),
                   true, Applies::NextUse),
            Toggle("Workshop", "bModifyOnQ", Text("$FusionHUD_OptModifyOnQ", "Q Switches Build / Modify"), Text("$FusionHUD_OptWorkshop_bModifyOnQ_Help", "Q switches between Build and Modify as in Fallout 76, and M tags for search."),
                   true, Applies::Live),
            Toggle("Workshop", "bRefusalReasons", Text("$FusionHUD_OptRefusalReasons", "Why a Build Was Refused"), Text("$FusionHUD_OptWorkshop_bRefusalReasons_Help", "A refused Build says why (materials, perks, budget, placement) in a box that fades after a few seconds."),
                   true, Applies::Live),
        };
        constexpr std::array workshopGroups{Group{Text("$FusionHUD_OptBuildMenu", "Build Menu"), workshopStyle}, Group{Text("$FusionHUD_OptBuildCamera", "Build Camera"), workshopCamera}};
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
        };
        constexpr std::array workbenchGroups{Group{Text("$FusionHUD_OptModStationsWithTheItemListOffToo", "Mod Stations (with the item list off too)"), workbench, true}};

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
        };
        constexpr std::array mainMenuGroups{Group{Text("$FusionHUD_OptSaveListTitleAndPauseMenus", "Save List (title and pause menus)"), saveList}, Group{Text("$FusionHUD_OptConvertedGames", "Converted Games"), menuTheme}};
        constexpr std::array mainMenuEngine{
            std::string_view{"Window Mode (Restart)"}, std::string_view{"Resolution (Restart)"}, std::string_view{"VSync (Restart)"},
            std::string_view{"Texture Quality (Restart)"}, std::string_view{"Water Quality (Restart)"}, std::string_view{"God Rays"},
            std::string_view{"Shadow Quality (Restart)"}, std::string_view{"Shadow Distance"}, std::string_view{"Depth of Field"},
            std::string_view{"Field of View"}, std::string_view{"First-Person Field of View"}, std::string_view{"Motion Blur"},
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
            Toggle("DeathScreen", "bEnabled", Text("$FusionHUD_OptDeathScreen", "Death Screen"), Text("$FusionHUD_OptDeathScreen_bEnabled_Help", "A death screen in the HUD's style, counting down to the reload."),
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
        constexpr std::array messageBoxGroups{Group{Text("$FusionHUD_OptMessageBoxes", "Message Boxes"), messageBoxes}};

        constexpr std::array messagesMaster{
            Toggle("Notifications", "bEnabled", Text("$FusionHUD_OptNativeNotifications", "Native Notifications"), Text("$FusionHUD_OptNotifications_bEnabled_Help", "Draw HUD messages, objective popups and quest notices in the HUD's style."), true),
        };
        constexpr std::array rewardPresentations{Choice{"auto", Text("$FusionHUD_OptAutomatic", "Automatic")}, Choice{"traditional", Text("$FusionHUD_OptTraditional", "Traditional")},
                                                 Choice{"banner", Text("$FusionHUD_OptRewardBanner", "Reward Banner")}};
        constexpr std::array rewards{
            Pick("Notifications", "sRewardPresentation", Text("$FusionHUD_OptRewardPresentation", "Reward Presentation"), Text("$FusionHUD_OptNotifications_sRewardPresentation_Help", "How mod rewards show: the game's pickup message or Fallout 76's reward banner."),
                 "auto", rewardPresentations),
            Toggle("Notifications", "bCurrencyPopups", Text("$FusionHUD_OptCurrencyPopups", "Currency Popups"), Text("$FusionHUD_OptNotifications_bCurrencyPopups_Help", "A \"+N\" popup beside the currency icon when you gain caps, or a mod's own currency."), true),
        };
        constexpr std::array messagesLinks{Link("Status", "bObjectivePopups", Text("$FusionHUD_OptFallout4ObjectivePopups", "Fallout 4 Objective Popups"))};
        constexpr std::array messagesGroups{Group{Text("$FusionHUD_OptRewardsWithNativeNotificationsOffToo", "Rewards (with Native Notifications off too)"), rewards, true},
                                            Group{Text("$FusionHUD_OptShared", "Shared"), messagesLinks, true}};
        constexpr std::array locationNameMaster{
            Toggle("LocationName", "bEnabled", Text("$FusionHUD_OptNativeLocationName", "Native Location Name"), Text("$FusionHUD_OptLocationName_bEnabled_Help", "Draw the place name shown on entering a location in the HUD's style."), true),
        };
        constexpr std::array subtitlesMaster{
            Toggle("Subtitles", "bEnabled", Text("$FusionHUD_OptNativeSubtitles", "Native Subtitles"), Text("$FusionHUD_OptSubtitles_bEnabled_Help", "Draw subtitles in the HUD's style instead of the game's."), true),
        };

        constexpr std::array pipboyEngine{std::string_view{"Pip-Boy Screen Effects"}};

        constexpr std::array categories{
            Category{"hud", Text("$FusionHUD_OptHUD", "HUD"), "\xEF\x88\x9E", {}, true},               // heart-pulse
            Category{"compass", Text("$FusionHUD_OptCompassMarkers", "Compass & Markers"), "\xEF\x85\x8E"},       // compass
            Category{"combat", Text("$FusionHUD_OptCombat", "Combat"), "\xEF\x81\x9B"},                   // crosshairs
            Category{"looting", Text("$FusionHUD_OptLooting", "Looting"), "\xEF\x92\x9E"},                 // box-open
            Category{"pipboy", Text("$FusionHUD_OptPipBoy", "Pip-Boy"), "\xEF\x84\x8B", pipboyEngine},  // tablet
            Category{"menus", Text("$FusionHUD_OptMenus", "Menus"), "\xEF\x83\x89"},                     // bars
            Category{"screens", Text("$FusionHUD_OptGameScreens", "Game Screens"), "\xEF\x84\x88"},            // desktop
            Category{"notifications", Text("$FusionHUD_OptNotifications", "Notifications"), "\xEF\x83\xB3"},     // bell
        };

        constexpr std::array healMaster{
            Toggle("Heal", "bEnabled", Text("$FusionHUD_OptHealHotkey", "Heal Hotkey"), Text("$FusionHUD_OptHeal_bEnabled_Help", "A key (H) and D-pad Right use your best healing item, as in Fallout 76."), true),
        };
        constexpr std::array healKey{Bind("Heal", "sKey", Text("$FusionHUD_OptHealKey", "Heal Key"), Text("$FusionHUD_OptHeal_sKey_Help", "The keyboard key; a gamepad always uses D-pad Right."), "72,0")};
        constexpr std::array healView{Toggle("Heal", "bPopup", Text("$FusionHUD_OptDPadPopup", "D-Pad Popup"), Text("$FusionHUD_OptHeal_bPopup_Help", "Using the heal key shows a D-pad with the pressed direction lit and how many of the item are left, as in Fallout 76."), true)};
        constexpr std::array healGroups{Group{Text("$FusionHUD_OptKey", "Key"), healKey}, Group{Text("$FusionHUD_OptView", "View"), healView}};

        constexpr std::array features{
            Feature{"health-status", "Status", Text("$FusionHUD_OptHealthStatusMeters", "Health & Status Meters"), Text("$FusionHUD_OptStatus_Summary", "Health, AP, needs and status meters, the compass and the quest tracker."), "hud", statusMaster, statusGroups},
            Feature{"contextual-hud", "ContextualHUD", Text("$FusionHUD_OptContextualHUD", "Contextual HUD"), Text("$FusionHUD_OptContextualHUD_Summary", "HUD visibility: elements fade out when not needed and back in when they matter."), "hud", contextualMaster, contextualGroups},
            Feature{"weapon-condition", "WeaponCondition", Text("$FusionHUD_OptWeaponCondition", "Weapon Condition"), Text("$FusionHUD_OptWeaponCondition_Summary", "The equipped weapon's condition, as a bar or the weapon's own picture."), "hud", weaponConditionMaster, weaponConditionGroups},
            Feature{"xp-bar", "Experience", Text("$FusionHUD_OptXPBar", "XP Bar"), Text("$FusionHUD_OptExperience_Summary", "XP gains and level-ups in the HUD's style."), "hud", experienceMaster, {}},

            Feature{"advanced-compass", "Compass", Text("$FusionHUD_OptAdvancedCompass", "Advanced Compass"), Text("$FusionHUD_OptCompass_Summary", "Distances, labels, height arrows, coloured dots and lootable corpses."), "compass", advancedCompassMaster, advancedCompassGroups},
            Feature{"world-markers", "WorldMarkers", Text("$FusionHUD_OptWorldMarkers", "World Markers"), Text("$FusionHUD_OptWorldMarkers_Summary", "Quest, location, companion and enemy markers in the world."), "compass", worldMarkers, {}},

            Feature{"crosshair", "Crosshair", Text("$FusionHUD_OptCrosshair", "Crosshair"), Text("$FusionHUD_OptCrosshair_Summary", "The style's crosshair, a dot-only mode and per-state overrides."), "combat", crosshairMaster, crosshairGroups},
            Feature{"damage-numbers", "DamageNumbers", Text("$FusionHUD_OptDamageNumbers", "Damage Numbers"), Text("$FusionHUD_OptDamageNumbers_Summary", "Floating numbers at your hits."), "combat", damageMaster, damageGroups},
            Feature{"floating-healthbars", "Healthbars", Text("$FusionHUD_OptFloatingHealthbars", "Floating Healthbars"), Text("$FusionHUD_OptHealthbars_Summary", "Health, name and level over enemies, allies or neutrals."), "combat", floatingHealthbars, healthbarGroups},
            Feature{"target-panel", "TargetPanel", Text("$FusionHUD_OptTargetDetailsPanel", "Target Details Panel"), Text("$FusionHUD_OptTargetPanel_Summary", "Health numbers and resistances under the target's bar."), "combat", targetPanelMaster, targetPanelGroups},
            Feature{"vats", "VATS", Text("$FusionHUD_OptVATS", "V.A.T.S."), Text("$FusionHUD_OptVATS_Summary", "Hit chances, body part health and queued shots in the HUD's style."), "combat", vatsMaster, {}},
            Feature{"scopes", "Scope", Text("$FusionHUD_OptScopes", "Scopes"), Text("$FusionHUD_OptScope_Summary", "Hold Breath hint, breath meter and zoom while scoped."), "combat", scopeMaster, {}},
            Feature{"heal-hotkey", "Heal", Text("$FusionHUD_OptHealHotkey", "Heal Hotkey"), Text("$FusionHUD_OptHeal_Summary", "One key uses your best healing item."), "combat", healMaster, healGroups},

            Feature{"quick-loot", "QuickLoot", Text("$FusionHUD_OptQuickLoot", "Quick Loot"), Text("$FusionHUD_OptQuickLoot_Summary", "The container quick-loot list and its stats card."), "looting", quickLootMaster, quickLootGroups},
            Feature{"area-loot", "AreaLoot", Text("$FusionHUD_OptAreaLoot", "Area Loot"), Text("$FusionHUD_OptAreaLoot_Summary", "Loot every nearby corpse from one: their rows, or stacked rows."), "looting", areaLootMaster, areaLootGroups},
            Feature{"corpse-highlight", "CorpseHighlight", Text("$FusionHUD_OptCorpseHighlight", "Corpse Highlight"), Text("$FusionHUD_OptCorpseHighlight_Summary", "Nearby corpses with loot glow in the HUD style's look."), "looting", corpseHighlightMaster, corpseHighlightGroups},
            Feature{"item-hover", "ItemHover", Text("$FusionHUD_OptItemHover", "Item Hover"), Text("$FusionHUD_OptItemHover_Summary", "Icons, components and a stats card on world pickups."), "looting", itemHoverMaster, itemHoverGroups},
            Feature{"transfer", "Transfer", Text("$FusionHUD_OptTransfer", "Transfer"), Text("$FusionHUD_OptTransfer_Summary", "Containers, companions and vendors in Fallout 76's two-panel window."), "looting", transferMaster, transferGroups},
            Feature{"item-lists", "ItemLists", Text("$FusionHUD_OptItemListEnhancements", "Item List Enhancements"), Text("$FusionHUD_OptItemLists_Summary", "Icons, columns, sorting and search in every item list."), "looting", itemListsMaster, itemListsGroups},
            Feature{"item-sorter", "ItemSorter", Text("$FusionHUD_OptFISItemSorter", "FIS Item Sorter"), Text("$FusionHUD_OptItemSorter_Summary", "FIS (FallUI Item Sorter) tags: clean names, category colours and lists grouped by category."), "looting", itemSorterMaster, itemSorterGroups},
            Feature{"icon-library", "IconLibrary", Text("$FusionHUD_OptIconLibrary", "Icon Library"), Text("$FusionHUD_OptIconLibrary_Summary", "One icon per FIS tag, as FallUI's Icon Library, drawn from Fusion HUD's own icons."), "looting", iconLibraryMaster, iconLibraryGroups},

            Feature{"pipboy-tabs", "PipboyTabs", Text("$FusionHUD_OptPipBoyTabs", "Pip-Boy Tabs"), Text("$FusionHUD_OptPipboyTabs_Summary", "Fallout 76's ITEM, DATA and STAT tabs. Restart to apply."), "pipboy", pipboyTabsMaster, pipboyTabsGroups},
            Feature{"pipboy-list", "PipboyList", Text("$FusionHUD_OptPipBoyList", "Pip-Boy List"), Text("$FusionHUD_OptPipboyList_Summary", "The Pip-Boy's item list with icons, columns, sorting and search."), "pipboy", pipboyListMaster, pipboyListGroups},
            Feature{"read-tracking", "ReadTracking", Text("$FusionHUD_OptReadTracking", "Read Tracking"), Text("$FusionHUD_OptReadTracking_Summary", "Read notes, holotapes and magazines dim in the Pip-Boy list; keys mark them read or pin them."), "pipboy", readTrackingMaster, readTrackingGroups},
            Feature{"inspect-card", "InspectCard", Text("$FusionHUD_OptInspectCard", "Inspect Card"), Text("$FusionHUD_OptInspectCard_Summary", "Fallout 76's item card when inspecting."), "pipboy", inspectCardMaster, {}},
            Feature{"inspect-rename", "InspectRename", Text("$FusionHUD_OptRenameInInspect", "Rename in Inspect"), Text("$FusionHUD_OptInspectRename_Summary", "Rename weapons and armor from the Pip-Boy."), "pipboy", inspectRenameMaster, {}},
            Feature{"quick-boy", "QuickBoy", Text("$FusionHUD_OptQuickBoy", "Quick-Boy"), Text("$FusionHUD_OptQuickBoy_Summary", "The Pip-Boy drawn flat in front of you, its size and colour."), "pipboy", quickBoyMaster, quickBoyGroups},

            Feature{"favorites", "Favorites", Text("$FusionHUD_OptWheelMenu", "Wheel Menu"), Text("$FusionHUD_OptFavorites_Summary", "The favorites menu: the style's own, or named favorites wheels."), "menus", favoritesMaster, favoritesGroups},
            Feature{"dialogue", "Dialogue", Text("$FusionHUD_OptDialogue", "Dialogue"), Text("$FusionHUD_OptDialogue_Summary", "Dialogue options as a wheel or a list."), "menus", dialogueMaster, dialogueGroups},
            Feature{"books", "Books", Text("$FusionHUD_OptBooksNotes", "Books & Notes"), Text("$FusionHUD_OptBooks_Summary", "Books and notes read in the HUD's style."), "menus", booksMaster, {}},
            Feature{"sleep-wait", "SleepWait", Text("$FusionHUD_OptSleepWait", "Sleep / Wait"), Text("$FusionHUD_OptSleepWait_Summary", "Hours, presets and a day dial."), "menus", sleepWaitMaster, sleepWaitGroups},
            Feature{"looks-menu", "LooksMenu", Text("$FusionHUD_OptLooksMenu", "Character Creation"), Text("$FusionHUD_OptLooksMenu_Summary", "Faces, hair, body and appearance presets."), "menus", looksMenuMaster, {}},
            Feature{"special-menu", "SpecialMenu", Text("$FusionHUD_OptSpecialMenu", "SPECIAL Menu"), Text("$FusionHUD_OptSpecialMenu_Summary", "Character creation's SPECIAL form: point bars and the points left."), "menus", specialMenuMaster, {}},
            Feature{"perk-chart", "PerkChart", Text("$FusionHUD_OptPerkChart", "Perk Chart"), Text("$FusionHUD_OptPerkChart_Summary", "The level-up perk chart in each style's own look."), "menus", perkChartMaster, {}},
            Feature{"lockpicking", "Lockpicking", Text("$FusionHUD_OptLockpicking", "Lockpicking"), Text("$FusionHUD_OptLockpicking_Summary", "Lock level, bobby pins and hints."), "menus", lockpickingMaster, {}},
            Feature{"terminals", "Terminals", Text("$FusionHUD_OptTerminals", "Terminals"), Text("$FusionHUD_OptTerminals_Summary", "Terminal pages, menus and the hacking game."), "menus", terminalMaster, terminalGroups},
            Feature{"workshop", "Workshop", Text("$FusionHUD_OptWorkshop", "Workshop"), Text("$FusionHUD_OptWorkshop_Summary", "Fallout 76's build menu with tiles, requirements and a 3D preview."), "menus", workshopMaster, workshopGroups},
            Feature{"workbench", "Workbench", Text("$FusionHUD_OptWorkbenchList", "Workbench List"), Text("$FusionHUD_OptWorkbench_Summary", "The workbench item list, and how the selected part is highlighted."), "menus", workbenchMaster, workbenchGroups},

            Feature{"main-menu", "MainMenu", Text("$FusionHUD_OptMainMenu", "Main Menu"), Text("$FusionHUD_OptMainMenu_Summary", "The title menu with its save list and settings pages."), "screens", mainMenuMaster, mainMenuGroups, mainMenuEngine},
            Feature{"pause-menu", "PauseMenu", Text("$FusionHUD_OptPauseMenu", "Pause Menu"), Text("$FusionHUD_OptPauseMenu_Summary", "The pause menu with its save / load list and settings pages."), "screens", pauseMenuMaster, pauseMenuGroups},
            Feature{"load-screen", "LoadScreen", Text("$FusionHUD_OptLoadScreen", "Load Screen"), Text("$FusionHUD_OptLoadScreen_Summary", "The loading tip, level and spinner."), "screens", loadScreenMaster, {}},
            Feature{"death-screen", "DeathScreen", Text("$FusionHUD_OptDeathScreen", "Death Screen"), Text("$FusionHUD_OptDeathScreen_Summary", "A death screen with the reload or respawn countdown."), "screens", deathScreenMaster, {}},
            Feature{"message-boxes", "MessageBoxes", Text("$FusionHUD_OptMessageBoxes", "Message Boxes"), Text("$FusionHUD_OptMessageBoxes_Summary", "Confirms and script message boxes."), "screens", messageBoxMaster, messageBoxGroups},

            Feature{"hud-messages", "Notifications", Text("$FusionHUD_OptHUDMessages", "HUD Messages"), Text("$FusionHUD_OptNotifications_Summary", "Item, quest and radio notices in the HUD's style; how rewards show."), "notifications", messagesMaster, messagesGroups},
            Feature{"location-name", "LocationName", Text("$FusionHUD_OptLocationName", "Location Name"), Text("$FusionHUD_OptLocationName_Summary", "The place name on entering a location."), "notifications", locationNameMaster, {}},
            Feature{"subtitles", "Subtitles", Text("$FusionHUD_OptSubtitles", "Subtitles"), Text("$FusionHUD_OptSubtitles_Summary", "Dialogue and general subtitles in the HUD's style."), "notifications", subtitlesMaster, {}},
        };

        bool Same(const Setting& row, std::string_view section, std::string_view key) {
            return row.kind != Kind::Link && row.section == section && row.key == key;
        }
    }

    std::span<const Category> Categories() { return categories; }
    std::span<const Setting> Globals() { return globals; }
    std::span<const Feature> Features() { return features; }
    std::span<const Override> HintsOnlyOverrides() { return hintsOnly; }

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
        return value == "off" ? Elements::Off : value == "hints" ? Elements::Hints : Elements::On;
    }

    std::vector<Override> OverridesFor(Elements mode) {
        std::vector<Override> out;
        if (mode == Elements::On) return out;
        out.assign(hintsOnly.begin(), hintsOnly.end());
        if (mode == Elements::Off)
            for (const auto& feature : features)
                for (const auto& row : feature.masters)
                    if (std::ranges::none_of(out, [&](const Override& o) { return o.section == row.section && o.key == row.key; }))
                        out.push_back({row.section, row.key, false});
        return out;
    }

    std::string DisplayLabel(const Setting& row, Elements mode) {
        std::string label = row.label.Shown();
        if (mode == Elements::On || row.kind == Kind::Link) return label;
        const auto who = mode == Elements::Off ? fusionhud::i18n::Text("$FusionHUD_OptFusionHUDOff", "Fusion HUD Off")
                                               : fusionhud::i18n::Text("$FusionHUD_OptHintsOnly", "Hints Only");
        const auto on = fusionhud::i18n::Text("$FusionHUD_OptOnLower", "on"), off = fusionhud::i18n::Text("$FusionHUD_OptOffLower", "off");
        for (const auto& o : OverridesFor(mode))
            if (o.section == row.section && o.key == row.key) label += std::format(" ({}: {})", o.value ? on : off, who);
        return label;
    }
}
