#pragma once
// B21_KarmaReputation's published API: copy this header into the consumer. Resolve it at F4SE kPostLoad or later,
// never during F4SEPlugin_Load:
//   GetProcAddress(GetModuleHandleW(L"B21_KarmaReputation.dll"), "B21KarmaReputation_GetAPI")
// Factions fill at the mod's kGameDataReady (catalogs) and whenever a mod registers one, so count() can grow.
// Versioning: `size` is the DLL's sizeof(B21KarmaReputationAPI). Functions are only appended, so a consumer checks
// B21KR_HAS(api, function) before calling anything newer than the DLL it may run with. The structs it fills carry
// their own `size`: set it to your sizeof before the call; the DLL fills only what both sides know.
// Threads: any. Strings stay valid for the session.
#include <stddef.h>
#include <stdint.h>

enum { B21KR_MODEL_TIERS = 0, B21KR_MODEL_FAME_INFAMY = 1 };
enum { B21KR_CHANGE_REPUTATION = 0, B21KR_CHANGE_KARMA = 1 };

typedef struct B21KR_Faction {
    uint32_t size;
    const char* key;    /* "Plugin.esm/id", e.g. "Fallout4.esm/minutemen", "FalloutNV.esm/repnvncr" */
    const char* name;   /* display name */
    const char* group;  /* UI group: "Fallout 4", "Far Harbor", "Fallout: New Vegas", ... */
    const char* icon;   /* catalog icon name, may be "" */
    int32_t model;      /* B21KR_MODEL_* */
    int32_t hidden;     /* nonzero: a hidden faction that has not left its start value; UIs skip it */
    const char* title;  /* tier label (tiers) or FNV title (fame/infamy) */
    /* tiers */
    float value, min, max;
    int32_t tierIndex, tierCount;
    /* fame/infamy */
    float fame, infamy, maximum;
    int32_t fameLevel, infamyLevel; /* 0..3: none, Accepted/Shunned, Liked/Hated, Idolized/Vilified */
    /* tiers, appended: the way from the current tier to the next (0..1, 1 at the last tier) and the points
       still missing (0 at the last tier) */
    float tierProgress, tierRemaining;
} B21KR_Faction;

/* One change the player's standing went through. */
typedef struct B21KR_Change {
    uint32_t size;
    uint64_t sequence; /* increases by one per change */
    int32_t kind;      /* B21KR_CHANGE_* */
    uint32_t index;    /* faction index (REPUTATION) */
    int32_t fame;      /* fame/infamy: 1 fame, 0 infamy */
    float before, after;
    const char* title; /* the rank after the change (REPUTATION) or the alignment (KARMA) */
    int32_t rankChanged;
    /* tiers, appended: the tier and its progress (0..1) before and after */
    int32_t tierBefore, tierAfter;
    float progressBefore, progressAfter;
} B21KR_Change;

typedef struct B21KarmaReputationAPI {
    uint32_t size;
    uint32_t (*count)(void);
    /* 0 for an index past count(). */
    int32_t (*get)(uint32_t index, B21KR_Faction* out);
    /* The faction's index, or -1. */
    int32_t (*find)(const char* key);
    /* Tier `tier` of a tiers faction: its label and threshold. 0 when out of range. */
    int32_t (*getTier)(uint32_t index, uint32_t tier, const char** label, float* at);
    /* Global karma (-1000..1000). 0 before the data is ready. */
    int32_t (*karma)(float* out);
    const char* (*alignment)(float karma);
    /* The oldest kept change with sequence > after; 0 when there is none. Keeps the last 64. */
    int32_t (*nextChange)(uint64_t after, B21KR_Change* out);
    /* Tiers: adds `amount`. Fame/infamy: positive adds fame, negative infamy. 0 for an unknown key. */
    int32_t (*add)(const char* key, float amount);
    void (*addKarma)(float amount);
    /* Registers a tiers faction (storage = an ActorValueInfo* on the player, or NULL for the co-save). Thresholds
       ascending; tierCount 0 uses the standard ladder. 0 when the key is taken or malformed. */
    int32_t (*registerTiers)(const char* key, const char* name, const char* group, void* actorValue, float min, float max,
        const float* tierAt, const char* const* tierLabels, uint32_t tierCount);
    /* Appended. The catalog's `display` object as JSON text ("" when none); NULL past count(). */
    const char* (*getDisplay)(uint32_t index);
    /* Where `value` would sit on a tiers faction's ladder; 0 for a fame/infamy faction or a bad index. */
    int32_t (*tierAt)(uint32_t index, float value, int32_t* tier, float* progress, float* remaining);
    /* The newest change's sequence (0 before any): a UI that starts or reloads reads it to skip older changes. */
    uint64_t (*lastChange)(void);
    /* Appended. The player's karma title for their karma and level (FNV "Samaritan", ...); "" before the
       data is ready. */
    const char* (*karmaTitle)(void);
} B21KarmaReputationAPI;

#define B21KR_HAS(api, function) \
    ((api) && (api)->size >= offsetof(B21KarmaReputationAPI, function) + sizeof((api)->function) && (api)->function)

typedef const B21KarmaReputationAPI* (*B21KarmaReputation_GetAPI_t)(void);

/* Exported B21KarmaReputation_Version(): (major << 20) | (minor << 10) | patch, for fusionframework::require. */
#define B21KR_VERSION ((1u << 20) | (0u << 10) | 0u)
