/* A look-ahead bot.
 *
 * The planner searches the bot's own coming turns (opponents are frozen) and
 * scores every reachable position with a weight per resource, tile, card
 * and random event: the "preference table".  It picks the decision that
 * starts the best line.
 *
 * Because the engine is a blocking state machine, positions cannot be
 * copied in the middle of a turn.  Instead a planning context holds the game
 * as it was when the turn began, seen through the bot's eyes (opponents'
 * hands and the decks are unknown cards), plus the choices and random
 * outcomes of the turn so far.  Every simulation replays that and then
 * follows one line of choices.  Past the decision point nothing random is
 * simulated: dice rolls and draws become events and unknown cards, valued by
 * their weights. */
#pragma once

#include "engine/game.h"

G_BEGIN_DECLS

#define WEIGHTS_MAX 64

typedef struct {
  double v[WEIGHTS_MAX];
} Weights;

int weights_count(void);
const char *weights_name(int i);
void weights_default(Weights *w);
/* Keys missing from the file keep their default value. */
gboolean weights_load(Weights *w, const char *path, GError **error);
gboolean weights_save(const Weights *w, const char *path, GError **error);
char *weights_to_data(const Weights *w);

/* The score of a position for one seat. */
double weights_eval(const Weights *w, Game *game, int seat);

typedef struct {
  int depth;  /* own turns to look ahead, counting the current one (>= 1) */
  int beam;   /* lines kept per option of the current decision, after
              * each step of the search; 0 = all of them */
  int budget; /* maximum simulations per search; 0 = no limit */
} PlannerConfig;

typedef struct Planner Planner;

Planner *planner_new(const Weights *w, const PlannerConfig *config,
                     guint32 seed);
void planner_free(Planner *pl);

/* Decides the current prompt.  ctx is a planning context (see below), n the
 * number of options of the real prompt.  Returns -1 when it cannot plan;
 * the caller then decides some other way. */
int planner_decide(Planner *pl, Game *ctx, int n);

/* Simulations run so far, for statistics. */
guint64 planner_simulations(Planner *pl);

/* A planning context for the seat that is being asked right now (valid in
 * GameIO.choose).  Free it with game_free(). */
Game *game_planning_context(Game *game);
/* The same, serialized: what the server sends to planning bots. */
char *game_planning_json(Game *game);
Game *game_planning_from_json(const char *json, GError **error);

G_END_DECLS
