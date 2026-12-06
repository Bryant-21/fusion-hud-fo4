#pragma once
// B21_NorthernFables Skyrim character progression, for UIs (Fusion HUD's skills list, perk constellations,
// level-up menu and skill-up notifications). Copy this header in. Resolve B21NF_GetProgressionApi from
// B21_NorthernFables.dll at F4SE kGameDataReady or later; NULL means Northern Fables is missing. Every call is
// main/UI-thread safe; the choose* calls apply on the next frame (main thread). Nothing here draws.
#include <stdint.h>

#define B21NF_PROGRESSION_API_VERSION 2u

typedef struct B21NF_Skill {
    uint32_t size;
    const char* name;        /* source AVIF FULL: One-handed, Archery, ... */
    const char* description; /* source AVIF DESC */
    float value;             /* current value, effects included */
    float base;              /* skill level */
    float experience;        /* towards the next level */
    float threshold;         /* experience needed for the next level; 0 at the cap */
    int32_t legendary;       /* times made legendary */
    int32_t canMakeLegendary;
    uint32_t nodeCount;      /* perk tree nodes, node 0 is the root (no perk) */
} B21NF_Skill;

typedef struct B21NF_PerkNode {
    uint32_t size;
    uint32_t formID;         /* first perk of the node's rank chain; 0 for the root */
    const char* name;        /* name of the next rank to take (or of the last rank when all are taken) */
    const char* description; /* same rank's description */
    float x, y;              /* source layout: grid X + horizontal offset, grid Y + vertical offset (AVIF XNAM/HNAM, YNAM/VNAM) */
    uint32_t childCount;
    const uint32_t* children; /* node indices this node connects to (AVIF CNAM); valid for the session */
    int32_t rank;            /* ranks taken */
    int32_t maxRank;         /* ranks in the chain */
    float requiredSkill;     /* skill level the next rank needs (from its conditions); 0 when none */
    int32_t eligible;        /* 1 when the next rank can be taken now with a perk point */
} B21NF_PerkNode;

typedef struct B21NF_Character {
    uint32_t size;
    int32_t level;
    float experience;        /* towards the next level */
    float threshold;
    int32_t perkPoints;
    int32_t pendingLevelUps; /* attribute choices waiting */
} B21NF_Character;

enum { B21NF_ATTRIBUTE_HEALTH = 0, B21NF_ATTRIBUTE_MAGICKA = 1, B21NF_ATTRIBUTE_STAMINA = 2 };

typedef struct B21NF_ProgressionApi {
    uint32_t size;
    uint32_t version;
    /* 1 when the current character plays by the Skyrim rules (the northernfables.skyrim start). */
    int32_t (*active)(void);
    uint32_t (*skillCount)(void); /* 18, Skyrim order: One-handed .. Enchanting */
    int32_t (*skill)(uint32_t skill, B21NF_Skill* out);
    int32_t (*perkNode)(uint32_t skill, uint32_t node, B21NF_PerkNode* out);
    int32_t (*character)(B21NF_Character* out);
    /* Takes the next rank of an eligible node's chain and spends one perk point. 0 when not allowed. */
    int32_t (*choosePerk)(uint32_t skill, uint32_t node);
    /* Resolves one pending level-up: +10 to the attribute (Stamina also +5 carry weight). 0 when none pending. */
    int32_t (*chooseAttribute)(int32_t attribute);
    /* Skill at 100: resets it to 15 and refunds its tree's perks as points. 0 when not allowed. */
    int32_t (*makeLegendary)(uint32_t skill);
    /* Increases by one per character level-up: a UI opens its level-up menu when it moves. */
    uint64_t (*levelUpSequence)(void);
    /* Increases by one per skill level-up; skillIncrease(seq) gives the skill and its new level while seq is among
       the last 16. */
    uint64_t (*skillIncreaseSequence)(void);
    int32_t (*skillIncrease)(uint64_t sequence, uint32_t* skill, float* newLevel);
    /* Version 2. 1 while Skyrim progression owns Fallout 4's perk chart (FusionFramework [PerkSystem] skyrim = "own"):
       the UI opens its skills menu where LevelUpMenu would open. */
    int32_t (*ownsPerkChart)(void);
} B21NF_ProgressionApi;

typedef const B21NF_ProgressionApi* (*B21NF_GetProgressionApi_t)(void);
