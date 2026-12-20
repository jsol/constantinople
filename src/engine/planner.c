/* The look-ahead planner: preference weights and a beam search over
 * replayed simulations.  See planner.h. */
#include "engine/planner.h"
#include "engine/game-private.h"

#include <setjmp.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* Weights                                                              */

enum {
  W_RUBY,
  W_COIN,
  W_COFFEE,
  W_RED,
  W_GREEN,
  W_YELLOW,
  W_BLUE,
  W_EXTENSION,
  W_TILE_RED,
  W_TILE_GREEN,
  W_TILE_YELLOW,
  W_TILE_BLUE,
  W_TILE_MOVEMENT,
  W_TILE_ENCOUNTER,
  W_ASSISTANT,
  W_COUSIN_HOME,
  W_TEA_HOUSE,
  W_BLACK_MARKET,
  W_BLUE_ROLL,
  W_DICE_RESOURCES,
  W_TEA_HOUSE_RED,
  W_BLACK_MARKET_RED,
  W_CARAVAN_UNKNOWN,
  W_GUILD_UNKNOWN,
  W_CARAVAN0,
  W_GUILD0 = W_CARAVAN0 + NCARAVAN,
  NW = W_GUILD0 + NGUILD
};

G_STATIC_ASSERT(NW <= WEIGHTS_MAX);

static const char *const base_names[W_CARAVAN0] = {
  "ruby", "coin", "coffee", "red", "green", "yellow", "blue", "extension",
  "tile_red", "tile_green", "tile_yellow", "tile_blue", "tile_movement",
  "tile_encounter", "assistant", "cousin_home", "tea_house", "black_market",
  "blue_roll", "dice_resources", "tea_house_red", "black_market_red",
  "caravan_unknown", "guild_unknown",
};

static const char *const caravan_slugs[NCARAVAN] = {
  [C_GOOD] = "caravan_good",
  [C_COINS5] = "caravan_coins5",
  [C_REDO_PALACE] = "caravan_redo_palace",
  [C_REDO_POST] = "caravan_redo_post",
  [C_COUSIN] = "caravan_cousin",
  [C_MOVE0] = "caravan_move0",
  [C_MOVE34] = "caravan_move34",
  [C_RETURN_ASSISTANT] = "caravan_return_assistant",
  [C_ANY_MARKET] = "caravan_any_market",
  [C_COFFEE2] = "caravan_coffee2",
  [C_GUILD_FOR_COFFEE] = "caravan_guild_for_coffee",
  [C_REDO_GEMSTONE] = "caravan_redo_gemstone",
  [C_COFFEE_COINS] = "caravan_coffee_coins",
  [C_DICE_RESOURCES] = "caravan_dice_resources",
  [C_EXCHANGE] = "caravan_exchange",
  [C_DIE_SIX] = "caravan_die_six",
  [C_CORNER] = "caravan_corner",
  [C_REDO_WAINWRIGHT] = "caravan_redo_wainwright",
  [C_REDO_COFFEE_HOUSE] = "caravan_redo_coffee_house",
};

static const char *const guild_slugs[NGUILD] = {
  [G_WHEELBARROW] = "guild_wheelbarrow",
  [G_MAX_RED] = "guild_max_red",
  [G_MAX_YELLOW] = "guild_max_yellow",
  [G_MAX_GREEN] = "guild_max_green",
  [G_COINS_GOODS] = "guild_coins_goods",
  [G_CARAVAN3] = "guild_caravan3",
  [G_FOUNTAIN_TURN] = "guild_fountain_turn",
  [G_BLACK_MARKET] = "guild_black_market",
  [G_TEA_HOUSE] = "guild_tea_house",
  [G_SELL15] = "guild_sell15",
  [G_SELL20] = "guild_sell20",
  [G_LOCATION] = "guild_location",
  [G_PALACE] = "guild_palace",
  [G_SMALL_MOSQUE] = "guild_small_mosque",
  [G_GREAT_MOSQUE] = "guild_great_mosque",
  [G_GEMSTONE] = "guild_gemstone",
  [G_COFFEE5] = "guild_coffee5",
  [G_COFFEE_GUILD] = "guild_coffee_guild",
  [G_TAVERN] = "guild_tavern",
  [G_COFFEE_HOUSE] = "guild_coffee_house",
};

int
weights_count(void)
{
  return NW;
}

const char *
weights_name(int i)
{
  g_return_val_if_fail(i >= 0 && i < NW, NULL);
  if (i < W_CARAVAN0)
    return base_names[i];
  if (i < W_GUILD0)
    return caravan_slugs[i - W_CARAVAN0];
  return guild_slugs[i - W_GUILD0];
}

/* A hand-made starting point, in coins. */
void
weights_default(Weights *w)
{
  static const double base[W_CARAVAN0] = {
    [W_RUBY] = 40, [W_COIN] = 1, [W_COFFEE] = 1.2,
    [W_RED] = 1.5, [W_GREEN] = 1.5, [W_YELLOW] = 1.5, [W_BLUE] = 2.5,
    [W_EXTENSION] = 6,
    [W_TILE_RED] = 3, [W_TILE_GREEN] = 4, [W_TILE_YELLOW] = 4,
    [W_TILE_BLUE] = 8, [W_TILE_MOVEMENT] = 3, [W_TILE_ENCOUNTER] = 2,
    [W_ASSISTANT] = 1.5, [W_COUSIN_HOME] = 1,
    [W_TEA_HOUSE] = 6, [W_BLACK_MARKET] = 4, [W_BLUE_ROLL] = 4,
    [W_DICE_RESOURCES] = 4, [W_CARAVAN_UNKNOWN] = 3, [W_GUILD_UNKNOWN] = 5,
    /* The red tile's better rolls: tea_house * 7.12 / 4.92, and
     * black_market + 0.69 more blue goods at 2.5. */
    [W_TEA_HOUSE_RED] = 8.7, [W_BLACK_MARKET_RED] = 5.7,
  };
  memset(w, 0, sizeof *w);
  memcpy(w->v, base, sizeof base);
  for (int t = 0; t < NCARAVAN; t++)
    w->v[W_CARAVAN0 + t] = 3;
  for (int t = 0; t < NGUILD; t++)
    w->v[W_GUILD0 + t] = 5;
  w->v[W_CARAVAN0 + C_COINS5] = 5;
  w->v[W_CARAVAN0 + C_GOOD] = 2;
}

gboolean
weights_load(Weights *w, const char *path, GError **error)
{
  GKeyFile *kf = g_key_file_new();
  if (!g_key_file_load_from_file(kf, path, G_KEY_FILE_NONE, error)) {
    g_key_file_free(kf);
    return FALSE;
  }
  weights_default(w);
  for (int i = 0; i < NW; i++) {
    GError *e = NULL;
    double v = g_key_file_get_double(kf, "weights", weights_name(i), &e);
    if (!e)
      w->v[i] = v;
    else if (!g_error_matches(e, G_KEY_FILE_ERROR, G_KEY_FILE_ERROR_KEY_NOT_FOUND) &&
             !g_error_matches(e, G_KEY_FILE_ERROR, G_KEY_FILE_ERROR_GROUP_NOT_FOUND)) {
      g_propagate_prefixed_error(error, e, "%s: ", weights_name(i));
      g_key_file_free(kf);
      return FALSE;
    }
    g_clear_error(&e);
  }
  g_key_file_free(kf);
  return TRUE;
}

char *
weights_to_data(const Weights *w)
{
  GKeyFile *kf = g_key_file_new();
  for (int i = 0; i < NW; i++) {
    char buf[G_ASCII_DTOSTR_BUF_SIZE];
    g_ascii_formatd(buf, sizeof buf, "%.4f", w->v[i]);
    g_key_file_set_value(kf, "weights", weights_name(i), buf);
  }
  char *data = g_key_file_to_data(kf, NULL, NULL);
  g_key_file_free(kf);
  return data;
}

gboolean
weights_save(const Weights *w, const char *path, GError **error)
{
  char *data = weights_to_data(w);
  gboolean ok = g_file_set_contents(path, data, -1, error);
  g_free(data);
  return ok;
}

double
weights_eval(const Weights *W, Game *g, int seat)
{
  const double *w = W->v;
  Player *p = &g->p[seat];
  double s = w[W_RUBY] * p->rubies + w[W_COIN] * p->coins +
             w[W_COFFEE] * p->coffee + w[W_EXTENSION] * p->extensions;
  for (int k = 0; k < NGOODS; k++) {
    s += w[W_RED + k] * p->goods[k];
    if (p->tiles & TILE(k))
      s += w[W_TILE_RED + k];
  }
  if (p->tiles & T_MOVEMENT)
    s += w[W_TILE_MOVEMENT];
  if (p->tiles & T_ENCOUNTER)
    s += w[W_TILE_ENCOUNTER];
  for (int i = 0; i < g->nasst; i++)
    if (g->asst[i].loc == 0 && g->asst[i].holder == seat)
      s += w[W_ASSISTANT];
  if (p->cousin == L_POLICE)
    s += w[W_COUSIN_HOME];
  s += w[W_TEA_HOUSE] * g->ev_tea + w[W_BLACK_MARKET] * g->ev_black_market +
       w[W_BLUE_ROLL] * g->ev_blue_roll +
       w[W_DICE_RESOURCES] * g->ev_dice_resources +
       w[W_TEA_HOUSE_RED] * g->ev_tea_red + w[W_BLACK_MARKET_RED] * g->ev_black_market_red;
  for (guint i = 0; i < p->caravan->len; i++) {
    int t = g_array_index(p->caravan, int, i);
    s += t == C_UNKNOWN ? w[W_CARAVAN_UNKNOWN] : w[W_CARAVAN0 + t];
  }
  for (guint i = 0; i < p->guild->len; i++) {
    int t = g_array_index(p->guild, int, i);
    s += t == G_UNKNOWN ? w[W_GUILD_UNKNOWN] : w[W_GUILD0 + t];
  }
  return s;
}

/* ------------------------------------------------------------------ */
/* Simulations                                                          */

typedef enum { R_BRANCH, R_LEAF, R_ERROR } RunKind;

struct Planner {
  Weights w;
  PlannerConfig cfg;
  GRand *rng;
  guint64 sims;
  /* What the root prompt offers. */
  OptId root_ids[MAX_OPTS];
  int root_values[MAX_OPTS];
  /* The plan being followed. */
  guint64 cache_key;
  guint cache_prefix, cache_random;
  GArray *cache_line;  /* int */
  GArray *cache_sigs;  /* guint64 */
};

typedef struct {
  jmp_buf jb;
  Planner *pl;
  const int *script;
  guint prefix;
  const int *line;
  int line_len;
  guint pos;
  int turns;
  int asks;
  gboolean want_root;
  RunKind kind;
  int n;
  double eval;
  guint64 hash, sig;
} Run;

static G_NORETURN void
run_fail(Run *r)
{
  r->kind = R_ERROR;
  longjmp(r->jb, 1);
}

static int
sim_choose(Game *g, int seat, gpointer data)
{
  Run *r = data;
  if (++r->asks > 4000)
    run_fail(r);
  if (r->pos < r->prefix) {
    int c = r->script[r->pos++];
    if (c >= g->nopts)
      run_fail(r); /* the replay went somewhere else than the real game */
    return c;
  }
  g->fog = TRUE; /* the decision point: from here on randomness is unknown */
  int k = r->pos - r->prefix;
  if (k < r->line_len) {
    int c = r->line[k];
    r->pos++;
    if (c >= g->nopts)
      run_fail(r);
    return c;
  }
  r->kind = R_BRANCH;
  r->n = g->nopts;
  r->eval = weights_eval(&r->pl->w, g, seat);
  r->hash = game_sim_hash(g);
  r->sig = game_prompt_signature(g);
  if (r->want_root) {
    for (int i = 0; i < g->nopts; i++) {
      r->pl->root_ids[i] = g->o[i].id;
      r->pl->root_values[i] = g->o[i].value;
    }
  }
  longjmp(r->jb, 1);
}

static void
sim_turn_done(Game *g, int seat, gpointer data)
{
  Run *r = data;
  if (r->pos <= r->prefix)
    run_fail(r); /* the turn ended before reaching the decision point */
  if (++r->turns >= r->pl->cfg.depth) {
    r->kind = R_LEAF;
    r->eval = weights_eval(&r->pl->w, g, seat);
    longjmp(r->jb, 1);
  }
}

static const GameIO sim_io = { sim_choose, NULL, sim_turn_done };

static void
run_sim(Planner *pl, Game *ctx, Run *r, const int *line, int line_len,
        gboolean want_root)
{
  r->pl = pl;
  r->script = (const int *) ctx->choice_script->data;
  r->prefix = ctx->choice_script->len;
  r->line = line;
  r->line_len = line_len;
  r->pos = 0;
  r->turns = 0;
  r->asks = 0;
  r->want_root = want_root;
  r->kind = R_ERROR;

  Game *volatile g = game_clone(ctx);
  g->io = &sim_io;
  g->io_data = r;
  g->rand_pos = 0;
  g->fog = FALSE;
  pl->sims++;
  if (setjmp(r->jb) == 0) {
    game_run(g);
    r->kind = R_ERROR; /* not reached */
  }
  game_free(g);
}

/* ------------------------------------------------------------------ */
/* Search                                                               */

typedef struct {
  int *line;
  guint64 *sigs; /* sigs[k]: the prompt where line[k] is chosen */
  int len;
  int nsigs;
  int n;
  double eval;
  guint32 tiebreak;
} Node;

static void
node_free(gpointer data)
{
  Node *nd = data;
  if (!nd)
    return;
  g_free(nd->line);
  g_free(nd->sigs);
  g_free(nd);
}

static Node *
node_extend(const Node *parent, int choice, const guint64 *extra_sig)
{
  Node *nd = g_new0(Node, 1);
  nd->len = parent->len + 1;
  nd->line = g_new(int, nd->len);
  if (parent->len)
    memcpy(nd->line, parent->line, sizeof(int) * parent->len);
  nd->line[parent->len] = choice;
  nd->nsigs = parent->nsigs + (extra_sig ? 1 : 0);
  nd->sigs = g_new(guint64, nd->nsigs);
  memcpy(nd->sigs, parent->sigs, sizeof(guint64) * parent->nsigs);
  if (extra_sig)
    nd->sigs[parent->nsigs] = *extra_sig;
  return nd;
}

static Node *
node_copy(const Node *src)
{
  Node *nd = g_new0(Node, 1);
  *nd = *src;
  nd->line = g_memdup2(src->line, sizeof(int) * src->len);
  nd->sigs = g_memdup2(src->sigs, sizeof(guint64) * src->nsigs);
  return nd;
}

static gint
node_cmp(gconstpointer a, gconstpointer b)
{
  const Node *x = *(const Node *const *) a, *y = *(const Node *const *) b;
  if (x->eval != y->eval)
    return x->eval > y->eval ? -1 : 1;
  return x->tiebreak < y->tiebreak ? -1 : x->tiebreak > y->tiebreak;
}

Planner *
planner_new(const Weights *w, const PlannerConfig *config, guint32 seed)
{
  Planner *pl = g_new0(Planner, 1);
  pl->w = *w;
  pl->cfg = *config;
  if (pl->cfg.depth < 1)
    pl->cfg.depth = 1;
  pl->rng = g_rand_new_with_seed(seed);
  pl->cache_line = g_array_new(FALSE, FALSE, sizeof(int));
  pl->cache_sigs = g_array_new(FALSE, FALSE, sizeof(guint64));
  return pl;
}

void
planner_free(Planner *pl)
{
  if (!pl)
    return;
  g_rand_free(pl->rng);
  g_array_unref(pl->cache_line);
  g_array_unref(pl->cache_sigs);
  g_free(pl);
}

guint64
planner_simulations(Planner *pl)
{
  return pl->sims;
}

static gboolean
is_dice_prompt(Planner *pl, int n)
{
  for (int i = 0; i < n; i++)
    if (pl->root_ids[i] == O_NUMBER || pl->root_ids[i] == O_DICE_ACCEPT ||
        pl->root_ids[i] == O_DICE_MOD)
      return TRUE;
  return FALSE;
}

static int
best_value(Planner *pl, int n)
{
  int best = 0;
  for (int i = 1; i < n; i++)
    if (pl->root_values[i] > pl->root_values[best])
      best = i;
  return best;
}

static int
follow_cache(Planner *pl, Game *ctx, guint64 key, guint64 root_sig)
{
  if (pl->cache_line->len == 0 || key != pl->cache_key ||
      ctx->rand_script->len != pl->cache_random)
    return -1; /* a new turn, or something random happened since */
  guint len = ctx->choice_script->len;
  if (len < pl->cache_prefix)
    return -1;
  guint k = len - pl->cache_prefix;
  if (k >= pl->cache_line->len || k >= pl->cache_sigs->len)
    return -1;
  for (guint j = 0; j < k; j++)
    if (g_array_index(ctx->choice_script, int, pl->cache_prefix + j) !=
        g_array_index(pl->cache_line, int, j))
      return -1;
  if (g_array_index(pl->cache_sigs, guint64, k) != root_sig)
    return -1;
  return g_array_index(pl->cache_line, int, k);
}

int
planner_decide(Planner *pl, Game *ctx, int n)
{
  g_return_val_if_fail(ctx && ctx->sim && ctx->choice_script, -1);
  Run r;
  run_sim(pl, ctx, &r, NULL, 0, TRUE);
  if (r.kind != R_BRANCH || r.n != n)
    return -1;
  if (is_dice_prompt(pl, n))
    return best_value(pl, n); /* chance is not simulated: use the hints */

  guint64 key = game_sim_hash(ctx) ^ (guint64) ctx->planner_seat;
  int cached = follow_cache(pl, ctx, key, r.sig);
  if (cached >= 0 && cached < n)
    return cached;

  Node *root = g_new0(Node, 1);
  root->sigs = g_new(guint64, 1);
  root->sigs[0] = r.sig;
  root->nsigs = 1;
  root->n = r.n;
  root->eval = r.eval;

  GPtrArray *frontier = g_ptr_array_new_with_free_func(node_free);
  g_ptr_array_add(frontier, root);
  Node *best = NULL;         /* best finished line */
  Node *best_partial = NULL; /* fallback when the budget runs out */
  guint64 start = pl->sims;
  gboolean out_of_budget = FALSE;

  while (frontier->len > 0 && !out_of_budget) {
    GPtrArray *children = g_ptr_array_new_with_free_func(node_free);
    GHashTable *seen = g_hash_table_new_full(g_int64_hash, g_int64_equal,
                                             g_free, NULL);
    for (guint f = 0; f < frontier->len && !out_of_budget; f++) {
      Node *nd = g_ptr_array_index(frontier, f);
      int *line = g_new(int, nd->len + 1);
      if (nd->len)
        memcpy(line, nd->line, sizeof(int) * nd->len);
      for (int i = 0; i < nd->n; i++) {
        if (pl->cfg.budget > 0 && pl->sims - start >= (guint64) pl->cfg.budget) {
          out_of_budget = TRUE;
          break;
        }
        line[nd->len] = i;
        run_sim(pl, ctx, &r, line, nd->len + 1, FALSE);
        if (r.kind == R_LEAF) {
          if (!best || r.eval > best->eval) {
            if (best)
              node_free(best);
            best = node_extend(nd, i, NULL);
            best->eval = r.eval;
          }
        } else if (r.kind == R_BRANCH) {
          guint64 *h = g_new(guint64, 1);
          *h = r.hash;
          if (g_hash_table_contains(seen, h)) {
            g_free(h);
            continue; /* same position as a line already kept */
          }
          g_hash_table_add(seen, h);
          Node *child = node_extend(nd, i, &r.sig);
          child->n = r.n;
          child->eval = r.eval;
          child->tiebreak = g_rand_int(pl->rng);
          g_ptr_array_add(children, child);
        }
      }
      g_free(line);
    }
    g_hash_table_destroy(seen);

    /* The beam is kept per option of the decision being made, so every one
     * of them is followed to the horizon by its best continuations. */
    g_ptr_array_sort(children, node_cmp);
    if (pl->cfg.beam > 0) {
      int kept[MAX_OPTS] = { 0 };
      GPtrArray *pruned = g_ptr_array_new_with_free_func(node_free);
      for (guint i = 0; i < children->len; i++) {
        Node *c = g_ptr_array_index(children, i);
        if (kept[c->line[0]]++ < pl->cfg.beam) {
          g_ptr_array_index(children, i) = NULL;
          g_ptr_array_add(pruned, c);
        }
      }
      g_ptr_array_unref(children); /* frees the nodes not kept */
      children = pruned;
    }
    if (children->len > 0) {
      Node *top = g_ptr_array_index(children, 0);
      if (!best_partial || top->eval > best_partial->eval) {
        if (best_partial)
          node_free(best_partial);
        best_partial = node_copy(top);
      }
    }
    g_ptr_array_unref(frontier);
    frontier = children;
  }
  g_ptr_array_unref(frontier);

  Node *pick = best;
  if (out_of_budget && best_partial && (!best || best_partial->eval > best->eval))
    pick = best_partial;
  if (!pick || pick->len == 0) {
    if (best)
      node_free(best);
    if (best_partial)
      node_free(best_partial);
    return -1;
  }
  int choice = pick->line[0];

  /* Remember the line so the rest of the turn can follow it. */
  g_array_set_size(pl->cache_line, 0);
  g_array_set_size(pl->cache_sigs, 0);
  g_array_append_vals(pl->cache_line, pick->line, pick->len);
  g_array_append_vals(pl->cache_sigs, pick->sigs, MIN(pick->nsigs, pick->len));
  pl->cache_key = key;
  pl->cache_prefix = ctx->choice_script->len;
  pl->cache_random = ctx->rand_script->len;

  if (best)
    node_free(best);
  if (best_partial)
    node_free(best_partial);
  return choice < n ? choice : -1;
}
