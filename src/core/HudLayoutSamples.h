#pragma once
#include "fusionhud/Hud.h"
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
        hud::FatigueWarning fatigue;
        hud::Flashlight flashlight;
        hud::PowerArmorWarning powerArmorWarning{.text = "No Power. Hold E to Exit."};
        hud::Tutorial tutorial;
        fusionhud::dialogue::View dialogue;  // its layout is set by the caller: the style's own wheel or list
        fusionhud::dialogue::HistoryView history{.shown = true, .toggleKey = "H"};
        std::vector<fusionui::fo4::Hint> hints;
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
        s.quests = {{.title = "The Path to Enlightenment", .main = true, .objectives = {{"Find the Order of Mysteries"}}},
                    {.title = "Signal Strength", .objectives = {{"Repair the signal repeater"}}}};
        // Starfield hangs the meter off the target's screen point; the other styles draw it in place.
        s.enemy = {.name = "RAIDER", .level = 12, .stars = 1, .legendary = true, .skull = true, .boss = true, .health = 0.64F, .trail = 0.72F,
                   .screenPosition = ImVec2{0.5F, 0.32F}};
        s.stealth = {"HIDDEN"};
        s.magicka = {.fill = 0.65F, .value = "130"};
        s.crit = {.fill = 0.64F, .banks = 2};
        s.encounter = {.name = "BOUNTY BOSS", .health = 0.44F};
        s.experience = {.level = 25, .gained = 125, .from = 0.55F, .to = 0.87F};
        s.hold = {.title = "Workbench", .action = "Hold to open Workbench menu", .key = "V", .progress = 0.45F,
                  .secondKey = "R", .secondAction = "Transfer"};
        s.activate = {.title = "Red Rocket Truck Stop", .action = "OPEN", .key = "E", .progress = -1};
        s.team = {{.name = "Grahm", .subtitle = "Lone Wanderer", .health = 0.8F, .level = 30, .status = hud::TeamMember::Status::Driving},
                  {.name = "Sofia", .health = 0.55F, .level = 27, .status = hud::TeamMember::Status::Attacking}};
        s.quickLoot = {.title = "Footlocker",
                       .rows = {{.text = "Stimpak", .count = 2, .favorite = true},
                                {.text = "Combat Rifle", .count = 1, .better = true, .stars = 3, .condition = 0.7F, .unique = true},
                                {.text = "Typewriter", .count = 1, .components = {{"Gear", 2}, {"Screw"}, {"Spring"}, {"Steel", 3}}, .tagged = true}},
                       .selected = 2,
                       .weight = "183/250",
                       .hints = {{"E", "TAKE"}, {"R", "TAKE ALL"}}};
        s.itemHover = {.icon = "item.junk", .name = "Desk Fan", .components = {{"Gear"}, {"Screw", 2, true}, {"Steel"}}, .key = "E", .action = "TAKE", .stars = 2, .unique = true};
        s.reward = {.kind = hud::RewardKind::QuestCompleted, .header = "QUEST COMPLETED", .title = "Reclamation Day"};
        s.currency = {.before = 1250, .change = 35};
        s.challenge = {.text = "Craft a weapon mod", .current = 2, .total = 3};
        s.messages = {.messages = {{.text = "Plasma Caster Pack Installed"}, {.text = "Radio signal lost.", .radio = true}},
                      .objectives = {{.text = "Go home"}, {.text = "Leave Vault 111", .completed = true}}};
        s.location = {.text = "Sanctuary Hills"};
        s.subtitle = {.speaker = "Codsworth", .text = "Welcome home, sir! It has been a while."};
        s.tutorial = {.text = "Hold E to pick up an object, then move it around with the mouse."};
        s.dialogue.speaker = "Trudy";
        s.dialogue.options = {{.id = 0, .slot = 0, .prompt = "Sure", .text = "Sure, I'll take a look at your water pump."},
                              {.id = 1, .slot = 1, .prompt = "Pay up", .text = "Nobody works for free. Make it 200 caps.", .difficulty = 3},
                              {.id = 2, .slot = 2, .prompt = "Maybe", .text = "I'll think about it."},
                              {.id = 3, .slot = 3, .prompt = "What happened?", .text = "What happened to the pump?"}};
        s.history.entries = {{.speaker = "Codsworth", .text = "Welcome home, sir! It has been a while."},
                             {.speaker = "Nate", .text = "Codsworth? Is that really you?", .player = true},
                             {.speaker = "Codsworth", .text = "Of course it's me, sir! Who else would keep the roses from the radroaches?"}};
        s.hints = {{FUSIONUI_PAD_A, "E", "Talk"}, {FUSIONUI_PAD_X, "R", "Transfer"}, {FUSIONUI_PAD_Y, "Q", "Inventory"}};
        return s;
    }
}
