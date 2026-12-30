#pragma once
// B21_LegendsOfTheWasteland FNV/FO3 skills, perks and traits, for UIs (Fusion HUD's level-up menu, Pip-Boy SKILLS /
// PERKS / TRAITS tabs and the tag-skill / trait step of the alternate start). Copy this header in. Resolve
// B21LOTW_GetSkillsApi from B21_LegendsOfTheWasteland.dll at F4SE kGameDataReady or later; NULL means Legends is
// missing. Every call is main/UI-thread safe (Legends guards its state); the choose* calls apply on the next frame.
// Nothing here draws: Legends keeps the rules and the state, the UI asks and submits.
#include <stdint.h>

#define B21LOTW_SKILLS_API_VERSION 5u

/* The ruleset the current character plays by: picked from the alternate start (legends.fnv / legends.fo3). NONE
   means the skill system is off for this character (vanilla start, [Features] bSkills = false, or FusionFramework
   [PerkSystem] legends = "fo4", where Legends derives the skills from FO4 stats and shows nothing). */
enum { B21LOTW_RULESET_NONE = 0, B21LOTW_RULESET_FNV = 1, B21LOTW_RULESET_FO3 = 2 };

#define B21LOTW_SKILL_COUNT 14u /* slots 0 Barter .. 13 Unarmed, the FNV/FO3 actor-value order */

typedef struct B21LOTW_Skill {
    uint32_t size;
    const char* name;        /* display name (the converted AVIF's FULL): Barter, Guns / Small Guns, ... */
    const char* description; /* AVIF DESC */
    float value;             /* current value, effects included (what skill checks read) */
    float base;              /* base value: SPECIAL formula + tag + allocated points (+ books and ModPCSkill) */
    int32_t tagged;          /* 1 for a tag skill */
    int32_t used;            /* 0 for the slot the ruleset lacks (FNV Big Guns, FO3 Survival): hide it */
} B21LOTW_Skill;

typedef struct B21LOTW_Perk {
    uint32_t size;
    uint32_t formID;
    const char* name;
    const char* description;
    int32_t rank;      /* ranks the player has (0 = not taken) */
    int32_t maxRank;
    int32_t level;     /* required character level */
    int32_t trait;     /* 1 for an FNV trait (chosen at character creation, not at level-up) */
    int32_t eligible;  /* 1 when it can be taken now: level, rank and its requirement conditions pass */
    /* Version 4: present when out->size covers it. The PERK's icon (ICON) under Textures\, as the converted plugin
       names it (fnv\Interface\Icons\PipboyImages\Perks\Perk_Educated.dds); "" when the record has none. The UI
       loads it from the converted archives. Set `size` to sizeof(B21LOTW_Perk) before the call: Legends fills only
       the fields that size covers, so a caller built on an older header keeps its smaller struct. */
    const char* icon;
} B21LOTW_Perk;

typedef struct B21LOTW_SkillsApi {
    uint32_t size;
    uint32_t version;
    int32_t (*ruleset)(void);
    /* Returns 0 for slot >= B21LOTW_SKILL_COUNT. */
    int32_t (*skill)(uint32_t slot, B21LOTW_Skill* out);
    int32_t (*maxSkill)(void);              /* 100 */
    int32_t (*unspentSkillPoints)(void);
    int32_t (*unspentPerks)(void);
    /* Increases on every level-up that granted points or a perk: a UI opens its level-up menu when it moves. */
    uint64_t (*levelUpSequence)(void);
    /* Spends points: points[slot] added to each skill (a tag skill gains iSkillPointsTagSkillMult per point),
       clamped to maxSkill. Returns 0 (nothing spent) when the total exceeds unspentSkillPoints. */
    int32_t (*allocate)(const int32_t points[B21LOTW_SKILL_COUNT]);
    /* The converted plugin's playable perks and traits, in plugin order. Strings stay valid for the session. */
    uint32_t (*perkCount)(void);
    int32_t (*perk)(uint32_t index, B21LOTW_Perk* out);
    /* Takes the next rank of an eligible non-trait perk and spends one perk. Returns 0 when it is not allowed. */
    int32_t (*choosePerk)(uint32_t formID);
    /* 1 while the character still has to pick tag skills (and FNV traits): the alternate start's character step. */
    int32_t (*characterPending)(void);
    int32_t (*tagSkillCount)(void);         /* 3 */
    int32_t (*maxTraits)(void);             /* 2 in FNV, 0 in FO3 */
    /* Exactly tagSkillCount() distinct used slots; up to maxTraits() trait FormIDs. Returns 0 when invalid. */
    int32_t (*chooseCharacter)(const int32_t* tagSlots, uint32_t tagCount, const uint32_t* traitIDs, uint32_t traitCount);
    /* Version 2 (check size/version before reading). Adds `points` unspent skill points, kept in the co-save like
       level-up points. Returns 0 for points <= 0 or when the ruleset is NONE. Does not move levelUpSequence. */
    int32_t (*grantSkillPoints)(int32_t points);
    /* Version 3. 1 while the character plays with FNV/FO3 perks only (FusionFramework [PerkSystem] legends = "own"): its Fallout 4 perks
       and perk points are set aside, and the UI opens its Skills & Perks menu where Fallout 4's perk chart
       (LevelUpMenu) would open. */
    int32_t (*legacyPerksOnly)(void);
    /* Version 5. The number Survival counts for a converted food or drink where Fallout 4 counts an item's price; -1 for
       any other item. The item's keywords say what it counts for. */
    int32_t (*survivalFoodValue)(uint32_t formID);
} B21LOTW_SkillsApi;

typedef const B21LOTW_SkillsApi* (*B21LOTW_GetSkillsApi_t)(void);
