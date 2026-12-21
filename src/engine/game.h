/* Public API of the Constantinople rules engine.
 *
 * The engine is driven by decisions.  game_new() sets up a game and runs the
 * rules until the first decision; the decision is described by the prompt
 * (game_prompt_*): a seat, a question and a list of legal options.
 * game_choose() takes the index of one of them and runs the rules on, until
 * the next decision or the end of the game.  Prompts with a single option
 * are never asked.
 *
 * Every decision is recorded (game_decisions()): together with the seed
 * they are the whole game, and game_replay() plays them again.  Within a
 * turn, game_undo() takes back the last choice, as long as nothing hidden
 * came to light since. */
#pragma once

#include <glib.h>

G_BEGIN_DECLS

#define GAME_MIN_PLAYERS 2
#define GAME_MAX_PLAYERS 5

typedef struct Game Game;

typedef struct {
  /* Optional setup rules, each on its own. */
  gboolean fountain_center; /* the Fountain is not on the border */
  gboolean gambling_apart;  /* the Tea House and Black Market are not within
                             * one move (1-2 steps or a straight line) */
  /* Optional rule: each player's first placed assistant is shared. */
  gboolean shared_assistant;
} GameOptions;

/* One decision: who made it and which option (index) they chose. */
typedef struct {
  int seat;
  int option;
} GameDecision;

/* Sets up a game and runs it to the first decision. */
Game *game_new(int nplayers, const char *const *names,
               const GameOptions *options, guint32 seed);
void game_free(Game *game);
guint32 game_seed(Game *game);

/* Answers the prompt with option i and runs the game to the next decision.
 * FALSE (and nothing happens) when there is no prompt or i is out of range. */
gboolean game_choose(Game *game, int i);
/* Can the seat being asked take back its last choice?  Only during its own
 * turn, and only while nothing new has come to light since that choice:
 * no dice, no cards drawn, no market sequence, no other player's decision. */
gboolean game_can_undo(Game *game);
/* Takes back the last choice: the prompt it was made at is asked again. */
gboolean game_undo(Game *game);

/* Every decision so far, in order (undone ones are gone). */
const GameDecision *game_decisions(Game *game, int *n);
/* Plays a game again from its setup and decisions; NULL if they do not fit. */
Game *game_replay(int nplayers, const char *const *names,
                  const GameOptions *options, guint32 seed,
                  const GameDecision *decisions, int n);

/* For callers that answer prompts in a loop: game_run() asks choose() at
 * every decision until the game is over, then calls finished(). */
#define GAME_CHOICE_UNDO (-2)
typedef struct {
  /* Returns an index in [0, game_prompt_n()), or GAME_CHOICE_UNDO when
   * game_can_undo() says so. */
  int (*choose)(Game *game, int seat, gpointer data);
  void (*finished)(Game *game, gpointer data); /* optional */
} GameIO;
void game_run(Game *game, const GameIO *io, gpointer data);

/* The decision waiting to be made.  The seat is -1 when the game is over. */
int game_prompt_id(Game *game);
int game_prompt_seat(Game *game);
const char *game_prompt_text(Game *game);
int game_prompt_n(Game *game);
const char *game_prompt_kind(Game *game, int i);
const char *game_prompt_label(Game *game, int i);
int game_prompt_value(Game *game, int i);

/* The whole game log, one line per event, oldest first (the state JSON
 * only carries the latest lines). */
const char *const *game_log(Game *game, int *n);

/* JSON snapshots.  seat is the viewer (-1: spectator, hides all hands). */
char *game_state_json(Game *game, int seat);
char *game_prompt_json(Game *game);

int game_nplayers(Game *game);
int game_turn_number(Game *game);
gboolean game_is_over(Game *game);
/* Bitmask of winning seats (valid when the game is over). */
guint game_winners(Game *game);
int game_rubies(Game *game, int seat);

/* What happened in one turn, for statistics.  Recorded for real games only
 * (not for planning simulations). */
#define GAME_TURN_MAX_RUBIES 4
typedef struct {
  int seat;
  int round;      /* 0-based */
  int loc;        /* where the merchant moved; 0 when it did not move */
  int guild;      /* Guild card played this turn (game_guild_name), or -1 */
  guint actions;  /* bit (1 << loc) for every location action carried out */
  int nrubies;    /* rubies gained this turn ... */
  int ruby_loc[GAME_TURN_MAX_RUBIES]; /* ... and the location each came from */
  int coins, rubies; /* the player's totals after the turn */
  guint tiles;       /* the player's tiles after the turn: GAME_TILE_* bits */
  /* Encounters, in the order Governor, Smuggler, Coffee Trader: where each
   * stood when the turn began (0: off the board), which were used (bits),
   * and the good the Smuggler gave (0-3: red, green, yellow, blue; -1). */
  int enc_at[3];
  guint enc_used;
  int smuggled;
} GameTurn;

/* Tile bits: the mosque tiles by colour, then the two Tavern tiles. */
#define GAME_TILE_RED (1u << 0)
#define GAME_TILE_GREEN (1u << 1)
#define GAME_TILE_YELLOW (1u << 2)
#define GAME_TILE_BLUE (1u << 3)
#define GAME_TILE_MOVEMENT (1u << 4)
#define GAME_TILE_ENCOUNTER (1u << 5)

/* Every turn played so far, in order. */
const GameTurn *game_history(Game *game, int *n);
/* The board cell (0-19, row by row on the 5x4 board) of a location 1-20. */
int game_location_cell(Game *game, int loc);
int game_coins(Game *game, int seat);
const char *game_location_name(int loc);
const char *game_guild_name(int card);

/* Consistency checks for tests.  Returns FALSE and appends to err. */
gboolean game_check_invariants(Game *game, GString *err);

G_END_DECLS
