/* constantinopel-lab: experiments with bots, in-process and multithreaded.
 *
 *   constantinopel-lab match [options] SPEC SPEC...
 *     Plays games between bot configurations and reports win rates and the
 *     cost of thinking.  A SPEC is "greedy" or
 *     "plan:depth=2,beam=16,budget=5000,weights=FILE,name=NAME".
 *
 *   constantinopel-lab evolve [options]
 *     Evolves preference weights for the planning bot.
 *
 *   constantinopel-lab stats [options] ROUTES...
 *     Statistics over the routes match/evolve saved with --routes.
 *
 *   constantinopel-lab weights FILE...
 *     Compares weight files with the default weights. */
#include "bot/strategy.h"
#include "bot/wheelbarrow.h"
#include "lab/stats.h"
#include "engine/game.h"
#include "engine/planner.h"

#include <json-glib/json-glib.h>
#include <math.h>
#include <stdio.h>
#include <errno.h>
#include <setjmp.h>
#include <stdlib.h>
#include <string.h>

#define MAX_ROUNDS 200

typedef struct {
  char *name;
  gboolean plan;
  int wheel; /* 0, or 1 + WheelMode: script=wheel|mosque|pair on top */
  Weights w;
  PlannerConfig cfg;
} Spec;

typedef struct {
  double wins;       /* shared wins count as a fraction */
  int games;
  int rubies;
  gint64 decisions;
  gint64 think_us;
  guint64 sims;
  int unfinished;
  int overrides;
} Stats;

/* ------------------------------------------------------------------ */
/* Routes: one JSON line per game (see stats.c for the format)          */

static FILE *routes;
static GMutex routes_lock;

static gboolean
routes_open(const char *path)
{
  if (!path)
    return TRUE;
  routes = fopen(path, "a");
  if (!routes)
    g_printerr("Cannot open %s: %s\n", path, g_strerror(errno));
  return routes != NULL;
}

static void
routes_close(void)
{
  if (routes)
    fclose(routes);
  routes = NULL;
}

static void
add_int(JsonBuilder *b, const char *name, gint64 v)
{
  json_builder_set_member_name(b, name);
  json_builder_add_int_value(b, v);
}

static void
add_locs(JsonBuilder *b, const char *name, const int *locs, int n)
{
  if (name)
    json_builder_set_member_name(b, name);
  json_builder_begin_array(b);
  for (int i = 0; i < n; i++)
    json_builder_add_int_value(b, locs[i]);
  json_builder_end_array(b);
}

static void
write_route(Game *g, const char *const *names, guint32 seed, gboolean finished)
{
  int n = game_nplayers(g), nturns;
  const GameTurn *turns = game_history(g, &nturns);
  JsonBuilder *b = json_builder_new();
  json_builder_begin_object(b);
  add_int(b, "seed", seed);
  json_builder_set_member_name(b, "finished");
  json_builder_add_boolean_value(b, finished);
  add_int(b, "rounds", nturns ? turns[nturns - 1].round + 1 : 0);
  int board[20];
  for (int loc = 1; loc <= 20; loc++)
    board[game_location_cell(g, loc)] = loc;
  add_locs(b, "board", board, 20);
  json_builder_set_member_name(b, "players");
  json_builder_begin_array(b);
  guint winners = finished ? game_winners(g) : 0;
  for (int i = 0; i < n; i++) {
    json_builder_begin_object(b);
    json_builder_set_member_name(b, "bot");
    json_builder_add_string_value(b, names[i]);
    json_builder_set_member_name(b, "won");
    json_builder_add_boolean_value(b, (winners >> i) & 1);
    add_int(b, "rubies", game_rubies(g, i));
    add_int(b, "coins", game_coins(g, i));
    json_builder_end_object(b);
  }
  json_builder_end_array(b);
  /* turns: [seat, round, loc, guild card or -1, [actions], [ruby sources],
   *         coins, rubies, tiles, [encounter locations at the start],
   *         encounters used (bits), smuggled good or -1] -- compact, there
   *         are many of them. */
  json_builder_set_member_name(b, "turns");
  json_builder_begin_array(b);
  for (int i = 0; i < nturns; i++) {
    const GameTurn *t = &turns[i];
    json_builder_begin_array(b);
    json_builder_add_int_value(b, t->seat);
    json_builder_add_int_value(b, t->round);
    json_builder_add_int_value(b, t->loc);
    json_builder_add_int_value(b, t->guild);
    json_builder_begin_array(b);
    for (int loc = 1; loc <= 20; loc++)
      if (t->actions & (1u << loc))
        json_builder_add_int_value(b, loc);
    json_builder_end_array(b);
    json_builder_begin_array(b);
    for (int k = 0; k < t->nrubies; k++)
      json_builder_add_int_value(b, t->ruby_loc[k]);
    json_builder_end_array(b);
    json_builder_add_int_value(b, t->coins);
    json_builder_add_int_value(b, t->rubies);
    json_builder_add_int_value(b, t->tiles);
    add_locs(b, NULL, t->enc_at, 3);
    json_builder_add_int_value(b, t->enc_used);
    json_builder_add_int_value(b, t->smuggled);
    json_builder_end_array(b);
  }
  json_builder_end_array(b);
  json_builder_end_object(b);
  JsonNode *root = json_builder_get_root(b);
  char *line = json_to_string(root, FALSE);
  json_node_unref(root);
  g_object_unref(b);
  g_mutex_lock(&routes_lock);
  fputs(line, routes);
  fputc('\n', routes);
  g_mutex_unlock(&routes_lock);
  g_free(line);
}

/* ------------------------------------------------------------------ */
/* Playing one game                                                     */

typedef struct {
  int n;
  const Spec *spec[GAME_MAX_PLAYERS];
  Planner *pl[GAME_MAX_PLAYERS];
  WheelBot *wb[GAME_MAX_PLAYERS];
  Stats st[GAME_MAX_PLAYERS];
  GRand *rng;
  jmp_buf abort;
} Table;

static int
lab_choose(Game *g, int seat, gpointer data)
{
  Table *t = data;
  if (game_turn_number(g) / t->n > MAX_ROUNDS)
    longjmp(t->abort, 1);
  int n = game_prompt_n(g);
  Stats *st = &t->st[seat];
  st->decisions++;
  int choice = -1;
  if (t->pl[seat]) {
    gint64 t0 = g_get_monotonic_time();
    guint64 s0 = planner_simulations(t->pl[seat]);
    Game *ctx = game_planning_context(g);
    choice = planner_decide(t->pl[seat], ctx, n);
    game_free(ctx);
    st->think_us += g_get_monotonic_time() - t0;
    st->sims += planner_simulations(t->pl[seat]) - s0;
  }
  if (t->wb[seat])
    choice = wheel_choose(t->wb[seat], g, seat, choice);
  if (choice < 0) {
    const char *kinds[256];
    int values[256];
    for (int i = 0; i < n; i++) {
      kinds[i] = game_prompt_kind(g, i);
      values[i] = game_prompt_value(g, i);
    }
    choice = bot_choose(t->rng, n, kinds, values);
  }
  if (g_getenv("LAB_TRACE"))
    g_printerr("[%d r%d] %s -> %s\n", seat, game_turn_number(g) / t->n,
               game_prompt_text(g), game_prompt_label(g, choice));
  return choice;
}

static const GameIO lab_io = { .choose = lab_choose };

/* Plays a game; fills t->st.  Returns FALSE if it hit the round limit. */
static gboolean
play(Table *t, guint32 seed)
{
  static const char *const names[] = { "1", "2", "3", "4", "5" };
  t->rng = g_rand_new_with_seed(seed ^ 0xb07);
  for (int i = 0; i < t->n; i++) {
    memset(&t->st[i], 0, sizeof t->st[i]);
    t->pl[i] = t->spec[i]->plan
                 ? planner_new(&t->spec[i]->w, &t->spec[i]->cfg, seed * 7 + i)
                 : NULL;
    t->wb[i] = t->spec[i]->wheel ? wheel_new(t->spec[i]->wheel - 1) : NULL;
  }
  GameOptions o = { TRUE, FALSE };
  Game *volatile g = game_new(t->n, names, &o, seed, &lab_io, t);
  gboolean finished = FALSE;
  if (setjmp(t->abort) == 0) {
    game_run(g);
    finished = TRUE;
  }
  if (routes) {
    const char *bots[GAME_MAX_PLAYERS];
    for (int i = 0; i < t->n; i++)
      bots[i] = t->spec[i]->name;
    write_route(g, bots, seed, finished);
  }
  guint winners = finished ? game_winners(g) : 0;
  int nwin = __builtin_popcount(winners);
  for (int i = 0; i < t->n; i++) {
    t->st[i].games = 1;
    t->st[i].rubies = game_rubies(g, i);
    t->st[i].wins = (winners & (1u << i)) ? 1.0 / nwin : 0;
    t->st[i].unfinished = !finished;
    planner_free(t->pl[i]);
    t->pl[i] = NULL;
    if (t->wb[i]) {
      t->st[i].overrides = wheel_overrides(t->wb[i]);
      wheel_free(t->wb[i]);
      t->wb[i] = NULL;
    }
  }
  game_free(g);
  g_rand_free(t->rng);
  return finished;
}

static void
stats_add(Stats *a, const Stats *b)
{
  a->wins += b->wins;
  a->games += b->games;
  a->rubies += b->rubies;
  a->decisions += b->decisions;
  a->think_us += b->think_us;
  a->sims += b->sims;
  a->unfinished += b->unfinished;
  a->overrides += b->overrides;
}

/* ------------------------------------------------------------------ */
/* Running many games on a thread pool                                  */

typedef struct {
  Table table;
  guint32 seed;
  int ids[GAME_MAX_PLAYERS]; /* which spec/individual sits in each seat */
} Job;

typedef struct {
  GMutex lock;
  Stats *totals; /* indexed by id */
  int done, total;
  gboolean progress;
} Results;

static void
run_job(gpointer data, gpointer user)
{
  Job *job = data;
  Results *res = user;
  play(&job->table, job->seed);
  g_mutex_lock(&res->lock);
  for (int i = 0; i < job->table.n; i++)
    stats_add(&res->totals[job->ids[i]], &job->table.st[i]);
  res->done++;
  if (res->progress)
    g_printerr("\r%d/%d games", res->done, res->total);
  g_mutex_unlock(&res->lock);
  g_free(job);
}

static void
run_jobs(GPtrArray *jobs, Stats *totals, int threads, gboolean progress)
{
  Results res = { .totals = totals, .total = jobs->len, .progress = progress };
  g_mutex_init(&res.lock);
  GThreadPool *pool = g_thread_pool_new(run_job, &res, threads, FALSE, NULL);
  for (guint i = 0; i < jobs->len; i++)
    g_thread_pool_push(pool, g_ptr_array_index(jobs, i), NULL);
  g_thread_pool_free(pool, FALSE, TRUE);
  g_mutex_clear(&res.lock);
  if (progress)
    g_printerr("\r");
}

/* ------------------------------------------------------------------ */
/* Specs                                                                */

static gboolean
parse_spec(const char *text, Spec *spec, GError **error)
{
  memset(spec, 0, sizeof *spec);
  weights_default(&spec->w);
  spec->cfg = (PlannerConfig){ 2, 16, 20000 };
  if (strcmp(text, "greedy") == 0) {
    spec->name = g_strdup("greedy");
    return TRUE;
  }
  if (!g_str_has_prefix(text, "plan")) {
    g_set_error(error, G_OPTION_ERROR, G_OPTION_ERROR_BAD_VALUE,
                "unknown bot \"%s\" (use greedy or plan:...)", text);
    return FALSE;
  }
  spec->plan = TRUE;
  const char *rest = text + 4;
  if (*rest == ':')
    rest++;
  char **parts = g_strsplit(rest, ",", -1);
  gboolean ok = TRUE;
  for (char **p = parts; ok && *p; p++) {
    if (!**p)
      continue;
    char *eq = strchr(*p, '=');
    if (!eq) {
      g_set_error(error, G_OPTION_ERROR, G_OPTION_ERROR_BAD_VALUE,
                  "expected key=value in \"%s\"", *p);
      ok = FALSE;
      break;
    }
    *eq = '\0';
    const char *k = *p, *v = eq + 1;
    if (strcmp(k, "depth") == 0)
      spec->cfg.depth = atoi(v);
    else if (strcmp(k, "beam") == 0)
      spec->cfg.beam = atoi(v);
    else if (strcmp(k, "budget") == 0)
      spec->cfg.budget = atoi(v);
    else if (strcmp(k, "weights") == 0)
      ok = weights_load(&spec->w, v, error);
    else if (strcmp(k, "name") == 0)
      spec->name = g_strdup(v);
    else if (strcmp(k, "script") == 0 && strcmp(v, "wheel") == 0)
      spec->wheel = 1 + WHEEL_FULL;
    else if (strcmp(k, "script") == 0 && strcmp(v, "mosque") == 0)
      spec->wheel = 1 + WHEEL_MOSQUE;
    else if (strcmp(k, "script") == 0 && strcmp(v, "pair") == 0)
      spec->wheel = 1 + WHEEL_PAIR;
    else if (strcmp(k, "script") == 0 && strcmp(v, "chain") == 0)
      spec->wheel = 1 + WHEEL_CHAIN;
    else if (strcmp(k, "script") == 0 && strcmp(v, "chainall") == 0)
      spec->wheel = 1 + WHEEL_CHAIN_ALL;
    else {
      g_set_error(error, G_OPTION_ERROR, G_OPTION_ERROR_BAD_VALUE,
                  "unknown key \"%s\"", k);
      ok = FALSE;
    }
  }
  g_strfreev(parts);
  if (ok && !spec->name)
    spec->name = g_strdup_printf("plan d%d b%d", spec->cfg.depth, spec->cfg.beam);
  return ok;
}

/* ------------------------------------------------------------------ */
/* match                                                                */

static int opt_games = 100;
static int opt_players = 4;
static int opt_threads = 0;
static int opt_seed = 1;
static char *opt_routes = NULL;

static int
cmd_match(int argc, char **argv)
{
  GOptionEntry entries[] = {
    { "games", 'g', 0, G_OPTION_ARG_INT, &opt_games, "Games to play (100)", "N" },
    { "players", 'p', 0, G_OPTION_ARG_INT, &opt_players, "Players per game (4)", "N" },
    { "threads", 't', 0, G_OPTION_ARG_INT, &opt_threads, "Threads (all cores)", "N" },
    { "seed", 's', 0, G_OPTION_ARG_INT, &opt_seed, "First game seed (1)", "N" },
    { "routes", 0, 0, G_OPTION_ARG_FILENAME, &opt_routes,
      "Append every game's turns to this file (for stats)", "FILE" },
    { NULL },
  };
  GOptionContext *ctx = g_option_context_new("SPEC... - play bots against each other");
  g_option_context_set_description(ctx,
    "SPEC is \"greedy\" or \"plan:depth=D,beam=B,budget=S,weights=FILE,name=N\".\n"
    "Add script=wheel for the hand-coded wheelbarrow strategy on top, or\n"
    "script=mosque for the same without the extensions (mosque tile pairs),\n"
    "script=pair: the Small Mosque pair when the board makes it short,\n"
    "script=chain: the pair, then the blue tile using the red and green tiles,\n"
    "script=chainall: the same on every board.\n"
    "Seats rotate so every spec plays every seat equally often.\n");
  g_option_context_add_main_entries(ctx, entries, NULL);
  GError *err = NULL;
  if (!g_option_context_parse(ctx, &argc, &argv, &err)) {
    g_printerr("%s\n", err->message);
    return 1;
  }
  g_option_context_free(ctx);
  int nspec = argc - 1;
  if (nspec < 1 || opt_players < GAME_MIN_PLAYERS || opt_players > GAME_MAX_PLAYERS) {
    g_printerr("Give at least one SPEC and 2-5 players.\n");
    return 1;
  }
  Spec *specs = g_new0(Spec, nspec);
  for (int i = 0; i < nspec; i++)
    if (!parse_spec(argv[i + 1], &specs[i], &err)) {
      g_printerr("%s\n", err->message);
      return 1;
    }

  Stats *totals = g_new0(Stats, nspec);
  GPtrArray *jobs = g_ptr_array_new();
  for (int gi = 0; gi < opt_games; gi++) {
    Job *job = g_new0(Job, 1);
    job->seed = opt_seed + gi;
    job->table.n = opt_players;
    for (int s = 0; s < opt_players; s++) {
      job->ids[s] = (gi + s) % nspec;
      job->table.spec[s] = &specs[job->ids[s]];
    }
    g_ptr_array_add(jobs, job);
  }
  if (!routes_open(opt_routes))
    return 1;
  gint64 t0 = g_get_monotonic_time();
  run_jobs(jobs, totals, opt_threads > 0 ? opt_threads : (int) g_get_num_processors(), TRUE);
  routes_close();
  double secs = (g_get_monotonic_time() - t0) / 1e6;
  g_ptr_array_unref(jobs);

  g_print("%d games, %d players, %.1f s\n\n", opt_games, opt_players, secs);
  g_print("%-24s %7s %8s %8s %10s %10s %6s\n", "bot", "seats", "win %",
          "fair %", "rubies", "ms/decide", "sims");
  for (int i = 0; i < nspec; i++) {
    Stats *s = &totals[i];
    if (!s->games)
      continue;
    g_print("%-24s %7d %8.1f %8.1f %10.2f %10.2f %6.0f\n", specs[i].name,
            s->games, 100.0 * s->wins / s->games, 100.0 / opt_players,
            (double) s->rubies / s->games,
            s->decisions ? s->think_us / 1000.0 / s->decisions : 0,
            s->decisions ? (double) s->sims / s->decisions : 0);
  }
  for (int i = 0; i < nspec; i++)
    if (specs[i].wheel && totals[i].games)
      g_print("%s: the script chose %.1f moves per game\n", specs[i].name,
              (double) totals[i].overrides / totals[i].games);
  int unfinished = 0;
  for (int i = 0; i < nspec; i++)
    unfinished += totals[i].unfinished;
  if (unfinished)
    g_print("\n%d seat-games hit the %d round limit (no winner).\n",
            unfinished, MAX_ROUNDS);
  return 0;
}

/* ------------------------------------------------------------------ */
/* evolve                                                               */

static int opt_pop = 24;
static int opt_gens = 20;
static int opt_rounds = 8;
static int opt_depth = 1;
static int opt_beam = 8;
static int opt_budget = 5000;
static double opt_sigma = 0.25;
static char *opt_out = "evolved.weights";
static char *opt_init = NULL;
static int opt_check = 0;
static char **opt_fix = NULL;
static char *opt_baseline = NULL;

/* --fix key=value: weights that mutation and crossover leave alone. */
static gboolean fixed[WEIGHTS_MAX];
static double fixed_value[WEIGHTS_MAX];

static gboolean
parse_fixes(GError **error)
{
  for (char **f = opt_fix; f && *f; f++) {
    char *eq = strchr(*f, '=');
    int i = 0;
    if (eq) {
      *eq = '\0';
      while (i < weights_count() && strcmp(weights_name(i), *f) != 0)
        i++;
    }
    if (!eq || i == weights_count()) {
      g_set_error(error, G_OPTION_ERROR, G_OPTION_ERROR_BAD_VALUE,
                  "--fix wants a weight name and a value, like extension=25");
      return FALSE;
    }
    fixed[i] = TRUE;
    fixed_value[i] = g_ascii_strtod(eq + 1, NULL);
  }
  return TRUE;
}

static void
apply_fixes(Weights *w)
{
  /* Scores are only compared, so scaling all weights changes nothing; keep
   * them in coins (coin = 1) so that a fixed weight cannot be scaled away. */
  int coin = 0;
  while (coin < weights_count() && strcmp(weights_name(coin), "coin") != 0)
    coin++;
  if (coin < weights_count() && w->v[coin] > 1e-6) {
    double k = w->v[coin];
    for (int i = 0; i < weights_count(); i++)
      w->v[i] /= k;
  }
  for (int i = 0; i < weights_count(); i++)
    if (fixed[i])
      w->v[i] = fixed_value[i];
}

/* Plays the candidate in one seat against the baseline in all others, seats
 * rotating.  Returns the candidate's win rate. */
static double
check_against(const Spec *candidate, const Spec *baseline, int games, int players,
              guint32 seed, int threads)
{
  Stats totals[2] = { 0 };
  GPtrArray *jobs = g_ptr_array_new();
  for (int gi = 0; gi < games; gi++) {
    Job *job = g_new0(Job, 1);
    job->seed = seed + gi;
    job->table.n = players;
    for (int s = 0; s < players; s++) {
      job->ids[s] = s == gi % players ? 0 : 1;
      job->table.spec[s] = job->ids[s] ? baseline : candidate;
    }
    g_ptr_array_add(jobs, job);
  }
  run_jobs(jobs, totals, threads, FALSE);
  g_ptr_array_unref(jobs);
  return totals[0].games ? totals[0].wins / totals[0].games : 0;
}

static double
gauss(GRand *r)
{
  double u = g_rand_double_range(r, 1e-12, 1.0), v = g_rand_double(r);
  return sqrt(-2 * log(u)) * cos(2 * G_PI * v);
}

static void
mutate(GRand *r, Weights *w, double sigma)
{
  for (int i = 0; i < weights_count(); i++) {
    if (g_rand_double(r) > 0.3)
      continue;
    w->v[i] = w->v[i] * exp(gauss(r) * sigma) + gauss(r) * sigma;
  }
}

typedef struct {
  Weights w;
  Spec spec;
  double fitness;
} Individual;

static gint
by_fitness(gconstpointer a, gconstpointer b)
{
  const Individual *x = a, *y = b;
  return x->fitness > y->fitness ? -1 : x->fitness < y->fitness;
}

static int
cmd_evolve(int argc, char **argv)
{
  GOptionEntry entries[] = {
    { "population", 'P', 0, G_OPTION_ARG_INT, &opt_pop, "Population size (24)", "N" },
    { "generations", 'G', 0, G_OPTION_ARG_INT, &opt_gens, "Generations (20)", "N" },
    { "rounds", 'r', 0, G_OPTION_ARG_INT, &opt_rounds,
      "Games per individual per generation (8)", "N" },
    { "players", 'p', 0, G_OPTION_ARG_INT, &opt_players, "Players per game (4)", "N" },
    { "depth", 'd', 0, G_OPTION_ARG_INT, &opt_depth, "Look-ahead in own turns (1)", "N" },
    { "beam", 'b', 0, G_OPTION_ARG_INT, &opt_beam, "Beam width (8)", "N" },
    { "budget", 0, 0, G_OPTION_ARG_INT, &opt_budget, "Simulations per decision (5000)", "N" },
    { "sigma", 0, 0, G_OPTION_ARG_DOUBLE, &opt_sigma, "Mutation strength (0.25)", "X" },
    { "init", 'i', 0, G_OPTION_ARG_FILENAME, &opt_init, "Start from these weights", "FILE" },
    { "out", 'o', 0, G_OPTION_ARG_FILENAME, &opt_out,
      "Best weights are written here (evolved.weights)", "FILE" },
    { "threads", 't', 0, G_OPTION_ARG_INT, &opt_threads, "Threads (all cores)", "N" },
    { "seed", 's', 0, G_OPTION_ARG_INT, &opt_seed, "Random seed (1)", "N" },
    { "check", 'c', 0, G_OPTION_ARG_INT, &opt_check,
      "After each generation, play the best against the starting weights "
      "this many games; --out then keeps the best checked weights", "N" },
    { "baseline", 0, 0, G_OPTION_ARG_FILENAME, &opt_baseline,
      "Weights the --check games are played against (the starting weights)", "FILE" },
    { "fix", 'f', 0, G_OPTION_ARG_STRING_ARRAY, &opt_fix,
      "Keep this weight at this value, like extension=25 (repeatable)", "KEY=VALUE" },
    { "routes", 0, 0, G_OPTION_ARG_FILENAME, &opt_routes,
      "Append every game's turns to this file (for stats)", "FILE" },
    { NULL },
  };
  GOptionContext *ctx = g_option_context_new("- evolve planner weights");
  g_option_context_set_description(ctx,
    "Each generation every individual plays --rounds games against others\n"
    "from the population.  Fitness is the win rate (shared wins split), with\n"
    "rubies as a small tie-breaker.  The best quarter survives; the rest are\n"
    "replaced by mutated crossovers of the better half.\n");
  g_option_context_add_main_entries(ctx, entries, NULL);
  GError *err = NULL;
  if (!g_option_context_parse(ctx, &argc, &argv, &err)) {
    g_printerr("%s\n", err->message);
    return 1;
  }
  g_option_context_free(ctx);
  if (opt_players < 2 || opt_players > 5 || opt_pop < opt_players) {
    g_printerr("Need 2-5 players and a population of at least that many.\n");
    return 1;
  }

  GRand *r = g_rand_new_with_seed(opt_seed);
  Weights start;
  if (opt_init) {
    if (!weights_load(&start, opt_init, &err)) {
      g_printerr("%s\n", err->message);
      return 1;
    }
  } else {
    weights_default(&start);
  }
  if (!parse_fixes(&err)) {
    g_printerr("%s\n", err->message);
    return 1;
  }
  Weights base_w = start;
  if (opt_baseline && !weights_load(&base_w, opt_baseline, &err)) {
    g_printerr("%s\n", err->message);
    return 1;
  }
  apply_fixes(&start);
  Individual *pop = g_new0(Individual, opt_pop);
  for (int i = 0; i < opt_pop; i++) {
    pop[i].w = start;
    if (i > 0)
      mutate(r, &pop[i].w, opt_sigma * 2);
    apply_fixes(&pop[i].w);
  }
  int threads = opt_threads > 0 ? opt_threads : (int) g_get_num_processors();
  int elite = MAX(2, opt_pop / 4);
  guint32 game_seed = opt_seed * 100003;
  if (!routes_open(opt_routes))
    return 1;
  Spec baseline = { .name = "baseline", .plan = TRUE, .w = base_w,
                    .cfg = { opt_depth, opt_beam, opt_budget } };
  double best_check = -1;

  for (int gen = 0; gen < opt_gens; gen++) {
    for (int i = 0; i < opt_pop; i++) {
      g_free(pop[i].spec.name);
      pop[i].spec.name = g_strdup_printf("g%d.%d", gen + 1, i);
      pop[i].spec.plan = TRUE;
      pop[i].spec.w = pop[i].w;
      pop[i].spec.cfg = (PlannerConfig){ opt_depth, opt_beam, opt_budget };
    }
    /* Seatings: shuffle the population and cut it into tables; individuals
     * left over fill the last table with random others. */
    GPtrArray *jobs = g_ptr_array_new();
    int *order = g_new(int, opt_pop);
    for (int round = 0; round < opt_rounds; round++) {
      for (int i = 0; i < opt_pop; i++)
        order[i] = i;
      for (int i = opt_pop - 1; i > 0; i--) {
        int j = g_rand_int_range(r, 0, i + 1), t = order[i];
        order[i] = order[j];
        order[j] = t;
      }
      for (int start_i = 0; start_i < opt_pop; start_i += opt_players) {
        Job *job = g_new0(Job, 1);
        job->seed = game_seed++;
        job->table.n = opt_players;
        for (int s = 0; s < opt_players; s++) {
          int id = start_i + s < opt_pop ? order[start_i + s]
                                         : g_rand_int_range(r, 0, opt_pop);
          job->ids[s] = id;
          job->table.spec[s] = &pop[id].spec;
        }
        g_ptr_array_add(jobs, job);
      }
    }
    g_free(order);
    Stats *totals = g_new0(Stats, opt_pop);
    gint64 t0 = g_get_monotonic_time();
    run_jobs(jobs, totals, threads, TRUE);
    double secs = (g_get_monotonic_time() - t0) / 1e6;
    g_ptr_array_unref(jobs);

    double mean = 0;
    for (int i = 0; i < opt_pop; i++) {
      Stats *s = &totals[i];
      pop[i].fitness = s->games ? (s->wins + 0.01 * s->rubies) / s->games : 0;
      mean += pop[i].fitness;
    }
    g_free(totals);
    qsort(pop, opt_pop, sizeof *pop, (int (*)(const void *, const void *)) by_fitness);
    g_print("generation %3d  best %.3f  mean %.3f  (%.1f s)", gen + 1,
            pop[0].fitness, mean / opt_pop, secs);
    gboolean save = TRUE;
    if (opt_check > 0) {
      /* The population only competes with itself; this is the absolute
       * yardstick.  Fresh seeds every time, so no overfitting to them. */
      pop[0].spec.w = pop[0].w;
      double rate = check_against(&pop[0].spec, &baseline, opt_check, opt_players,
                                  0x5eed0000u + gen * opt_check, threads);
      save = rate > best_check;
      g_print("  vs baseline %.1f%% (fair %.1f%%)%s", 100 * rate, 100.0 / opt_players,
              save ? "  saved" : "");
      if (save)
        best_check = rate;
    }
    g_print("\n");
    if (save && !weights_save(&pop[0].w, opt_out, &err)) {
      g_printerr("%s\n", err->message);
      return 1;
    }

    /* Next generation: elites stay, the rest are children of the top half. */
    Individual *prev = g_memdup2(pop, sizeof *pop * opt_pop);
    for (int i = elite; i < opt_pop; i++) {
      const Weights *a = &prev[g_rand_int_range(r, 0, opt_pop / 2)].w;
      const Weights *b = &prev[g_rand_int_range(r, 0, opt_pop / 2)].w;
      for (int k = 0; k < weights_count(); k++)
        pop[i].w.v[k] = g_rand_boolean(r) ? a->v[k] : b->v[k];
      mutate(r, &pop[i].w, opt_sigma);
      apply_fixes(&pop[i].w);
    }
    g_free(prev);
  }
  g_print("Best weights written to %s\n", opt_out);
  routes_close();
  g_rand_free(r);
  for (int i = 0; i < opt_pop; i++)
    g_free(pop[i].spec.name);
  g_free(pop);
  return 0;
}

/* ------------------------------------------------------------------ */
/* weights                                                              */

static int
cmd_weights(int argc, char **argv)
{
  if (argc < 2) {
    g_printerr("Usage: constantinopel-lab weights FILE...\n"
               "Shows each weight next to its default; * marks a change of more\n"
               "than 25%% in the first file.\n");
    return 1;
  }
  int nf = argc - 1;
  Weights def, *w = g_new(Weights, nf);
  weights_default(&def);
  for (int f = 0; f < nf; f++) {
    GError *err = NULL;
    if (!weights_load(&w[f], argv[f + 1], &err)) {
      g_printerr("%s\n", err->message);
      return 1;
    }
  }
  g_print("%-28s %9s", "weight", "default");
  for (int f = 0; f < nf; f++) {
    char *base = g_path_get_basename(argv[f + 1]);
    g_print(" %12.12s", base);
    g_free(base);
  }
  g_print("\n");
  for (int i = 0; i < weights_count(); i++) {
    double d = def.v[i], v = w[0].v[i];
    gboolean changed = fabs(v - d) > 0.25 * MAX(fabs(d), 0.1);
    g_print("%-28s %9.3f", weights_name(i), d);
    for (int f = 0; f < nf; f++)
      g_print(" %12.3f", w[f].v[i]);
    g_print("%s\n", changed ? "  *" : "");
  }
  g_free(w);
  return 0;
}

int
main(int argc, char **argv)
{
  if (argc >= 2 && strcmp(argv[1], "match") == 0)
    return cmd_match(argc - 1, argv + 1);
  if (argc >= 2 && strcmp(argv[1], "evolve") == 0)
    return cmd_evolve(argc - 1, argv + 1);
  if (argc >= 2 && strcmp(argv[1], "stats") == 0)
    return cmd_stats(argc - 1, argv + 1);
  if (argc >= 2 && strcmp(argv[1], "weights") == 0)
    return cmd_weights(argc - 1, argv + 1);
  g_printerr("Usage: %s match|evolve|stats|weights [--help] ...\n", argv[0]);
  return 1;
}
