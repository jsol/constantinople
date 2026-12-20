/* Public API of the Constantinopel rules engine.
 *
 * The engine is a blocking state machine: game_run() plays a whole game and
 * every time a player has to decide something it calls GameIO.choose() with a
 * list of legal options (see game_prompt_*).  choose() must return the index
 * of one of them.  The server runs each game in its own thread and blocks in
 * choose() until the client answers; tests and bots answer synchronously. */
#pragma once

#include <glib.h>

G_BEGIN_DECLS

#define GAME_MIN_PLAYERS 2
#define GAME_MAX_PLAYERS 5

typedef struct Game Game;

typedef struct {
  /* Optional rule: Tea House / Black Market apart, Fountain not on border. */
  gboolean tile_placement;
  /* Optional rule: each player's first placed assistant is shared. */
  gboolean shared_assistant;
} GameOptions;

/* GameIO.choose may return this instead of an option, when game_can_undo()
 * says so: the seat's last choice this turn is taken back, and the prompt it
 * was made at is asked again. */
#define GAME_CHOICE_UNDO (-2)

typedef struct {
  /* Called on the game thread.  Returns an index in [0, game_prompt_n()),
   * or GAME_CHOICE_UNDO. */
  int (*choose)(Game *game, int seat, gpointer data);
  /* Called once when the game is over (optional). */
  void (*finished)(Game *game, gpointer data);
  /* Planning simulations only: called after each simulated turn. */
  void (*turn_done)(Game *game, int seat, gpointer data);
} GameIO;

Game *game_new(int nplayers, const char *const *names,
               const GameOptions *options, guint32 seed,
               const GameIO *io, gpointer io_data);
void game_free(Game *game);

/* Plays the whole game; returns when it is over. */
void game_run(Game *game);

/* The prompt currently being asked (valid inside choose()). */
int game_prompt_id(Game *game);
int game_prompt_seat(Game *game);
const char *game_prompt_text(Game *game);
/* Can the seat being asked take back its last choice?  Only during its own
 * turn, and only while nothing new has come to light since that choice:
 * no dice, no cards drawn, no market sequence, no other player's decision. */
gboolean game_can_undo(Game *game);
int game_prompt_n(Game *game);
const char *game_prompt_kind(Game *game, int i);
const char *game_prompt_label(Game *game, int i);
int game_prompt_value(Game *game, int i);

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
