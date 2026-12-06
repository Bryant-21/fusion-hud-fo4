#pragma once
// B21_LegendsOfTheWasteland FNV minigames (Caravan, blackjack, roulette, slots) for a UI (Fusion HUD's card table).
// Copy this header in. Resolve B21LOTW_GetMinigamesApi from B21_LegendsOfTheWasteland.dll at kGameDataReady or later;
// NULL means Legends is missing. Every call is thread safe (Legends guards its state; money moves on the game thread).
// Nothing here draws: Legends keeps the rules, the decks and the bankroll, the UI reads a snapshot and sends actions.
#include <stdint.h>

#define B21LOTW_MINIGAMES_API_VERSION 1u

enum { B21LOTW_MG_NONE = 0, B21LOTW_MG_CARAVAN = 1, B21LOTW_MG_BLACKJACK = 2, B21LOTW_MG_ROULETTE = 3, B21LOTW_MG_SLOTS = 4 };

/* act() actions. a..d as noted; every other argument is ignored. */
enum {
    B21LOTW_MG_ACT_BET = 1,     /* a = the bet: casino chips per round, the Caravan wager in caps */
    B21LOTW_MG_ACT_DEAL = 2,    /* blackjack: deal a round; Caravan: start the game with the wager */
    B21LOTW_MG_ACT_HIT = 3,
    B21LOTW_MG_ACT_STAND = 4,
    B21LOTW_MG_ACT_DOUBLE = 5,
    B21LOTW_MG_ACT_SPLIT = 6,
    B21LOTW_MG_ACT_PLACE = 7,   /* roulette: a = kind (0 straight, 1 red, 2 black, 3 odd, 4 even, 5 1-18, 6 19-36, 7 dozen,
                                   8 column), b = number (straight 0..36, 37 = 00; dozen / column 1..3), the current bet */
    B21LOTW_MG_ACT_CLEAR = 8,   /* roulette: take back the placed bets */
    B21LOTW_MG_ACT_SPIN = 9,    /* roulette and slots */
    B21LOTW_MG_ACT_MOVE = 10,   /* Caravan: a = 0 play / 1 discard / 2 disband, b = hand index, c = caravan 0..5
                                   (0-2 the player's, 3-5 the opponent's), d = the number card a face card goes on */
    B21LOTW_MG_ACT_DECK = 11    /* Caravan deck builder: a = collection index, b = 1 in the deck / 0 out */
};

typedef struct B21LOTW_MinigamesApi {
    uint32_t size;
    uint32_t version;
    /* Changes whenever the session does: opened, closed, a move, the opponent's move. */
    uint64_t (*sequence)(void);
    /* The open game, B21LOTW_MG_NONE when none. */
    int32_t (*game)(void);
    /* The session as UTF-8 JSON, NUL-terminated, into buffer; returns the length it needs (with the NUL). Fields:
       docs/minigames.md. Reading it also lets the opponent take its due Caravan move. */
    uint32_t (*snapshot)(char* buffer, uint32_t size);
    /* Returns 0 when the action is not allowed now. */
    int32_t (*act)(int32_t action, int32_t a, int32_t b, int32_t c, int32_t d);
    /* Leaves the table; an unfinished Caravan game is forfeit (the wager is lost), a blackjack hand is lost. */
    void (*close)(void);
} B21LOTW_MinigamesApi;

typedef const B21LOTW_MinigamesApi* (*B21LOTW_GetMinigamesApi_t)(void);
