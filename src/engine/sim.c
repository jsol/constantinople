/* Planning contexts: the game as one seat may know it, at the decision it
 * is asked to make.  See planner.h. */
#include "engine/game-private.h"
#include "engine/planner.h"

#include <json-glib/json-glib.h>
#include <string.h>

/* Version 2: the position at the decision itself (the procedure stack).
 * Version 3: the setup rules each on their own.
 * Version 4: assistants carry their place in the merchant's stack. */
#define PLANNING_VERSION 4
#define FRAME_INTS 9

static void
fill(GArray *a, int v)
{
  for (guint i = 0; i < a->len; i++)
    g_array_index(a, int, i) = v;
}

/* Hides what the seat cannot know. */
static void
fog_for(Game *c, int seat)
{
  for (int j = 0; j < c->n; j++) {
    if (j == seat)
      continue;
    fill(c->p[j].caravan, C_UNKNOWN);
    fill(c->p[j].guild, G_UNKNOWN);
  }
  fill(c->cdeck, C_UNKNOWN);
  fill(c->gdeck, G_UNKNOWN);
  fill(c->gdisc, G_UNKNOWN); /* discarded face down */
  memset(c->morder, 0, sizeof c->morder);
  memset(c->mpos, 0, sizeof c->mpos);
  if (c->rng) {
    g_rand_free(c->rng);
    c->rng = NULL;
  }
  c->sim = TRUE;
  c->sim_turns = 0;
  c->solo_seat = c->planner_seat = seat;
  c->ev_tea = c->ev_black_market = c->ev_blue_roll = c->ev_dice_resources = 0;
  c->ev_tea_red = c->ev_black_market_red = 0;
}

Game *
game_planning_context(Game *g)
{
  g_return_val_if_fail(g->waiting && !g->sim, NULL);
  int seat = g->prompt_seat;
  g_return_val_if_fail(seat == g->current, NULL);
  Game *c = game_clone(g);
  fog_for(c, seat);
  return c;
}

/* ------------------------------------------------------------------ */
/* Hashing a simulated position, to merge lines that reach the same one. */

typedef struct {
  guint64 h;
} Fnv;

static void
fnv_int(Fnv *f, gint64 v)
{
  for (int i = 0; i < 8; i++) {
    f->h ^= (guint8) (v >> (8 * i));
    f->h *= 1099511628211ull;
  }
}

static void
fnv_str(Fnv *f, const char *s)
{
  for (; *s; s++) {
    f->h ^= (guint8) *s;
    f->h *= 1099511628211ull;
  }
  fnv_int(f, 0);
}

static void
fnv_hand(Fnv *f, GArray *hand, int ntypes)
{
  int count[32] = { 0 };
  for (guint i = 0; i < hand->len; i++)
    count[g_array_index(hand, int, i)]++;
  for (int t = 0; t <= ntypes; t++)
    fnv_int(f, count[t]);
}

guint64
game_sim_hash(Game *g)
{
  Fnv f = { 14695981039346656037ull };
  for (int i = 0; i < g->n; i++) {
    Player *p = &g->p[i];
    fnv_int(&f, p->coins);
    fnv_int(&f, p->coffee);
    for (int k = 0; k < NGOODS; k++)
      fnv_int(&f, p->goods[k]);
    fnv_int(&f, p->extensions);
    fnv_int(&f, p->rubies);
    fnv_int(&f, p->merchant);
    fnv_int(&f, p->cousin);
    fnv_int(&f, p->tiles);
    fnv_int(&f, p->placed_any);
    fnv_hand(&f, p->caravan, NCARAVAN);
    fnv_hand(&f, p->guild, NGUILD);
  }
  for (int i = 0; i < g->nasst; i++) {
    fnv_int(&f, g->asst[i].holder);
    fnv_int(&f, g->asst[i].loc);
    fnv_int(&f, g->asst[i].exclusive);
  }
  for (int i = 0; i < g->n; i++)
    fnv_int(&f, top_assistant(g, i)); /* which one is left next */
  for (int i = 0; i < g->nbar; i++)
    fnv_int(&f, g->bar[i].ca * 1000 + g->bar[i].cb * 10 + g->bar[i].owner);
  for (int e = 0; e < NENC; e++)
    fnv_int(&f, g->enc[e]);
  fnv_int(&f, g->cdeck->len);
  for (guint i = 0; i < g->cdisc->len; i++)
    fnv_int(&f, g_array_index(g->cdisc, int, i));
  fnv_int(&f, g->gdeck->len);
  fnv_int(&f, g->gdisc->len);
  fnv_int(&f, g->post_visits);
  fnv_int(&f, g->mactive[0]);
  fnv_int(&f, g->mactive[1]);
  fnv_int(&f, g->palace_step);
  fnv_int(&f, g->gem_price);
  fnv_int(&f, g->coffee_price);
  fnv_int(&f, g->tavern_alt);
  for (int k = 0; k < NGOODS; k++)
    fnv_int(&f, g->mosque_taken[k]);
  fnv_int(&f, g->tavern_taken[0]);
  fnv_int(&f, g->tavern_taken[1]);
  fnv_int(&f, g->turn_no);
  fnv_int(&f, g->yellow_used);
  fnv_int(&f, g->did_action);
  fnv_int(&f, g->ev_tea);
  fnv_int(&f, g->ev_black_market);
  fnv_int(&f, g->ev_tea_red);
  fnv_int(&f, g->ev_black_market_red);
  fnv_int(&f, g->ev_blue_roll);
  fnv_int(&f, g->ev_dice_resources);
  /* Where in the turn we are. */
  fnv_str(&f, g->prompt_text);
  fnv_int(&f, g->nopts);
  for (int i = 0; i < g->nopts; i++) {
    fnv_int(&f, g->o[i].id);
    fnv_int(&f, g->o[i].a);
    fnv_int(&f, g->o[i].b);
  }
  return f.h;
}

/* A fingerprint of the prompt alone, to check that a plan still applies. */
guint64
game_prompt_signature(Game *g)
{
  Fnv f = { 14695981039346656037ull };
  fnv_str(&f, g->prompt_text);
  for (int i = 0; i < g->nopts; i++) {
    fnv_int(&f, g->o[i].id);
    fnv_str(&f, g->o[i].label);
  }
  return f.h;
}

/* ------------------------------------------------------------------ */
/* JSON                                                                 */

static void
int_member(JsonBuilder *b, const char *name, gint64 v)
{
  json_builder_set_member_name(b, name);
  json_builder_add_int_value(b, v);
}

static void
int_array(JsonBuilder *b, const char *name, const int *v, int n)
{
  json_builder_set_member_name(b, name);
  json_builder_begin_array(b);
  for (int i = 0; i < n; i++)
    json_builder_add_int_value(b, v[i]);
  json_builder_end_array(b);
}

static void
garray_member(JsonBuilder *b, const char *name, GArray *a)
{
  int_array(b, name, (const int *) a->data, a->len);
}

char *
game_planning_json(Game *real)
{
  Game *g = game_planning_context(real);
  if (!g)
    return NULL;
  JsonBuilder *b = json_builder_new();
  json_builder_begin_object(b);
  int_member(b, "version", PLANNING_VERSION);
  int_member(b, "n", g->n);
  int_member(b, "seat", g->planner_seat);
  int_member(b, "fountain_center", g->opts.fountain_center);
  int_member(b, "gambling_apart", g->opts.gambling_apart);
  int_member(b, "shared_assistant", g->opts.shared_assistant);
  int_array(b, "board", g->board, NLOC);

  json_builder_set_member_name(b, "players");
  json_builder_begin_array(b);
  for (int i = 0; i < g->n; i++) {
    Player *p = &g->p[i];
    json_builder_begin_object(b);
    int_member(b, "coins", p->coins);
    int_member(b, "coffee", p->coffee);
    int_array(b, "goods", p->goods, NGOODS);
    int_member(b, "extensions", p->extensions);
    int_member(b, "rubies", p->rubies);
    garray_member(b, "caravan", p->caravan);
    garray_member(b, "guild", p->guild);
    int_member(b, "merchant", p->merchant);
    int_member(b, "cousin", p->cousin);
    int_member(b, "tiles", p->tiles);
    int_member(b, "placed_any", p->placed_any);
    json_builder_end_object(b);
  }
  json_builder_end_array(b);

  json_builder_set_member_name(b, "assistants");
  json_builder_begin_array(b);
  for (int i = 0; i < g->nasst; i++) {
    int v[5] = { g->asst[i].owner, g->asst[i].holder, g->asst[i].loc,
                 g->asst[i].exclusive, g->asst[i].seq };
    json_builder_begin_array(b);
    for (int k = 0; k < 5; k++)
      json_builder_add_int_value(b, v[k]);
    json_builder_end_array(b);
  }
  json_builder_end_array(b);

  json_builder_set_member_name(b, "barriers");
  json_builder_begin_array(b);
  for (int i = 0; i < g->nbar; i++) {
    json_builder_begin_array(b);
    json_builder_add_int_value(b, g->bar[i].ca);
    json_builder_add_int_value(b, g->bar[i].cb);
    json_builder_add_int_value(b, g->bar[i].owner);
    json_builder_end_array(b);
  }
  json_builder_end_array(b);

  int_array(b, "encounters", g->enc, NENC);
  int_member(b, "caravan_deck", g->cdeck->len);
  garray_member(b, "caravan_discard", g->cdisc);
  int_member(b, "guild_deck", g->gdeck->len);
  int_member(b, "guild_discard", g->gdisc->len);
  int_member(b, "post_visits", g->post_visits);
  int_array(b, "markets", g->mactive, 2);
  int_member(b, "palace_step", g->palace_step);
  int_member(b, "gem_price", g->gem_price);
  int_member(b, "coffee_price", g->coffee_price);
  int_member(b, "tavern_alt", g->tavern_alt);
  int_array(b, "mosque_taken", g->mosque_taken, NGOODS);
  int_array(b, "tavern_taken", g->tavern_taken, 2);
  int_member(b, "current", g->current);
  int_member(b, "turn", g->turn_no);
  int_member(b, "finishing", g->finishing);
  int_member(b, "yellow_used", g->yellow_used);
  int_member(b, "did_action", g->did_action);
  int_array(b, "roll", g->roll_d, 2);
  /* Where the rules are: the procedure stack, top last. */
  json_builder_set_member_name(b, "stack");
  json_builder_begin_array(b);
  for (int i = 0; i < g->depth; i++) {
    Frame *f = &g->stack[i];
    int v[FRAME_INTS] = { f->proc, f->step, f->pi, f->a, f->b, f->c, f->d, f->i, f->n };
    json_builder_begin_array(b);
    for (int k = 0; k < FRAME_INTS; k++)
      json_builder_add_int_value(b, v[k]);
    json_builder_add_string_value(b, f->text);
    json_builder_end_array(b);
  }
  json_builder_end_array(b);
  int_member(b, "ret", g->ret);
  /* The turn so far, for the planner's memory of its plan. */
  int_member(b, "turn_key", (gint64) g->turn_key);
  garray_member(b, "choices", g->turn_choices);
  int_member(b, "random", g->turn_random);
  json_builder_end_object(b);

  JsonNode *root = json_builder_get_root(b);
  char *s = json_to_string(root, FALSE);
  json_node_unref(root);
  g_object_unref(b);
  game_free(g);
  return s;
}

typedef struct {
  JsonObject *o;
  GError **error;
  gboolean ok;
} Reader;

static gint64
rd_int(Reader *r, JsonObject *o, const char *name, gint64 lo, gint64 hi)
{
  if (!r->ok)
    return lo;
  JsonNode *n = json_object_get_member(o, name);
  if (!n || json_node_get_value_type(n) != G_TYPE_INT64) {
    g_set_error(r->error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                "planning context: missing or bad \"%s\"", name);
    r->ok = FALSE;
    return lo;
  }
  gint64 v = json_node_get_int(n);
  if (v < lo || v > hi) {
    g_set_error(r->error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                "planning context: \"%s\" out of range", name);
    r->ok = FALSE;
    return lo;
  }
  return v;
}

/* Reads an array of ints in [lo, hi] into out (max entries) or a GArray. */
static int
rd_ints(Reader *r, JsonObject *o, const char *name, int *out, int max,
        GArray *arr, int lo, int hi)
{
  if (!r->ok)
    return 0;
  JsonNode *n = json_object_get_member(o, name);
  if (!n || !JSON_NODE_HOLDS_ARRAY(n)) {
    g_set_error(r->error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                "planning context: missing array \"%s\"", name);
    r->ok = FALSE;
    return 0;
  }
  JsonArray *a = json_node_get_array(n);
  int len = json_array_get_length(a);
  if (out && len > max) {
    r->ok = FALSE;
    g_set_error(r->error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                "planning context: \"%s\" too long", name);
    return 0;
  }
  for (int i = 0; i < len; i++) {
    JsonNode *e = json_array_get_element(a, i);
    if (json_node_get_value_type(e) != G_TYPE_INT64 ||
        json_node_get_int(e) < lo || json_node_get_int(e) > hi) {
      r->ok = FALSE;
      g_set_error(r->error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                  "planning context: bad value in \"%s\"", name);
      return 0;
    }
    int v = json_node_get_int(e);
    if (out)
      out[i] = v;
    if (arr)
      g_array_append_val(arr, v);
  }
  return len;
}

/* Arguments a procedure may not do without: what it indexes tables with. */
static gboolean
frame_ok(const Frame *f, int n)
{
  if (f->proc < 0 || f->proc >= NPROC || f->step < 0 || f->step > 64 || f->pi < 0 ||
      f->pi >= n || f->i < 0 || f->i > 64 || f->n < 0 || f->n > 64)
    return FALSE;
  switch (f->proc) {
  case P_ARRIVE:
  case P_ASSISTANT_PHASE:
  case P_MERCHANT_PHASE:
  case P_ENCOUNTERS:
  case P_LOCATION:
    return f->a >= 1 && f->a <= NLOC;
  case P_ENCOUNTER:
    return f->a >= 0 && f->a < NENC;
  case P_WAREHOUSE:
    return f->a >= 0 && f->a < BLUE;
  case P_MARKET:
    return f->a == 0 || f->a == 1;
  case P_MOSQUE:
    return f->a == L_SMALL_MOSQUE || f->a == L_GREAT_MOSQUE;
  case P_MOSQUE_CARD:
    return f->a >= 0 && f->a < NGOODS && f->b >= 0 && f->b < NGOODS;
  case P_CARAVAN:
    return f->a >= 0 && f->a < NCARAVAN;
  case P_GUILD:
    return f->a >= 0 && f->a < NGUILD;
  case P_ROLL_DICE:
    return f->c >= 1 && f->c <= 6 && f->d >= 1 && f->d <= 6;
  default:
    return TRUE;
  }
}

static void
rd_stack(Reader *r, JsonObject *o, Game *g)
{
  JsonArray *st = r->ok ? json_object_get_array_member(o, "stack") : NULL;
  if (!st || json_array_get_length(st) < 1 || json_array_get_length(st) > MAX_FRAMES) {
    r->ok = FALSE;
    return;
  }
  for (guint i = 0; i < json_array_get_length(st); i++) {
    JsonNode *fn = json_array_get_element(st, i);
    JsonArray *fa = JSON_NODE_HOLDS_ARRAY(fn) ? json_node_get_array(fn) : NULL;
    if (!fa || json_array_get_length(fa) != FRAME_INTS + 1) {
      r->ok = FALSE;
      return;
    }
    int v[FRAME_INTS];
    for (int k = 0; k < FRAME_INTS; k++) {
      JsonNode *e = json_array_get_element(fa, k);
      if (json_node_get_value_type(e) != G_TYPE_INT64 || json_node_get_int(e) < -1000 ||
          json_node_get_int(e) > 100000) {
        r->ok = FALSE;
        return;
      }
      v[k] = json_node_get_int(e);
    }
    JsonNode *tn = json_array_get_element(fa, FRAME_INTS);
    if (json_node_get_value_type(tn) != G_TYPE_STRING) {
      r->ok = FALSE;
      return;
    }
    Frame *f = &g->stack[g->depth++];
    *f = (Frame) { v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8], "" };
    g_strlcpy(f->text, json_node_get_string(tn), sizeof f->text);
    if (!frame_ok(f, g->n) || (i == 0) != (f->proc == P_GAME)) {
      r->ok = FALSE;
      return;
    }
  }
}

static GArray *
filled(int n, int v)
{
  GArray *a = g_array_new(FALSE, FALSE, sizeof(int));
  for (int i = 0; i < n; i++)
    g_array_append_val(a, v);
  return a;
}

Game *
game_planning_from_json(const char *json, GError **error)
{
  JsonParser *parser = json_parser_new();
  if (!json_parser_load_from_data(parser, json, -1, error)) {
    g_object_unref(parser);
    return NULL;
  }
  JsonNode *root = json_parser_get_root(parser);
  if (!JSON_NODE_HOLDS_OBJECT(root)) {
    g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                "planning context: not an object");
    g_object_unref(parser);
    return NULL;
  }
  JsonObject *o = json_node_get_object(root);
  Reader r = { o, error, TRUE };

  Game *g = g_new0(Game, 1);
  g->o = g_new0(Opt, MAX_OPTS);
  g->solo_seat = g->planner_seat = -1;
  g->prompt_seat = -1;
  g->answer = -1;

  rd_int(&r, o, "version", PLANNING_VERSION, PLANNING_VERSION);
  g->n = rd_int(&r, o, "n", GAME_MIN_PLAYERS, GAME_MAX_PLAYERS);
  int seat = rd_int(&r, o, "seat", 0, g->n - 1);
  g->opts.fountain_center = rd_int(&r, o, "fountain_center", 0, 1);
  g->opts.gambling_apart = rd_int(&r, o, "gambling_apart", 0, 1);
  g->opts.shared_assistant = rd_int(&r, o, "shared_assistant", 0, 1);
  if (rd_ints(&r, o, "board", g->board, NLOC, NULL, 1, NLOC) != NLOC && r.ok) {
    r.ok = FALSE;
    g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                "planning context: bad board");
  }
  if (r.ok) {
    guint seen = 0;
    for (int c = 0; c < NLOC; c++) {
      seen |= 1u << g->board[c];
      g->cell[g->board[c]] = c;
    }
    if (seen != ((1u << (NLOC + 1)) - 2)) {
      r.ok = FALSE;
      g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                  "planning context: board is not a permutation");
    }
  }

  JsonArray *players = json_object_get_array_member(o, "players");
  if (r.ok && (!players || (int) json_array_get_length(players) != g->n)) {
    r.ok = FALSE;
    g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                "planning context: bad players");
  }
  for (int i = 0; i < g->n; i++) {
    Player *p = &g->p[i];
    p->caravan = g_array_new(FALSE, FALSE, sizeof(int));
    p->guild = g_array_new(FALSE, FALSE, sizeof(int));
    g_snprintf(p->name, sizeof p->name, "Player %d", i + 1);
    if (!r.ok)
      continue;
    JsonNode *pn = json_array_get_element(players, i);
    if (!JSON_NODE_HOLDS_OBJECT(pn)) {
      r.ok = FALSE;
      continue;
    }
    JsonObject *po = json_node_get_object(pn);
    p->extensions = rd_int(&r, po, "extensions", 0, 3);
    p->coins = rd_int(&r, po, "coins", 0, RESOURCE_MAX);
    p->coffee = rd_int(&r, po, "coffee", 0, RESOURCE_MAX);
    if (rd_ints(&r, po, "goods", p->goods, NGOODS, NULL, 0, 5) != NGOODS)
      r.ok = FALSE;
    p->rubies = rd_int(&r, po, "rubies", 0, 99);
    rd_ints(&r, po, "caravan", NULL, 0, p->caravan, 0, C_UNKNOWN);
    rd_ints(&r, po, "guild", NULL, 0, p->guild, 0, G_UNKNOWN);
    p->merchant = rd_int(&r, po, "merchant", 1, NLOC);
    p->cousin = rd_int(&r, po, "cousin", 1, NLOC);
    p->tiles = rd_int(&r, po, "tiles", 0, 63);
    p->placed_any = rd_int(&r, po, "placed_any", 0, 1);
  }

  JsonArray *asst = r.ok ? json_object_get_array_member(o, "assistants") : NULL;
  if (r.ok && (!asst || json_array_get_length(asst) > MAX_ASSISTANTS))
    r.ok = FALSE;
  for (guint i = 0; r.ok && i < json_array_get_length(asst); i++) {
    JsonNode *an = json_array_get_element(asst, i);
    int v[5];
    if (!JSON_NODE_HOLDS_ARRAY(an) ||
        json_array_get_length(json_node_get_array(an)) != 5) {
      r.ok = FALSE;
      break;
    }
    JsonArray *aa = json_node_get_array(an);
    for (int k = 0; k < 5; k++)
      v[k] = json_array_get_int_element(aa, k);
    if (v[4] < 0 || v[0] < 0 || v[0] >= g->n || v[1] < -1 || v[1] >= g->n || v[2] < 0 ||
        v[2] > NLOC || (v[2] == 0 && v[1] < 0)) {
      r.ok = FALSE;
      break;
    }
    Assistant *a = &g->asst[g->nasst++];
    a->owner = v[0];
    a->holder = v[1];
    a->loc = v[2];
    a->exclusive = v[3] != 0;
    a->seq = v[4];
    g->asst_seq = MAX(g->asst_seq, a->seq);
  }

  JsonArray *bars = r.ok ? json_object_get_array_member(o, "barriers") : NULL;
  if (r.ok && (!bars || json_array_get_length(bars) > MAX_BARRIERS))
    r.ok = FALSE;
  for (guint i = 0; r.ok && i < json_array_get_length(bars); i++) {
    JsonNode *bn = json_array_get_element(bars, i);
    if (!JSON_NODE_HOLDS_ARRAY(bn) ||
        json_array_get_length(json_node_get_array(bn)) != 3) {
      r.ok = FALSE;
      break;
    }
    JsonArray *ba = json_node_get_array(bn);
    Barrier *b = &g->bar[g->nbar++];
    b->ca = json_array_get_int_element(ba, 0);
    b->cb = json_array_get_int_element(ba, 1);
    b->owner = json_array_get_int_element(ba, 2);
    if (b->ca < 0 || b->ca >= NLOC || b->cb < 0 || b->cb >= NLOC ||
        b->owner < 0 || b->owner >= g->n)
      r.ok = FALSE;
  }

  rd_ints(&r, o, "encounters", g->enc, NENC, NULL, 0, 12);
  g->cdeck = filled(rd_int(&r, o, "caravan_deck", 0, 100), C_UNKNOWN);
  g->cdisc = g_array_new(FALSE, FALSE, sizeof(int));
  rd_ints(&r, o, "caravan_discard", NULL, 0, g->cdisc, 0, C_UNKNOWN);
  g->gdeck = filled(rd_int(&r, o, "guild_deck", 0, 100), G_UNKNOWN);
  g->gdisc = filled(rd_int(&r, o, "guild_discard", 0, 100), G_UNKNOWN);
  g->post_visits = rd_int(&r, o, "post_visits", 0, G_MAXINT);
  rd_ints(&r, o, "markets", g->mactive, 2, NULL, -1, 4);
  g->palace_step = rd_int(&r, o, "palace_step", 0, PALACE_SOLD_OUT);
  g->gem_price = rd_int(&r, o, "gem_price", 0, GEM_SOLD_OUT);
  g->coffee_price = rd_int(&r, o, "coffee_price", 0, COFFEE_SOLD_OUT);
  g->tavern_alt = rd_int(&r, o, "tavern_alt", 0, 1);
  rd_ints(&r, o, "mosque_taken", g->mosque_taken, NGOODS, NULL, 0, 4);
  rd_ints(&r, o, "tavern_taken", g->tavern_taken, 2, NULL, 0, 4);
  g->current = rd_int(&r, o, "current", 0, g->n - 1);
  g->turn_no = rd_int(&r, o, "turn", 0, G_MAXINT);
  g->finishing = rd_int(&r, o, "finishing", 0, 1);
  g->yellow_used = rd_int(&r, o, "yellow_used", 0, 1);
  g->did_action = rd_int(&r, o, "did_action", 0, G_MAXINT);
  rd_ints(&r, o, "roll", g->roll_d, 2, NULL, 0, 6);
  rd_stack(&r, o, g);
  g->ret = rd_int(&r, o, "ret", -1000, 100000);
  g->turn_key = (guint64) rd_int(&r, o, "turn_key", G_MININT64, G_MAXINT64);
  g->turn_choices = g_array_new(FALSE, FALSE, sizeof(int));
  rd_ints(&r, o, "choices", NULL, 0, g->turn_choices, 0, MAX_OPTS - 1);
  g->turn_random = rd_int(&r, o, "random", 0, G_MAXINT);
  g_object_unref(parser);

  if (r.ok && g->current != seat) {
    r.ok = FALSE;
    g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                "planning context: not this seat's turn");
  }
  if (!r.ok) {
    if (error && !*error)
      g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                  "planning context: malformed");
    game_free(g);
    return NULL;
  }
  g->sim = TRUE;
  g->solo_seat = g->planner_seat = seat;
  /* The decision to plan: built again from where the rules stand. */
  g->waiting = TRUE;
  if (!rebuild_prompt(g) || g->prompt_seat != seat) {
    g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                "planning context: no decision for this seat");
    game_free(g);
    return NULL;
  }
  return g;
}
