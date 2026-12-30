#pragma once
#include "fusionhud/Hud.h"
#include "hud/UiText.h"
#include "fusionhud/HudExtras.h"
#include "fusionui/fo4/Style.h"
#include "styles/common/Dialogue.h"

#include <vector>

namespace fusionhud::layoutsamples {
    namespace hud = fusionui::screens::hud;

    struct Samples {
        hud::Health health;
        hud::Right right;
        hud::FusionCore fusionCore{.charge = 0.62F, .cores = 3};
        hud::Compass compass;
        std::vector<hud::Quest> quests;
        hud::Enemy enemy;
        hud::Stealth stealth;
        hud::Magicka magicka;
        hud::Crit crit;
        hud::Encounter encounter;
        hud::Experience experience;
        hud::Hold hold, activate;
        hud::Crosshair crosshair;
        std::vector<hud::TeamMember> team;
        hud::QuickLoot quickLoot;
        hud::ItemHover itemHover;
        hud::Reward reward;  // its age is set by the caller, which knows the style's banner length
        hud::CurrencyUpdate currency;
        hud::ChallengeProgress challenge;
        hud::Messages messages;
        hud::LocationName location;
        hud::Subtitle subtitle;
        hud::Revive revive;
        hud::PromptPanel modePrompts{  // the longest row a provider sends: a larger size that cuts it off shows here
            .title = "Horse",
            .prompts = {{"E (hold)", "Dismount"}, {"L Shift", "Gallop"}, {"Space", "Jump"}, {"V", "View"}, {"R", "Draw, hold to sheathe"}, {"Mouse1", "Attack"}}};
        hud::FatigueWarning fatigue;
        hud::Flashlight flashlight;
        hud::PowerArmorWarning powerArmorWarning{.text = fusionhud::i18n::Text("$FusionHUD_PreviewPower", "No Power. Hold E to Exit.")};
        hud::Tutorial tutorial;
        fusionhud::dialogue::View dialogue;  // its layout is set by the caller: the style's own wheel or list
        fusionhud::dialogue::HistoryView history{.shown = true, .toggleKey = "H"};
    };

    inline Samples Make() {
        Samples s;
        s.health = {.hp = 0.81F, .rads = 0.12F, .value = "81", .radsGained = 12, .radiation = true};
        s.right.ap = 0.9F;
        s.right.hunger = 0.6F;
        s.right.thirst = 0.45F;
        s.right.sleep = 2;
        s.right.hygiene = 0.7F;
        s.right.readouts = {{"hud.temperature", "97.4\xC2\xB0" "F"}, {"hud.temperature.ambient", "28\xC2\xB0" "F"}, {"hud.wind", "12 mph"}};
        s.right.condition = 0.8F;
        s.right.conditionThreshold = 0.75F;
        s.right.ammo = {{24, 180}};
        s.right.explosives = 6;
        s.right.effects = {{"effect.chems"}, {"effect.drinkgeneric"}, {"effect.disease", true}};
        s.compass = {.heading = 207.0F,
                     .markers = {{.position = -0.3F, .icon = "compass.location", .isLocation = true},
                                 {.position = 0.35F, .icon = "compass.quest", .label = "120"},
                                 {.position = 0.1F, .icon = "compass.enemy", .hostile = true}}};
        s.quests = {{.title = fusionhud::i18n::Text("$FusionHUD_PreviewPath", "The Path to Enlightenment"), .main = true, .objectives = {{fusionhud::i18n::Text("$FusionHUD_PreviewOrder", "Find the Order of Mysteries")}}},
                    {.title = fusionhud::i18n::Text("$FusionHUD_PreviewSignal", "Signal Strength"), .objectives = {{fusionhud::i18n::Text("$FusionHUD_PreviewRepair", "Repair the signal repeater")}}}};
        // Starfield hangs the meter off the target's screen point; the other styles draw it in place.
        s.enemy = {.name = fusionhud::i18n::Text("$FusionHUD_PreviewRaider", "RAIDER"), .level = 12, .stars = 1, .legendary = true, .skull = true, .boss = true, .health = 0.64F, .trail = 0.72F,
                   .screenPosition = ImVec2{0.5F, 0.32F}};
        s.stealth = {fusionhud::i18n::Text("$FusionHUD_PreviewHidden", "HIDDEN")};
        s.magicka = {.fill = 0.65F, .value = "130"};
        s.crit = {.fill = 0.64F, .banks = 2};
        s.encounter = {.name = fusionhud::i18n::Text("$FusionHUD_PreviewBoss", "BOUNTY BOSS"), .health = 0.44F};
        s.experience = {.level = 25, .gained = 125, .from = 0.55F, .to = 0.87F};
        s.hold = {.title = fusionhud::i18n::Text("$FusionHUD_PreviewBench", "Workbench"), .action = fusionhud::i18n::Text("$FusionHUD_PreviewHold", "Hold to open Workbench menu"), .key = "V", .progress = 0.45F,
                  .secondKey = "R", .secondAction = fusionhud::i18n::Text("$FusionHUD_PreviewTransfer", "Transfer")};
        s.activate = {.title = fusionhud::i18n::Text("$FusionHUD_PreviewRocket", "Red Rocket Truck Stop"), .action = fusionhud::i18n::Text("$FusionHUD_PreviewOpen", "OPEN"), .key = "E", .progress = -1};
        s.team = {{.name = fusionhud::i18n::Text("$FusionHUD_PreviewGrahm", "Grahm"), .subtitle = fusionhud::i18n::Text("$FusionHUD_PreviewWanderer", "Lone Wanderer"), .health = 0.8F, .level = 30, .status = hud::TeamMember::Status::Driving},
                  {.name = fusionhud::i18n::Text("$FusionHUD_PreviewSofia", "Sofia"), .health = 0.55F, .level = 27, .status = hud::TeamMember::Status::Attacking}};
        s.quickLoot = {.title = fusionhud::i18n::Text("$FusionHUD_PreviewLocker", "Footlocker"),
                       .rows = {{.text = fusionhud::i18n::Text("$FusionHUD_PreviewStim", "Stimpak"), .count = 2, .favorite = true},
                                {.text = fusionhud::i18n::Text("$FusionHUD_PreviewRifle", "Combat Rifle"), .count = 1, .better = true, .stars = 3, .condition = 0.7F, .unique = true},
                                {.text = fusionhud::i18n::Text("$FusionHUD_PreviewTypewriter", "Typewriter"), .count = 1, .components = {{fusionhud::i18n::Text("$FusionHUD_PreviewGear", "Gear"), 2}, {fusionhud::i18n::Text("$FusionHUD_PreviewScrew", "Screw")}, {fusionhud::i18n::Text("$FusionHUD_PreviewSpring", "Spring")}, {fusionhud::i18n::Text("$FusionHUD_PreviewSteel", "Steel"), 3}}, .tagged = true}},
                       .selected = 2,
                       .weight = "183/250",
                       .hints = {{"E", fusionhud::i18n::Text("$FusionHUD_PreviewTake", "TAKE")}, {"R", fusionhud::i18n::Text("$FusionHUD_PreviewTakeAll", "TAKE ALL")}}};
        s.itemHover = {.icon = "item.junk", .name = fusionhud::i18n::Text("$FusionHUD_PreviewFan", "Desk Fan"), .components = {{fusionhud::i18n::Text("$FusionHUD_PreviewGear", "Gear")}, {fusionhud::i18n::Text("$FusionHUD_PreviewScrew", "Screw"), 2, true}, {fusionhud::i18n::Text("$FusionHUD_PreviewSteel", "Steel")}}, .key = "E", .action = fusionhud::i18n::Text("$FusionHUD_PreviewTake", "TAKE"), .stars = 2, .unique = true};
        s.reward = {.kind = hud::RewardKind::QuestCompleted, .header = fusionhud::i18n::Text("$FusionHUD_PreviewCompleted", "QUEST COMPLETED"), .title = fusionhud::i18n::Text("$FusionHUD_PreviewDay", "Reclamation Day")};
        s.currency = {.before = 1250, .change = 35};
        s.challenge = {.text = fusionhud::i18n::Text("$FusionHUD_PreviewCraft", "Craft a weapon mod"), .current = 2, .total = 3};
        s.messages = {.messages = {{.text = fusionhud::i18n::Text("$FusionHUD_PreviewInstalled", "Plasma Caster Pack Installed")}, {.text = fusionhud::i18n::Text("$FusionHUD_PreviewLost", "Radio signal lost."), .radio = true}},
                      .objectives = {{.text = fusionhud::i18n::Text("$FusionHUD_PreviewHome", "Go home")}, {.text = fusionhud::i18n::Text("$FusionHUD_PreviewVault", "Leave Vault 111"), .completed = true}}};
        s.location = {.text = fusionhud::i18n::Text("$FusionHUD_PreviewSanctuary", "Sanctuary Hills")};
        s.subtitle = {.speaker = fusionhud::i18n::Text("$FusionHUD_PreviewCodsworth", "Codsworth"), .text = fusionhud::i18n::Text("$FusionHUD_PreviewWelcome", "Welcome home, sir! It has been a while.")};
        s.tutorial = {.text = fusionhud::i18n::Text("$FusionHUD_PreviewTutorial", "Hold E to pick up an object, then move it around with the mouse.")};
        s.dialogue.speaker = fusionhud::i18n::Text("$FusionHUD_PreviewTrudy", "Trudy");
        s.dialogue.options = {{.id = 0, .slot = 0, .prompt = fusionhud::i18n::Text("$FusionHUD_PreviewSure", "Sure"), .text = fusionhud::i18n::Text("$FusionHUD_PreviewPump", "Sure, I'll take a look at your water pump.")},
                              {.id = 1, .slot = 1, .prompt = fusionhud::i18n::Text("$FusionHUD_PreviewPay", "Pay up"), .text = fusionhud::i18n::Text("$FusionHUD_PreviewCaps", "Nobody works for free. Make it 200 caps."), .difficulty = 3},
                              {.id = 2, .slot = 2, .prompt = fusionhud::i18n::Text("$FusionHUD_PreviewMaybe", "Maybe"), .text = fusionhud::i18n::Text("$FusionHUD_PreviewThink", "I'll think about it.")},
                              {.id = 3, .slot = 3, .prompt = fusionhud::i18n::Text("$FusionHUD_PreviewWhat", "What happened?"), .text = fusionhud::i18n::Text("$FusionHUD_PreviewHappened", "What happened to the pump?")}};
        s.history.entries = {{.speaker = fusionhud::i18n::Text("$FusionHUD_PreviewCodsworth", "Codsworth"), .text = fusionhud::i18n::Text("$FusionHUD_PreviewWelcome", "Welcome home, sir! It has been a while.")},
                             {.speaker = fusionhud::i18n::Text("$FusionHUD_PreviewNate", "Nate"), .text = fusionhud::i18n::Text("$FusionHUD_PreviewReally", "Codsworth? Is that really you?"), .player = true},
                             {.speaker = fusionhud::i18n::Text("$FusionHUD_PreviewCodsworth", "Codsworth"), .text = fusionhud::i18n::Text("$FusionHUD_PreviewRoses", "Of course it's me, sir! Who else would keep the roses from the radroaches?")}};
        return s;
    }
}
