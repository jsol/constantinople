/* Plays many complete games with bots and checks the engine's invariants
 * after every decision. */
#include "bot/strategy.h"
#include "engine/game-private.h"
#include "engine/planner.h"

#include <glib/gstdio.h>
#include <json-glib/json-glib.h>
#include <string.h>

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

static const GameIO test_io = { .choose = test_choose };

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
  Game *g = game_new(nplayers, names, opts, seed);
  check_json(game_state_json(g, 0));
  game_run(g, &test_io, &c);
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
    GameOptions o = { seed % 2, seed % 2, (seed / 2) % 2 };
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
    GameOptions o = { seed % 2, seed % 2, (seed / 2) % 2 };
    play(seed, 2 + seed % 4, TRUE, &o);
  }
}

/* ------------------------------------------------------------------ */
/* Undo: a player who takes back a choice gets exactly the same position and
 * prompt back, and the game goes on from there. */

typedef struct {
  GRand *rng;
  GPtrArray *sigs; /* position + prompt at every choice made, in order */
  char *expect;    /* after an undo: the position the next prompt must show */
  int undos;
} UndoCtx;

static char *
position(Game *g)
{
  /* The spectator's view without the log, which an undo rewrites. */
  JsonParser *p = json_parser_new();
  char *state = game_state_json(g, -1);
  g_assert_true(json_parser_load_from_data(p, state, -1, NULL));
  JsonObject *o = json_node_get_object(json_parser_get_root(p));
  json_object_remove_member(o, "log");
  json_object_remove_member(o, "log_seq");
  char *view = json_to_string(json_parser_get_root(p), FALSE);
  GString *s = g_string_new(view);
  g_string_append_printf(s, "\n%d: %s", game_prompt_seat(g), game_prompt_text(g));
  for (int i = 0; i < game_prompt_n(g); i++)
    g_string_append_printf(s, "\n  %s", game_prompt_label(g, i));
  g_free(view);
  g_free(state);
  g_object_unref(p);
  return g_string_free(s, FALSE);
}

static int
undo_choose(Game *g, int seat, gpointer data)
{
  UndoCtx *c = data;
  if (game_turn_number(g) > MAX_TURNS)
    g_error("game did not end within %d turns", MAX_TURNS);
  GString *err = g_string_new(NULL);
  if (!game_check_invariants(g, err))
    g_error("invariant broken before prompt '%s':\n%s", game_prompt_text(g), err->str);
  g_string_free(err, TRUE);
  char *here = position(g);
  if (c->expect) {
    if (strcmp(c->expect, here) != 0)
      g_error("after undo:\n%s\n\nexpected:\n%s", here, c->expect);
    g_clear_pointer(&c->expect, g_free);
  }
  /* A roll was just revealed: what led to it cannot be taken back.  (A die
   * changed by a card or tile, chosen at the roll's own prompt, can be.) */
  if (strstr(game_prompt_text(g), "you rolled") && c->sigs->len &&
      !strstr(g_ptr_array_index(c->sigs, c->sigs->len - 1), "you rolled"))
    g_assert_false(game_can_undo(g));
  if (game_can_undo(g) && g_rand_int_range(c->rng, 0, 4) == 0) {
    g_assert_cmpuint(c->sigs->len, >, 0);
    c->expect = g_ptr_array_steal_index(c->sigs, c->sigs->len - 1);
    c->undos++;
    g_free(here);
    return GAME_CHOICE_UNDO;
  }
  g_ptr_array_add(c->sigs, here);
  int n = game_prompt_n(g);
  const char *kinds[256];
  int values[256];
  for (int i = 0; i < n; i++) {
    kinds[i] = game_prompt_kind(g, i);
    values[i] = game_prompt_value(g, i);
  }
  if (g_rand_boolean(c->rng))
    return g_rand_int_range(c->rng, 0, n);
  return bot_choose(c->rng, n, kinds, values);
}

static const GameIO undo_io = { .choose = undo_choose };

static void
test_undo_games(void)
{
  static const char *const names[] = { "A", "B", "C", "D", "E" };
  int undos = 0;
  for (guint32 seed = 2000; seed < 2040; seed++) {
    UndoCtx c = { g_rand_new_with_seed(seed), g_ptr_array_new_with_free_func(g_free), NULL, 0 };
    GameOptions o = { seed % 2, seed % 2, (seed / 2) % 2 };
    Game *g = game_new(2 + seed % 4, names, &o, seed);
    game_run(g, &undo_io, &c);
    g_assert_true(game_is_over(g));
    g_assert_null(c.expect);
    undos += c.undos;
    game_free(g);
    g_ptr_array_unref(c.sigs);
    g_rand_free(c.rng);
  }
  g_assert_cmpint(undos, >, 500);
  g_test_message("undo games: %d undos", undos);
}

static void
test_prompt_json(void)
{
  static const char *const names[] = { "A", "B" };
  Ctx c = { g_rand_new_with_seed(7), FALSE, 0 };
  Game *g = game_new(2, names, NULL, 7);
  check_json(game_prompt_json(g));
  game_free(g);
  g_rand_free(c.rng);
}

/* Games between planning bots: the planner should never have to give up. */
typedef struct {
  Planner *pl[GAME_MAX_PLAYERS];
  GRand *rng;
  int decisions, fallbacks, json_checks;
} PlanCtx;

static int
plan_choose(Game *g, int seat, gpointer data)
{
  PlanCtx *c = data;
  int n = game_prompt_n(g);
  if (game_turn_number(g) > MAX_TURNS)
    g_error("planner game did not end within %d turns", MAX_TURNS);
  GString *err = g_string_new(NULL);
  if (!game_check_invariants(g, err))
    g_error("invariant broken before prompt '%s':\n%s", game_prompt_text(g),
            err->str);
  g_string_free(err, TRUE);

  Game *ctx = game_planning_context(g);
  int choice = planner_decide(c->pl[seat], ctx, n);
  game_free(ctx);

  /* Every so often, check that the serialized context decides the same. */
  if (c->decisions % 25 == 0) {
    char *json = game_planning_json(g);
    GError *e = NULL;
    Game *back = game_planning_from_json(json, &e);
    g_assert_no_error(e);
    Weights w;
    weights_default(&w);
    PlannerConfig cfg = { 1, 6, 0 };
    Planner *a = planner_new(&w, &cfg, 99), *b = planner_new(&w, &cfg, 99);
    Game *ctx2 = game_planning_context(g);
    g_assert_cmpint(planner_decide(a, ctx2, n), ==, planner_decide(b, back, n));
    planner_free(a);
    planner_free(b);
    game_free(ctx2);
    game_free(back);
    g_free(json);
    c->json_checks++;
  }

  c->decisions++;
  if (choice < 0) {
    c->fallbacks++;
    g_test_message("planner gave up at '%s'", game_prompt_text(g));
    return g_rand_int_range(c->rng, 0, n);
  }
  g_assert_cmpint(choice, <, n);
  return choice;
}

static const GameIO plan_io = { .choose = plan_choose };

static void
test_planner_games(void)
{
  static const char *const names[] = { "A", "B", "C", "D", "E" };
  int decisions = 0, fallbacks = 0, turns = 0, games = 0;
  for (guint32 seed = 1; seed <= 12; seed++) {
    int n = 2 + seed % 4;
    PlanCtx c = { { 0 }, g_rand_new_with_seed(seed), 0, 0, 0 };
    Weights w;
    weights_default(&w);
    for (int i = 0; i < n; i++) {
      PlannerConfig cfg = { 1 + (i % 2), 6, 3000 };
      c.pl[i] = planner_new(&w, &cfg, seed * 10 + i);
    }
    GameOptions o = { seed % 2, seed % 2, (seed / 2) % 2 };
    Game *g = game_new(n, names, &o, seed);
    game_run(g, &plan_io, &c);
    g_assert_true(game_is_over(g));
    turns += game_turn_number(g) / n;
    games++;
    decisions += c.decisions;
    fallbacks += c.fallbacks;
    game_free(g);
    for (int i = 0; i < n; i++)
      planner_free(c.pl[i]);
    g_rand_free(c.rng);
  }
  g_test_message("planner games: %d, %d rounds on average, %d decisions, "
                 "%d fallbacks", games, turns / games, decisions, fallbacks);
  g_assert_cmpint(fallbacks, ==, 0);
}

/* ------------------------------------------------------------------ */
/* Reference games: the same play gives exactly the same game as when they
 * were recorded (tests/data/golden.txt): every state and prompt the players
 * saw, and every choice of the bots and planners. */

static guint32
fnv(const char *s)
{
  guint32 h = 2166136261u;
  for (; *s; s++) {
    h ^= (guint8) *s;
    h *= 16777619u;
  }
  return h;
}

typedef struct {
  GRand *rng;
  gboolean half_random;
  Planner *pl[GAME_MAX_PLAYERS];
  GString *sigs, *choices;
  int n;
} GoldCtx;

static int
gold_choose(Game *g, int seat, gpointer data)
{
  GoldCtx *r = data;
  char *st = game_state_json(g, -1), *pr = game_prompt_json(g);
  char *both = g_strconcat(st, "\n", pr, NULL);
  g_string_append_printf(r->sigs, "%s%u", r->n ? "," : "", fnv(both));
  g_free(st);
  g_free(pr);
  g_free(both);
  int n = game_prompt_n(g), c;
  if (r->pl[seat]) {
    Game *ctx = game_planning_context(g);
    c = planner_decide(r->pl[seat], ctx, n);
    game_free(ctx);
    if (c < 0)
      c = 0;
  } else if (r->half_random && g_rand_boolean(r->rng)) {
    c = g_rand_int_range(r->rng, 0, n);
  } else {
    const char *kinds[256];
    int values[256];
    for (int i = 0; i < n; i++) {
      kinds[i] = game_prompt_kind(g, i);
      values[i] = game_prompt_value(g, i);
    }
    c = bot_choose(r->rng, n, kinds, values);
  }
  g_string_append_printf(r->choices, "%s%d", r->n ? "," : "", c);
  r->n++;
  return c;
}

static const GameIO gold_io = { .choose = gold_choose };

/* When a rule changes on purpose, CP_GOLDEN_RECORD=FILE writes the games as
 * they are played now, in the same format, instead of comparing them. */
static void
test_golden_games(void)
{
  static const char *const names[] = { "Ana", "Bo", "Cy", "Di", "Ed" };
  char *path = g_test_build_filename(G_TEST_DIST, "data", "golden.txt", NULL);
  char *text;
  g_assert_true(g_file_get_contents(path, &text, NULL, NULL));
  char **lines = g_strsplit(text, "\n", -1);
  const char *record = g_getenv("CP_GOLDEN_RECORD");
  GString *out = g_string_new(NULL);
  int games = 0;
  for (char **l = lines; *l; l++) {
    if (!**l || **l == '#') {
      if (**l)
        g_string_append_printf(out, "%s\n", *l);
      continue;
    }
    char kind[16];
    int n, tp, sa, depth, ndec, turns, used;
    guint32 seed, sighash, choicehash, winners;
    g_assert_cmpint(sscanf(*l, "%15s %d %u %d %d %d %d %u %u %d %u%n", kind, &n, &seed, &tp, &sa,
                           &depth, &ndec, &sighash, &choicehash, &turns, &winners, &used),
                    ==, 11);
    GoldCtx r = { g_rand_new_with_seed(seed * 7 + 1), seed >= 101 && depth == 0, { 0 },
                  g_string_new(NULL), g_string_new(NULL), 0 };
    if (depth > 0) {
      Weights w;
      weights_default(&w);
      PlannerConfig cfg = { depth, 4, 300 };
      for (int i = 0; i < n; i++)
        r.pl[i] = planner_new(&w, &cfg, seed + 100 * i);
    }
    GameOptions o = { tp, tp, sa };
    Game *g = game_new(n, names, &o, seed);
    game_run(g, &gold_io, &r);
    if (record) {
      g_string_append_printf(out, "%s %d %u %d %d %d %d %u %u %d %u", kind, n, seed, tp, sa, depth,
                             r.n, fnv(r.sigs->str), fnv(r.choices->str), game_turn_number(g),
                             game_winners(g));
      for (int s = -1; s < n; s++) {
        char *st = game_state_json(g, s);
        g_string_append_printf(out, " %u", fnv(st));
        g_free(st);
      }
      g_string_append_c(out, '\n');
    } else if (r.n != ndec || fnv(r.choices->str) != choicehash || fnv(r.sigs->str) != sighash)
      g_error("game %s %u: %d decisions, choices %s, positions %s", kind, seed, r.n,
              fnv(r.choices->str) == choicehash ? "same" : "differ",
              fnv(r.sigs->str) == sighash ? "same" : "differ");
    g_assert_true(record || game_turn_number(g) == turns);
    g_assert_true(record || game_winners(g) == winners);
    const char *rest = *l + used;
    for (int s = -1; s < n && !record; s++) {
      char *st = game_state_json(g, s), *end;
      guint32 want = strtoul(rest, &end, 10);
      g_assert_true(end != rest);
      rest = end;
      g_assert_cmpuint(fnv(st), ==, want);
      g_free(st);
    }
    games++;
    game_free(g);
    for (int i = 0; i < n; i++)
      planner_free(r.pl[i]);
    g_string_free(r.sigs, TRUE);
    g_string_free(r.choices, TRUE);
    g_rand_free(r.rng);
  }
  g_assert_cmpint(games, ==, 130);
  if (record)
    g_assert_true(g_file_set_contents(record, out->str, -1, NULL));
  g_string_free(out, TRUE);
  g_strfreev(lines);
  g_free(text);
  g_free(path);
}

/* A game is its seed and its decisions: replaying them gives the same game,
 * and so does stopping halfway, saving the decisions and going on. */
static void
test_replay(void)
{
  static const char *const names[] = { "A", "B", "C", "D", "E" };
  for (guint32 seed = 3000; seed < 3020; seed++) {
    int np = 2 + seed % 4;
    GameOptions o = { seed % 2, seed % 2, (seed / 2) % 2 };
    Ctx c = { g_rand_new_with_seed(seed), TRUE, 0 };
    Game *g = game_new(np, names, &o, seed);
    game_run(g, &test_io, &c);
    int nd;
    const GameDecision *d = game_decisions(g, &nd);
    g_assert_cmpint(nd, ==, c.decisions);
    Game *again = game_replay(np, names, &o, seed, d, nd);
    g_assert_nonnull(again);
    g_assert_true(game_is_over(again));
    for (int s = -1; s < np; s++) {
      char *a = game_state_json(g, s), *b = game_state_json(again, s);
      g_assert_cmpstr(a, ==, b);
      g_free(a);
      g_free(b);
    }
    /* A wrong decision does not fit. */
    GameDecision bad = { (d[0].seat + 1) % np, 0 };
    g_assert_null(game_replay(np, names, &o, seed, &bad, 1));
    game_free(again);
    game_free(g);
    g_rand_free(c.rng);
  }
}

/* Each setup rule holds on its own, and only when it is chosen. */
static gboolean
fountain_inside(Game *g)
{
  int c = game_location_cell(g, 7); /* the Fountain */
  return c / 5 > 0 && c / 5 < 3 && c % 5 > 0 && c % 5 < 4;
}

static gboolean
gambling_apart(Game *g)
{
  int a = game_location_cell(g, 9), b = game_location_cell(g, 8); /* Tea House, Black Market */
  int ar = a / 5, ac = a % 5, br = b / 5, bc = b % 5;
  return ar != br && ac != bc && ABS(ar - br) + ABS(ac - bc) > 2;
}

static void
test_setup_options(void)
{
  static const char *const names[] = { "A", "B", "C" };
  for (int fc = 0; fc < 2; fc++)
    for (int ga = 0; ga < 2; ga++) {
      GameOptions o = { fc, ga, FALSE };
      int inside = 0, apart = 0, games = 400;
      for (guint32 seed = 1; seed <= (guint32) games; seed++) {
        Game *g = game_new(3, names, &o, seed);
        inside += fountain_inside(g);
        apart += gambling_apart(g);
        game_free(g);
      }
      if (fc)
        g_assert_cmpint(inside, ==, games);
      else
        g_assert_cmpint(inside, <, games);
      if (ga)
        g_assert_cmpint(apart, ==, games);
      else
        g_assert_cmpint(apart, <, games);
    }
}

/* The ranking at the end: rubies, coins, goods (not coffee), Caravansery
 * cards; equal on all of them is a tie.  Guild cards do not count. */
static guint
winners_of(const int stats[3][6])
{
  static const char *const names[] = { "A", "B", "C" };
  Game *g = game_new(3, names, NULL, 1);
  for (int i = 0; i < 3; i++) {
    Player *p = &g->p[i];
    p->rubies = stats[i][0];
    p->coins = stats[i][1];
    memset(p->goods, 0, sizeof p->goods);
    p->goods[i % NGOODS] = stats[i][2];
    p->coffee = stats[i][3];
    g_array_set_size(p->caravan, stats[i][4]);
    g_array_set_size(p->guild, stats[i][5]);
  }
  finish(g);
  g_assert_true(game_is_over(g));
  guint w = game_winners(g);
  int n;
  const char *const *log = game_log(g, &n);
  g_test_message("%s", log[n - 1]);
  game_free(g);
  return w;
}

static void
test_tiebreak(void)
{
  /* rubies, coins, goods, coffee, caravan cards, guild cards */
  const int rubies[3][6] = { { 6, 1, 0, 0, 0, 0 }, { 5, 90, 2, 9, 9, 9 }, { 4, 0, 0, 0, 0, 0 } };
  g_assert_cmpuint(winners_of(rubies), ==, 1u << 0);
  const int coins[3][6] = { { 6, 10, 0, 0, 0, 0 }, { 6, 12, 0, 0, 0, 0 }, { 5, 50, 2, 0, 0, 0 } };
  g_assert_cmpuint(winners_of(coins), ==, 1u << 1);
  const int goods[3][6] = { { 6, 10, 2, 0, 0, 0 }, { 6, 10, 1, 9, 9, 9 }, { 6, 9, 2, 0, 9, 0 } };
  g_assert_cmpuint(winners_of(goods), ==, 1u << 0);
  const int cards[3][6] = { { 6, 10, 2, 0, 1, 0 }, { 6, 10, 2, 0, 0, 5 }, { 6, 10, 2, 0, 3, 0 } };
  g_assert_cmpuint(winners_of(cards), ==, 1u << 2);
  /* Coffee and Guild cards decide nothing. */
  const int tie[3][6] = { { 6, 10, 2, 9, 1, 0 }, { 6, 10, 2, 0, 1, 7 }, { 6, 10, 1, 0, 1, 0 } };
  g_assert_cmpuint(winners_of(tie), ==, (1u << 0) | (1u << 1));
}

/* A merchant's assistants are a stack: the one that came last is left
 * first, and the player never chooses which.  The prompt says when it is a
 * shared one. */
typedef struct {
  GRand *rng;
  int drops, shared_drops;
} StackCtx;

static int
stack_choose(Game *g, int seat, gpointer data)
{
  StackCtx *c = data;
  int n = game_prompt_n(g), drops = 0, drop = -1;
  for (int i = 0; i < n; i++)
    if (strcmp(game_prompt_kind(g, i), "drop") == 0) {
      drops++;
      drop = i;
    }
  g_assert_cmpint(drops, <=, 1);
  if (drop >= 0) {
    /* The newest assistant with the merchant. */
    int top = -1;
    for (int i = 0; i < g->nasst; i++)
      if (g->asst[i].loc == 0 && g->asst[i].holder == seat &&
          (top < 0 || g->asst[i].seq > g->asst[top].seq))
        top = i;
    g_assert_cmpint(top, >=, 0);
    gboolean says_shared = strstr(game_prompt_label(g, drop), "shared assistant here") != NULL;
    g_assert_cmpint(says_shared, ==, !g->asst[top].exclusive);
    c->drops++;
    c->shared_drops += says_shared;
  }
  return g_rand_int_range(c->rng, 0, n);
}

static void
test_assistant_stack(void)
{
  static const char *const names[] = { "A", "B", "C", "D" };
  static const GameIO io = { .choose = stack_choose };
  StackCtx c = { g_rand_new_with_seed(5), 0, 0 };
  for (guint32 seed = 1; seed <= 60; seed++) {
    GameOptions o = { TRUE, TRUE, TRUE };
    Game *g = game_new(2 + seed % 3, names, &o, seed);
    game_run(g, &io, &c);
    game_free(g);
  }
  g_test_message("%d drops, %d of a shared assistant", c.drops, c.shared_drops);
  g_assert_cmpint(c.shared_drops, >, 50);
  g_rand_free(c.rng);
}

static void
test_weights_file(void)
{
  Weights a, b;
  weights_default(&a);
  for (int i = 0; i < weights_count(); i++)
    a.v[i] += i * 0.25;
  char *path = g_build_filename(g_get_tmp_dir(), "cp-weights-test.ini", NULL);
  GError *e = NULL;
  g_assert_true(weights_save(&a, path, &e));
  g_assert_true(weights_load(&b, path, &e));
  g_assert_no_error(e);
  for (int i = 0; i < weights_count(); i++)
    g_assert_cmpfloat_with_epsilon(a.v[i], b.v[i], 1e-3);
  g_unlink(path);
  g_free(path);
}

int
main(int argc, char **argv)
{
  g_test_init(&argc, &argv, NULL);
  g_test_add_func("/engine/prompt-json", test_prompt_json);
  g_test_add_func("/engine/bot-games", test_bot_games);
  g_test_add_func("/engine/half-random-games", test_random_games);
  g_test_add_func("/engine/undo", test_undo_games);
  g_test_add_func("/engine/golden", test_golden_games);
  g_test_add_func("/engine/replay", test_replay);
  g_test_add_func("/engine/setup-options", test_setup_options);
  g_test_add_func("/engine/tiebreak", test_tiebreak);
  g_test_add_func("/engine/assistant-stack", test_assistant_stack);
  g_test_add_func("/planner/weights-file", test_weights_file);
  g_test_add_func("/planner/games", test_planner_games);
  return g_test_run();
}
