/* Plays many complete games with bots and checks the engine's invariants
 * after every decision. */
#include "bot/strategy.h"
#include "engine/game.h"

#include <json-glib/json-glib.h>

#define MAX_TURNS 3000

typedef struct {
  GRand *rng;
  gboolean random_only; /* make half of the choices uniformly at random */
  int decisions;
} Ctx;

static int
test_choose(Game *g, int seat, gpointer data)
{
  Ctx *c = data;
  GString *err = g_string_new(NULL);
  if (!game_check_invariants(g, err))
    g_error("invariant broken before prompt '%s':\n%s", game_prompt_text(g),
            err->str);
  g_string_free(err, TRUE);
  g_assert_cmpint(seat, ==, game_prompt_seat(g));
  if (game_turn_number(g) > MAX_TURNS)
    g_error("game did not end within %d turns", MAX_TURNS);

  c->decisions++;
  int n = game_prompt_n(g);
  g_assert_cmpint(n, >, 1);
  if (c->random_only && g_rand_boolean(c->rng))
    return g_rand_int_range(c->rng, 0, n);

  const char *kinds[256];
  int values[256];
  for (int i = 0; i < n; i++) {
    kinds[i] = game_prompt_kind(g, i);
    values[i] = game_prompt_value(g, i);
  }
  return bot_choose(c->rng, n, kinds, values);
}

static const GameIO test_io = { test_choose, NULL };

static void
check_json(char *s)
{
  JsonParser *p = json_parser_new();
  GError *err = NULL;
  if (!json_parser_load_from_data(p, s, -1, &err))
    g_error("bad JSON: %s", err->message);
  g_object_unref(p);
  g_free(s);
}

static int
play(guint32 seed, int nplayers, gboolean random_only, GameOptions *opts)
{
  static const char *const names[] = { "A", "B", "C", "D", "E" };
  Ctx c = { g_rand_new_with_seed(seed ^ 0x5eed), random_only, 0 };
  Game *g = game_new(nplayers, names, opts, seed, &test_io, &c);
  check_json(game_state_json(g, 0));
  game_run(g);
  g_assert_true(game_is_over(g));
  g_assert_cmpuint(game_winners(g), !=, 0);
  GString *err = g_string_new(NULL);
  if (!game_check_invariants(g, err))
    g_error("invariant broken at end:\n%s", err->str);
  g_string_free(err, TRUE);
  for (int s = -1; s < nplayers; s++)
    check_json(game_state_json(g, s));
  int turns = game_turn_number(g);
  /* Everyone has had the same number of turns. */
  g_assert_cmpint(turns % nplayers, ==, 0);
  game_free(g);
  g_rand_free(c.rng);
  return turns;
}

static void
test_bot_games(void)
{
  int total = 0, games = 0;
  for (guint32 seed = 1; seed <= 400; seed++) {
    GameOptions o = { seed % 2, (seed / 2) % 2 };
    total += play(seed, 2 + seed % 4, FALSE, &o);
    games++;
  }
  g_test_message("bot games: %d, average %d turns", games, total / games);
}

static void
test_random_games(void)
{
  /* Half-random play reaches odd corners of the rules that the greedy bot
   * avoids. */
  for (guint32 seed = 1000; seed < 1200; seed++) {
    GameOptions o = { seed % 2, (seed / 2) % 2 };
    play(seed, 2 + seed % 4, TRUE, &o);
  }
}

static void
test_prompt_json(void)
{
  static const char *const names[] = { "A", "B" };
  Ctx c = { g_rand_new_with_seed(7), FALSE, 0 };
  Game *g = game_new(2, names, NULL, 7, &test_io, &c);
  check_json(game_prompt_json(g));
  game_free(g);
  g_rand_free(c.rng);
}

int
main(int argc, char **argv)
{
  g_test_init(&argc, &argv, NULL);
  g_test_add_func("/engine/prompt-json", test_prompt_json);
  g_test_add_func("/engine/bot-games", test_bot_games);
  g_test_add_func("/engine/half-random-games", test_random_games);
  return g_test_run();
}
