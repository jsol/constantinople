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

typedef struct {
  /* Called on the game thread.  Returns an index in [0, game_prompt_n()). */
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

/* Consistency checks for tests.  Returns FALSE and appends to err. */
gboolean game_check_invariants(Game *game, GString *err);

G_END_DECLS
