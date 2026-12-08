#include "bot/strategy.h"

#include <string.h>

/* Greedy with noise: every option is worth the engine's value hint plus a
 * small bonus for its kind and a random amount, and the best one is taken.
 * Ruby options carry a large hint, so the bot buys rubies when it can. */
static int
kind_bonus(const char *kind)
{
  static const struct {
    const char *kind;
    int bonus;
  } table[] = {
    { "ruby", 20 },   { "tile", 5 },     { "upgrade", 5 }, { "sell", 3 },
    { "act", 3 },     { "use", 1 },      { "skip", -1 },   { "end_turn", -1 },
    { "card", -1 },   { "barrier", -2 },
  };
  for (gsize i = 0; i < G_N_ELEMENTS(table); i++)
    if (strcmp(table[i].kind, kind) == 0)
      return table[i].bonus;
  return 0;
}

int
bot_choose(GRand *rng, int n, const char *const *kinds, const int *values)
{
  int best = 0, best_score = G_MININT;
  for (int i = 0; i < n; i++) {
    int score = values[i] + kind_bonus(kinds[i]) + g_rand_int_range(rng, 0, 8);
    if (score > best_score) {
      best_score = score;
      best = i;
    }
  }
  return best;
}
