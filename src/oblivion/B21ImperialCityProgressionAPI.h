#pragma once
// B21_ImperialCity Oblivion character progression, for UIs (Fusion HUD's level-up menu, Pip-Boy SKILLS / ATTRIBUTES
// tabs and the race / class / birthsign step of the imperialcity.oblivion alternate start). Copy this header in.
// Resolve B21IC_GetProgressionApi from B21_ImperialCity.dll at F4SE kGameDataReady or later; NULL means Imperial
// City is missing. Reads are safe from any thread; call the choose* functions on the main thread (F4SE task).
// Nothing here draws: Imperial City keeps the rules and the state, the UI asks and submits.
#include <stdint.h>

#define B21IC_PROGRESSION_API_VERSION 1u

#define B21IC_ATTRIBUTE_COUNT 8u /* Strength Intelligence Willpower Agility Speed Endurance Personality Luck */
#define B21IC_SKILL_COUNT 21u    /* Oblivion AV order 12..32: Armorer .. Speechcraft */
#define B21IC_MAJOR_SKILLS 7u
#define B21IC_ATTRIBUTE_PICKS 3u

enum { B21IC_SPEC_COMBAT = 0, B21IC_SPEC_MAGIC = 1, B21IC_SPEC_STEALTH = 2 };
enum { B21IC_NOVICE = 0, B21IC_APPRENTICE = 1, B21IC_JOURNEYMAN = 2, B21IC_EXPERT = 3, B21IC_MASTER = 4 };

typedef struct B21IC_Skill {
    uint32_t size;
    const char* name;        /* catalog display_name */
    const char* description;
    const char* masteryText; /* the current tier's mastery description, "" for Novice */
    float value;             /* current value, effects included */
    float base;
    float experience;        /* toward the next skill level */
    float threshold;         /* experience the next level needs; <= 0 at the cap */
    int32_t attribute;       /* governing attribute index */
    int32_t specialization;  /* B21IC_SPEC_* */
    int32_t major;           /* 1 for a class major skill */
    int32_t mastery;         /* B21IC_NOVICE .. B21IC_MASTER */
} B21IC_Skill;

typedef struct B21IC_Attribute {
    uint32_t size;
    const char* name;
    float value;        /* current, effects included */
    float base;
    int32_t increases;  /* governing-skill increases since the last level-up */
    int32_t bonus;      /* points it would gain if picked now (x1..x5) */
} B21IC_Attribute;

typedef struct B21IC_Class {
    uint32_t size;
    const char* name;
    const char* description;
    const char* icon;
    int32_t specialization;
    int32_t favored[2];
    int32_t majors[B21IC_MAJOR_SKILLS];
} B21IC_Class;

typedef struct B21IC_Choice { /* a race or a birthsign */
    uint32_t size;
    const char* name;
    const char* description;
    const char* icon;
} B21IC_Choice;

typedef struct B21IC_Character {
    uint32_t size;
    int32_t level;
    float majorIncreases;  /* major-skill increases toward the next level */
    float levelThreshold;  /* 10 (iLevelUpSkillCount); at or past it the level-up comes when the player sleeps */
    int32_t pendingLevelUps; /* level-ups whose attribute picks are still owed */
    float health, magicka, fatigue, encumbrance; /* current maxima as derived from the base attributes */
    const char* className;
    const char* race;
    const char* birthsign;
} B21IC_Character;

typedef struct B21IC_ProgressionApi {
    uint32_t size;
    uint32_t version;
    /* 1 when the current character plays by Oblivion rules (imperialcity.oblivion start and the catalog loaded). */
    int32_t (*active)(void);
    int32_t (*skill)(uint32_t slot, B21IC_Skill* out);
    int32_t (*attribute)(uint32_t index, B21IC_Attribute* out);
    int32_t (*character)(B21IC_Character* out);
    /* Increases on every level-up: a UI opens its level-up menu when it moves. */
    uint64_t (*levelUpSequence)(void);
    /* Raises B21IC_ATTRIBUTE_PICKS distinct attributes (fewer only when fewer are below 100) by their bonus for the
       oldest pending level-up. Returns 0 when invalid or nothing is pending. */
    int32_t (*chooseAttributes)(const int32_t* picks, uint32_t count);
    /* Character creation: playable classes, races and birthsigns from the converted plugin's catalog. Strings stay
       valid for the session. */
    uint32_t (*classCount)(void);
    int32_t (*classAt)(uint32_t index, B21IC_Class* out);
    uint32_t (*raceCount)(void);
    int32_t (*raceAt)(uint32_t index, B21IC_Choice* out);
    uint32_t (*birthsignCount)(void);
    int32_t (*birthsignAt)(uint32_t index, B21IC_Choice* out);
    /* 1 while the character still has to pick race, class and birthsign (the alternate start's character step). */
    int32_t (*characterPending)(void);
    /* classIndex < classCount picks a catalog class; otherwise `custom` (name, specialization, favored, majors) is the
       class. sex: 0 male, 1 female (race attributes). Returns 0 when anything is invalid. */
    int32_t (*chooseCharacter)(uint32_t raceIndex, uint32_t sex, uint32_t classIndex, const B21IC_Class* custom, uint32_t birthsignIndex);
} B21IC_ProgressionApi;

typedef const B21IC_ProgressionApi* (*B21IC_GetProgressionApi_t)(void);
