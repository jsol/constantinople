/* Statistics over routes saved by "match --routes" / "evolve --routes".
 *
 * A routes file has one JSON object per game:
 *
 *   {"seed", "finished", "rounds", "board": [20 locations, row by row],
 *    "players": [{"bot", "won", "rubies", "coins"}, ...],
 *    "turns": [[seat, round, loc, guild, [actions], [ruby sources],
 *               coins, rubies], ...]}
 *
 * loc is where the merchant moved (0: it did not move), guild the Guild card
 * played instead of moving (-1: none), actions the locations whose action
 * was carried out that turn, ruby sources the location of every ruby gained,
 * tiles (newer files only) the player's tiles after the turn as GAME_TILE_*
 * bits.
 *
 * Every player in every game is one sample; winners are compared with the
 * others.  Shared wins count as wins. */
#include "lab/stats.h"

#include "engine/game.h"

#include <json-glib/json-glib.h>
#include <stdlib.h>
#include <string.h>

#define NLOC 20
#define NCARD 20
#define MAXR 6
#define NTILE 6

static const char *const tile_names[NTILE] = {
  "red (Small Mosque)", "green (Small Mosque)", "yellow (Great Mosque)",
  "blue (Great Mosque)", "movement (Tavern)", "encounter (Tavern)",
};

static const char *const shorts[NLOC + 1] = {
  "-", "Wainwright", "Fabric", "Spice", "Fruit", "Post", "Caravansery",
  "Fountain", "BlackMkt", "TeaHouse", "SmallMkt", "LargeMkt", "Police",
  "Palace", "SmMosque", "GrMosque", "Gemstone", "Roasting", "GuildHall",
  "Tavern", "CoffeeHse",
};

typedef struct {
  int n;
  double rubies, coins, turns;
  double visits[NLOC + 1], acted[NLOC + 1], ruby_from[NLOC + 1], guild[NCARD];
  double pace_sum[MAXR + 1];
  int pace_n[MAXR + 1];
} Group;

typedef struct {
  int n, wins;
} Count;

typedef struct {
  int games, unfinished;
  GArray *rounds; /* int, finished games */
  Group grp[2];   /* 0: winners, 1: others */
  Count used[NLOC + 1], unused[NLOC + 1];   /* got a ruby there or not */
  Count main_src[NLOC + 1];                 /* where most rubies came from */
  Count card[NCARD];                        /* played the Guild card */
  Count first[NLOC + 1];                    /* first move */
  Count seat[GAME_MAX_PLAYERS];
  /* Tiles; only from files that record them. */
  int tile_samples;
  Count tile_have[NTILE], tile_not[NTILE];
  Count tile_when[NTILE][3];                /* by round 8, 9-16, later */
  Count tile_rank[NTILE][4];                /* 1st..4th player to take it */
  double tile_round_sum[2][NTILE];          /* winners, others */
  int tile_round_n[2][NTILE];
  Count great[4];                           /* none, yellow, blue, both */
  GHashTable *mixes;   /* winners' ruby mix -> count */
  GHashTable *bots;    /* bot name -> Count* */
  int shown;
} Totals;

static char *opt_bot = NULL;
static int opt_skip = 0;
static int opt_show = 0;
static int opt_top = 12;

static void
count(Count *c, gboolean won)
{
  c->n++;
  c->wins += won;
}

static double
pct(int a, int b)
{
  return b ? 100.0 * a / b : 0;
}

/* ------------------------------------------------------------------ */

static void
show_route(JsonObject *game, int seat, JsonArray *turns)
{
  JsonArray *players = json_object_get_array_member(game, "players");
  JsonObject *p = json_array_get_object_element(players, seat);
  g_print("seed %" G_GINT64_FORMAT ", %d rounds: %s wins (seat %d) with %d rubies, %d coins\n",
          json_object_get_int_member(game, "seed"),
          (int) json_object_get_int_member(game, "rounds"),
          json_object_get_string_member(p, "bot"), seat + 1,
          (int) json_object_get_int_member(p, "rubies"),
          (int) json_object_get_int_member(p, "coins"));
  GString *line = g_string_new("  ");
  for (guint i = 0; i < json_array_get_length(turns); i++) {
    JsonArray *t = json_array_get_array_element(turns, i);
    if (json_array_get_int_element(t, 0) != seat)
      continue;
    int loc = json_array_get_int_element(t, 2);
    int guild = json_array_get_int_element(t, 3);
    JsonArray *acts = json_array_get_array_element(t, 4);
    JsonArray *rub = json_array_get_array_element(t, 5);
    gboolean acted = FALSE;
    for (guint k = 0; k < json_array_get_length(acts); k++)
      if (json_array_get_int_element(acts, k) == loc)
        acted = TRUE;
    GString *tok = g_string_new(NULL);
    if (guild >= 0)
      g_string_append_printf(tok, "[%s]%s", game_guild_name(guild), loc ? " " : "");
    if (loc)
      g_string_append_printf(tok, "%s%s", acted ? "" : "~", shorts[loc]);
    for (guint k = 0; k < json_array_get_length(rub); k++) {
      int r = json_array_get_int_element(rub, k);
      g_string_append(tok, "*");
      if (r != loc && r >= 1 && r <= NLOC)
        g_string_append_printf(tok, "(%s)", shorts[r]);
    }
    if (line->len + tok->len > 100) {
      g_print("%s\n", line->str);
      g_string_assign(line, "  ");
    }
    g_string_append_printf(line, "%s  ", tok->str);
    g_string_free(tok, TRUE);
  }
  g_print("%s\n\n", line->str);
  g_string_free(line, TRUE);
}

static void
add_game(Totals *T, JsonObject *game)
{
  T->games++;
  if (T->games <= opt_skip)
    return;
  if (!json_object_get_boolean_member_with_default(game, "finished", FALSE)) {
    T->unfinished++;
    return;
  }
  int rounds = json_object_get_int_member(game, "rounds");
  g_array_append_val(T->rounds, rounds);
  JsonArray *players = json_object_get_array_member(game, "players");
  JsonArray *turns = json_object_get_array_member(game, "turns");
  int np = json_array_get_length(players);
  if (np > GAME_MAX_PLAYERS)
    return;

  /* Per player of this game. */
  int visits[GAME_MAX_PLAYERS][NLOC + 1] = { 0 }, acted[GAME_MAX_PLAYERS][NLOC + 1] = { 0 };
  int from[GAME_MAX_PLAYERS][NLOC + 1] = { 0 }, cards[GAME_MAX_PLAYERS][NCARD] = { 0 };
  int nturns[GAME_MAX_PLAYERS] = { 0 }, first[GAME_MAX_PLAYERS] = { 0 };
  int pace[GAME_MAX_PLAYERS][MAXR + 1] = { 0 };
  int got[GAME_MAX_PLAYERS] = { 0 };
  /* Round each tile was taken (0: never) and how many took it before. */
  int tile_round[GAME_MAX_PLAYERS][NTILE] = { { 0 } };
  int tile_rank[GAME_MAX_PLAYERS][NTILE] = { { 0 } };
  int takers[NTILE] = { 0 };
  gboolean has_tiles = FALSE;
  for (guint i = 0; i < json_array_get_length(turns); i++) {
    JsonArray *t = json_array_get_array_element(turns, i);
    int s = json_array_get_int_element(t, 0);
    int round = json_array_get_int_element(t, 1);
    int loc = json_array_get_int_element(t, 2);
    int guild = json_array_get_int_element(t, 3);
    if (s < 0 || s >= np)
      continue;
    nturns[s]++;
    if (loc >= 1 && loc <= NLOC) {
      visits[s][loc]++;
      if (!first[s])
        first[s] = loc;
    }
    if (guild >= 0 && guild < NCARD)
      cards[s][guild]++;
    JsonArray *acts = json_array_get_array_element(t, 4);
    for (guint k = 0; k < json_array_get_length(acts); k++) {
      int a = json_array_get_int_element(acts, k);
      if (a == loc && a >= 1 && a <= NLOC)
        acted[s][a]++;
    }
    if (json_array_get_length(t) > 8) {
      has_tiles = TRUE;
      guint tiles = json_array_get_int_element(t, 8);
      for (int k = 0; k < NTILE; k++)
        if ((tiles & (1u << k)) && !tile_round[s][k]) {
          tile_round[s][k] = round + 1;
          tile_rank[s][k] = ++takers[k];
        }
    }
    JsonArray *rub = json_array_get_array_element(t, 5);
    for (guint k = 0; k < json_array_get_length(rub); k++) {
      int r = json_array_get_int_element(rub, k);
      if (r >= 1 && r <= NLOC)
        from[s][r]++;
      if (++got[s] <= MAXR)
        pace[s][got[s]] = round + 1;
    }
  }

  guint winners = 0;
  for (int s = 0; s < np; s++) {
    JsonObject *p = json_array_get_object_element(players, s);
    if (json_object_get_boolean_member_with_default(p, "won", FALSE))
      winners |= 1u << s;
  }
  for (int s = 0; s < np; s++) {
    JsonObject *p = json_array_get_object_element(players, s);
    const char *bot = json_object_get_string_member_with_default(p, "bot", "?");
    if (opt_bot && !strstr(bot, opt_bot))
      continue;
    gboolean won = (winners >> s) & 1;
    if (won && T->shown < opt_show) {
      T->shown++;
      show_route(game, s, turns);
    }
    Group *g = &T->grp[won ? 0 : 1];
    g->n++;
    g->rubies += json_object_get_int_member(p, "rubies");
    g->coins += json_object_get_int_member(p, "coins");
    g->turns += nturns[s];
    int best = 0;
    for (int l = 1; l <= NLOC; l++) {
      g->visits[l] += visits[s][l];
      g->acted[l] += acted[s][l];
      g->ruby_from[l] += from[s][l];
      count(from[s][l] ? &T->used[l] : &T->unused[l], won);
      if (from[s][l] > from[s][best])
        best = l;
    }
    if (best)
      count(&T->main_src[best], won);
    for (int c = 0; c < NCARD; c++) {
      g->guild[c] += cards[s][c];
      if (cards[s][c])
        count(&T->card[c], won);
    }
    for (int k = 1; k <= MAXR; k++)
      if (pace[s][k]) {
        g->pace_sum[k] += pace[s][k];
        g->pace_n[k]++;
      }
    if (first[s])
      count(&T->first[first[s]], won);
    if (has_tiles) {
      T->tile_samples++;
      for (int k = 0; k < NTILE; k++) {
        int r = tile_round[s][k];
        count(r ? &T->tile_have[k] : &T->tile_not[k], won);
        if (!r)
          continue;
        count(&T->tile_when[k][r <= 8 ? 0 : r <= 16 ? 1 : 2], won);
        count(&T->tile_rank[k][MIN(tile_rank[s][k], 4) - 1], won);
        T->tile_round_sum[won ? 0 : 1][k] += r;
        T->tile_round_n[won ? 0 : 1][k]++;
      }
      count(&T->great[(tile_round[s][2] ? 1 : 0) + (tile_round[s][3] ? 2 : 0)], won);
    }
    count(&T->seat[s], won);
    Count *bc = g_hash_table_lookup(T->bots, bot);
    if (!bc) {
      bc = g_new0(Count, 1);
      g_hash_table_insert(T->bots, g_strdup(bot), bc);
    }
    count(bc, won);
    if (won) {
      GString *mix = g_string_new(NULL);
      for (int l = 1; l <= NLOC; l++)
        if (from[s][l]) {
          g_string_append_printf(mix, "%s%s", mix->len ? " " : "", shorts[l]);
          if (from[s][l] > 1)
            g_string_append_printf(mix, "x%d", from[s][l]);
        }
      int *n = g_hash_table_lookup(T->mixes, mix->str);
      if (!n) {
        n = g_new0(int, 1);
        g_hash_table_insert(T->mixes, g_strdup(mix->str), n);
      }
      (*n)++;
      g_string_free(mix, TRUE);
    }
  }
}

static gboolean
read_file(Totals *T, const char *path)
{
  GError *err = NULL;
  GIOChannel *ch = g_io_channel_new_file(path, "r", &err);
  if (!ch) {
    g_printerr("%s\n", err->message);
    g_error_free(err);
    return FALSE;
  }
  JsonParser *parser = json_parser_new();
  char *line;
  gsize len;
  int lineno = 0;
  while (g_io_channel_read_line(ch, &line, &len, NULL, NULL) == G_IO_STATUS_NORMAL) {
    lineno++;
    if (len > 1 && json_parser_load_from_data(parser, line, len, NULL) &&
        JSON_NODE_HOLDS_OBJECT(json_parser_get_root(parser)))
      add_game(T, json_node_get_object(json_parser_get_root(parser)));
    else if (len > 1)
      g_printerr("%s:%d: not a game, skipped\n", path, lineno);
    g_free(line);
  }
  g_object_unref(parser);
  g_io_channel_unref(ch);
  return TRUE;
}

/* ------------------------------------------------------------------ */
/* Report                                                               */

static int
cmp_int(const void *a, const void *b)
{
  return *(const int *) a - *(const int *) b;
}

typedef struct {
  const char *key;
  double v;
} Row;

static int
cmp_row(const void *a, const void *b)
{
  const Row *x = a, *y = b;
  return x->v < y->v ? 1 : x->v > y->v ? -1 : strcmp(x->key, y->key);
}

static double
per(const Group *g, double v)
{
  return g->n ? v / g->n : 0;
}

static void
report(Totals *T)
{
  Group *W = &T->grp[0], *O = &T->grp[1];
  int players = W->n + O->n;
  int finished = T->rounds->len;
  g_print("== Overview\n");
  g_print("%d games read", T->games);
  if (opt_skip)
    g_print(", first %d skipped", MIN(opt_skip, T->games));
  g_print(", %d finished, %d hit the round limit\n", finished, T->unfinished);
  if (!finished || !players)
    return;
  g_array_sort(T->rounds, cmp_int);
  double rsum = 0;
  for (int i = 0; i < finished; i++)
    rsum += g_array_index(T->rounds, int, i);
  g_print("rounds: mean %.1f, median %d, range %d-%d\n", rsum / finished,
          g_array_index(T->rounds, int, finished / 2), g_array_index(T->rounds, int, 0),
          g_array_index(T->rounds, int, finished - 1));
  g_print("%d player samples%s%s%s: %d wins (%.1f%%)\n", players,
          opt_bot ? " of bots matching \"" : "", opt_bot ? opt_bot : "", opt_bot ? "\"" : "",
          W->n, pct(W->n, players));
  g_print("%-22s %10s %10s\n", "per player and game", "winners", "others");
  g_print("%-22s %10.2f %10.2f\n", "rubies", per(W, W->rubies), per(O, O->rubies));
  g_print("%-22s %10.1f %10.1f\n", "coins at the end", per(W, W->coins), per(O, O->coins));
  g_print("%-22s %10.1f %10.1f\n", "turns", per(W, W->turns), per(O, O->turns));
  /* Extensions: the Wainwright action, or the free-extension Guild card. */
  int wheel = -1;
  for (int c = 0; c < NCARD; c++)
    if (strstr(game_guild_name(c), "wheelbarrow"))
      wheel = c;
  g_print("%-22s %10.2f %10.2f\n", "wheelbarrow ext.",
          per(W, W->acted[1] + (wheel >= 0 ? W->guild[wheel] : 0)),
          per(O, O->acted[1] + (wheel >= 0 ? O->guild[wheel] : 0)));

  g_print("\n== Win rate by seat (seat 1 starts)\n");
  for (int s = 0; s < GAME_MAX_PLAYERS; s++)
    if (T->seat[s].n)
      g_print("seat %d  %6.1f%%  (%d)\n", s + 1, pct(T->seat[s].wins, T->seat[s].n),
              T->seat[s].n);

  if (g_hash_table_size(T->bots) > 1 && g_hash_table_size(T->bots) <= 40) {
    g_print("\n== Win rate by bot\n");
    GHashTableIter it;
    gpointer k, v;
    g_hash_table_iter_init(&it, T->bots);
    while (g_hash_table_iter_next(&it, &k, &v)) {
      Count *c = v;
      g_print("%-28s %6.1f%%  (%d)\n", (char *) k, pct(c->wins, c->n), c->n);
    }
  }

  g_print("\n== Where the rubies come from\n");
  g_print("%-12s %9s %9s %11s %11s %10s %10s\n", "source", "winners", "others",
          "win% used", "win% not", "main src", "win% main");
  for (int l = 1; l <= NLOC; l++) {
    if (!W->ruby_from[l] && !O->ruby_from[l])
      continue;
    g_print("%-12s %9.2f %9.2f %10.1f%% %10.1f%% %9.1f%% %9.1f%%\n", shorts[l],
            per(W, W->ruby_from[l]), per(O, O->ruby_from[l]),
            pct(T->used[l].wins, T->used[l].n), pct(T->unused[l].wins, T->unused[l].n),
            pct(T->main_src[l].n, players), pct(T->main_src[l].wins, T->main_src[l].n));
  }
  g_print("(rubies per player and game; \"used\": got at least one there; \"main src\":\n"
          " share of players whose largest source it was, and their win rate)\n");

  g_print("\n== Pace: mean round of the k-th ruby\n%-6s", "ruby");
  for (int k = 1; k <= MAXR; k++)
    g_print(" %6d", k);
  for (int gi = 0; gi < 2; gi++) {
    Group *g = &T->grp[gi];
    g_print("\n%-6s", gi ? "others" : "wins");
    for (int k = 1; k <= MAXR; k++)
      if (g->pace_n[k])
        g_print(" %6.1f", g->pace_sum[k] / g->pace_n[k]);
      else
        g_print(" %6s", "-");
  }
  g_print("\n");

  g_print("\n== Visits per player and game (sorted by winners / others)\n");
  g_print("%-12s %9s %9s %7s %10s\n", "location", "winners", "others", "ratio",
          "acted %");
  Row rows[NLOC];
  int nr = 0;
  for (int l = 1; l <= NLOC; l++) {
    double w = per(W, W->visits[l]), o = per(O, O->visits[l]);
    rows[nr++] = (Row){ shorts[l], o > 0 ? w / o : (w > 0 ? 99 : 0) };
  }
  qsort(rows, nr, sizeof *rows, cmp_row);
  for (int i = 0; i < nr; i++) {
    int l = 1;
    while (strcmp(shorts[l], rows[i].key))
      l++;
    double all = W->visits[l] + O->visits[l];
    g_print("%-12s %9.2f %9.2f %7.2f %9.0f%%\n", shorts[l], per(W, W->visits[l]),
            per(O, O->visits[l]), rows[i].v,
            all ? 100.0 * (W->acted[l] + O->acted[l]) / all : 0);
  }

  g_print("\n== Guild cards played instead of moving\n");
  g_print("%-38s %9s %9s %11s\n", "card", "winners", "others", "win% played");
  for (int c = 0; c < NCARD; c++)
    if (T->card[c].n)
      g_print("%-38s %9.2f %9.2f %10.1f%%\n", game_guild_name(c), per(W, W->guild[c]),
              per(O, O->guild[c]), pct(T->card[c].wins, T->card[c].n));

  g_print("\n== First move\n");
  g_print("%-12s %8s %9s\n", "location", "share", "win%");
  for (int l = 1; l <= NLOC; l++)
    if (T->first[l].n)
      g_print("%-12s %7.1f%% %8.1f%%\n", shorts[l], pct(T->first[l].n, players),
              pct(T->first[l].wins, T->first[l].n));

  if (T->tile_samples) {
    g_print("\n== Tiles (win%% = win rate of the players in that group)\n");
    g_print("%-22s %7s %8s %8s %9s %9s\n", "tile", "got it", "win% got", "win% not",
            "round win", "round oth");
    for (int k = 0; k < NTILE; k++) {
      int have = T->tile_have[k].n;
      g_print("%-22s %6.1f%% %7.1f%% %7.1f%%", tile_names[k], pct(have, T->tile_samples),
              pct(T->tile_have[k].wins, have), pct(T->tile_not[k].wins, T->tile_not[k].n));
      for (int gi = 0; gi < 2; gi++)
        if (T->tile_round_n[gi][k])
          g_print(" %9.1f", T->tile_round_sum[gi][k] / T->tile_round_n[gi][k]);
        else
          g_print(" %9s", "-");
      g_print("\n");
    }
    g_print("\nwin%% by when the tile was taken, and by how many took it before\n");
    g_print("%-22s %9s %9s %9s   %7s %7s %7s %7s\n", "tile", "round 1-8", "9-16", "17+",
            "1st", "2nd", "3rd", "4th");
    for (int k = 0; k < NTILE; k++) {
      g_print("%-22s", tile_names[k]);
      for (int w = 0; w < 3; w++)
        if (T->tile_when[k][w].n)
          g_print(" %5.1f%%%-3s", pct(T->tile_when[k][w].wins, T->tile_when[k][w].n), "");
        else
          g_print(" %9s", "-");
      g_print("  ");
      for (int r = 0; r < 4; r++)
        if (T->tile_rank[k][r].n)
          g_print(" %6.1f%%", pct(T->tile_rank[k][r].wins, T->tile_rank[k][r].n));
        else
          g_print(" %7s", "-");
      g_print("\n");
    }
    static const char *const combos[4] = { "no Great Mosque tile", "yellow only",
                                            "blue only", "yellow and blue" };
    g_print("\n%-22s %8s %8s\n", "Great Mosque", "share", "win%");
    for (int c = 0; c < 4; c++)
      g_print("%-22s %7.1f%% %7.1f%%\n", combos[c], pct(T->great[c].n, T->tile_samples),
              pct(T->great[c].wins, T->great[c].n));
  }

  g_print("\n== Most common winning ruby mixes\n");
  GHashTableIter it;
  gpointer k, v;
  int nm = g_hash_table_size(T->mixes), i = 0;
  Row *mix = g_new(Row, nm);
  g_hash_table_iter_init(&it, T->mixes);
  while (g_hash_table_iter_next(&it, &k, &v))
    mix[i++] = (Row){ k, *(int *) v };
  qsort(mix, nm, sizeof *mix, cmp_row);
  for (i = 0; i < nm && i < opt_top; i++)
    g_print("%5.1f%%  %s\n", 100.0 * mix[i].v / W->n, mix[i].key);
  g_print("(%d different mixes among %d wins)\n", nm, W->n);
  g_free(mix);
}

int
cmd_stats(int argc, char **argv)
{
  GOptionEntry entries[] = {
    { "bot", 'b', 0, G_OPTION_ARG_STRING, &opt_bot,
      "Only count players whose bot name contains this", "TEXT" },
    { "skip", 0, 0, G_OPTION_ARG_INT, &opt_skip,
      "Skip the first N games (e.g. early generations)", "N" },
    { "show", 0, 0, G_OPTION_ARG_INT, &opt_show, "Print the first N winning routes", "N" },
    { "top", 0, 0, G_OPTION_ARG_INT, &opt_top, "Ruby mixes to list (12)", "N" },
    { NULL },
  };
  GOptionContext *ctx = g_option_context_new("ROUTES... - statistics over saved routes");
  g_option_context_set_description(ctx,
    "ROUTES files come from \"match --routes\" or \"evolve --routes\".\n"
    "In --show, ~ marks a move without the location action, * a ruby (with\n"
    "its source when that is not where the merchant went) and [...] a Guild\n"
    "card played instead of moving.\n");
  g_option_context_add_main_entries(ctx, entries, NULL);
  GError *err = NULL;
  if (!g_option_context_parse(ctx, &argc, &argv, &err)) {
    g_printerr("%s\n", err->message);
    return 1;
  }
  g_option_context_free(ctx);
  if (argc < 2) {
    g_printerr("Give at least one routes file.\n");
    return 1;
  }
  Totals T = { 0 };
  T.rounds = g_array_new(FALSE, FALSE, sizeof(int));
  T.mixes = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
  T.bots = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
  for (int i = 1; i < argc; i++)
    if (!read_file(&T, argv[i]))
      return 1;
  report(&T);
  g_array_unref(T.rounds);
  g_hash_table_unref(T.mixes);
  g_hash_table_unref(T.bots);
  return 0;
}
