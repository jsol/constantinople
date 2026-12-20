/* JSON snapshots of the game, as seen by one seat. */
#include "engine/game-private.h"

#include <json-glib/json-glib.h>

static const char *const loc_texts[NLOC + 1] = {
  "",
  "Pay 7 coins for a wheelbarrow extension (max 3, ruby on the third).",
  "Fill up your red goods.",
  "Fill up your green goods.",
  "Fill up your yellow goods.",
  "Collect the next delivery of goods and coins.",
  "Take 2 Caravansery cards, discard 1, gain 1 coffee.",
  "Return any of your assistants to your merchant. No assistant needed.",
  "Roll for blue goods, then take a red, green or yellow good.",
  "Announce 3-12 and roll: that many coins if you make it, else 2.",
  "Sell goods from the active sequence.",
  "Sell goods from the active sequence.",
  "Send your cousin from here to carry out any action.",
  "Pay goods for a ruby.",
  "Take a red or green tile.",
  "Take a yellow or blue tile.",
  "Pay coins for a ruby.",
  "Up to 3 times: pay 2 coins, a good or a card for 2 coffee.",
  "Draw 2 Guild cards, discard 1, gain 1 coffee.",
  "Move the barrier, take a tile, or a ruby for coffee and goods.",
  "Pay coffee for a ruby.",
};

static void
add_goods(JsonBuilder *b, const char *name, const int c[NGOODS])
{
  json_builder_set_member_name(b, name);
  json_builder_begin_object(b);
  for (int k = 0; k < NGOODS; k++) {
    json_builder_set_member_name(b, good_names[k]);
    json_builder_add_int_value(b, c[k]);
  }
  json_builder_end_object(b);
}

static void
add_tiles(JsonBuilder *b, guint tiles)
{
  static const char *const names[] = {
    "red", "green", "yellow", "blue", "movement", "encounter",
  };
  json_builder_set_member_name(b, "tiles");
  json_builder_begin_array(b);
  for (int i = 0; i < 6; i++)
    if (tiles & (1u << i))
      json_builder_add_string_value(b, names[i]);
  json_builder_end_array(b);
}

static void
add_hand(JsonBuilder *b, const char *name, GArray *hand,
         const char *const *names)
{
  json_builder_set_member_name(b, name);
  json_builder_begin_array(b);
  for (guint i = 0; i < hand->len; i++)
    json_builder_add_string_value(b, names[g_array_index(hand, int, i)]);
  json_builder_end_array(b);
}

static char *
loc_status(Game *g, int loc)
{
  char desc[96];
  switch (loc) {
  case L_POST: {
    int v = g->post_visits % 4, c[NGOODS];
    for (int k = 0; k < NGOODS; k++)
      c[k] = post_reward(v, k);
    goods_desc(desc, sizeof desc, c);
    return g_strdup_printf("Next: %s, %d coins", desc, post_reward(v, 4));
  }
  case L_SMALL_MARKET:
  case L_LARGE_MARKET: {
    int m = loc == L_LARGE_MARKET, c[NGOODS];
    int seq = g->mactive[m];
    if (seq < 0)
      return g_strdup("Buys: unknown");
    for (int k = 0; k < NGOODS; k++)
      c[k] = market_seq_count(m, seq, k);
    goods_desc(desc, sizeof desc, c);
    return g_strdup_printf("Buys %s (%d/%d/%d/%d/%d coins)", desc,
                           market_coins(m, 1), market_coins(m, 2),
                           market_coins(m, 3), market_coins(m, 4),
                           market_coins(m, 5));
  }
  case L_PALACE:
  case L_GEMSTONE:
  case L_COFFEE_HOUSE:
    if (!ruby_left(g, loc))
      return g_strdup("No rubies left");
    break;
  default:
    break;
  }
  switch (loc) {
  case L_PALACE: {
    const int *c = palace_cost(g->palace_step);
    goods_desc(desc, sizeof desc, c);
    return g_strdup_printf("Ruby: %s + %d any", desc, c[4]);
  }
  case L_SMALL_MOSQUE:
  case L_GREAT_MOSQUE: {
    int a = loc == L_SMALL_MOSQUE ? RED : YELLOW, b = a + 1;
    GString *s = g_string_new(NULL);
    int colors[2] = { a, b };
    for (int i = 0; i < 2; i++) {
      int k = colors[i];
      if (g->mosque_taken[k] >= 4)
        g_string_append_printf(s, "%s%s: gone", i ? "; " : "", good_names[k]);
      else
        g_string_append_printf(s, "%s%s: need %d", i ? "; " : "",
                               good_names[k], mosque_requirement(g, k));
    }
    return g_string_free(s, FALSE);
  }
  case L_GEMSTONE:
    return g_strdup_printf("Ruby: %d coins", g->gem_price);
  case L_COFFEE_HOUSE:
    return g_strdup_printf("Ruby: %d coffee", g->coffee_price);
  case L_TAVERN: {
    int c[NGOODS];
    for (int k = 0; k < NGOODS; k++)
      c[k] = tavern_ruby_goods(g->tavern_alt, k);
    goods_desc(desc, sizeof desc, c);
    char tile[2][16];
    for (int t = 0; t < 2; t++) {
      if (g->tavern_taken[t] < 4)
        g_snprintf(tile[t], sizeof tile[t], "%d coffee", g->tavern_taken[t] + 1);
      else
        g_strlcpy(tile[t], "gone", sizeof tile[t]);
    }
    return g_strdup_printf("Tiles: movement %s, encounter %s; ruby: 4 coffee + %s",
                           tile[0], tile[1], desc);
  }
  default:
    return NULL;
  }
}

/* Structured costs for clients that draw them:
 *   markets: "buys" (5 goods, sorted by colour; "unknown" when hidden) and
 *            "pays" (coins for selling 1-5 of them);
 *   Gemstone Dealer, Coffee House, Sultan's Palace, mosques: "cost", a list
 *            of {"k": red|green|yellow|blue|any|coins|coffee, "n", "gone"},
 *            and "reward": "ruby" or "tile". */
static const char *const kind_names[NGOODS + 1] = { "red", "green", "yellow", "blue", "coffee" };

static void
add_cost(JsonBuilder *b, const char *k, int n, gboolean gone)
{
  if (n <= 0 && !gone)
    return;
  json_builder_begin_object(b);
  json_builder_set_member_name(b, "k");
  json_builder_add_string_value(b, k);
  json_builder_set_member_name(b, "n");
  json_builder_add_int_value(b, n);
  if (gone) {
    json_builder_set_member_name(b, "gone");
    json_builder_add_boolean_value(b, TRUE);
  }
  json_builder_end_object(b);
}

static void
loc_costs(JsonBuilder *b, Game *g, int loc)
{
  const char *reward = "ruby";
  switch (loc) {
  case L_SMALL_MARKET:
  case L_LARGE_MARKET: {
    int m = loc == L_LARGE_MARKET, seq = g->mactive[m];
    json_builder_set_member_name(b, "buys");
    json_builder_begin_array(b);
    int shown = 0;
    if (seq >= 0)
      for (int k = 0; k < NGOODS; k++)
        for (int i = 0; i < market_seq_count(m, seq, k); i++, shown++)
          json_builder_add_string_value(b, kind_names[k]);
    for (; shown < 5; shown++)
      json_builder_add_string_value(b, "unknown");
    json_builder_end_array(b);
    json_builder_set_member_name(b, "pays");
    json_builder_begin_array(b);
    for (int i = 1; i <= 5; i++)
      json_builder_add_int_value(b, market_coins(m, i));
    json_builder_end_array(b);
    return;
  }
  case L_GEMSTONE:
  case L_COFFEE_HOUSE:
  case L_PALACE:
    if (!ruby_left(g, loc))
      return; /* no costs: the client shows the status, "No rubies left" */
    break;
  case L_SMALL_MOSQUE:
  case L_GREAT_MOSQUE:
    break;
  default:
    return;
  }
  json_builder_set_member_name(b, "cost");
  json_builder_begin_array(b);
  if (loc == L_GEMSTONE) {
    add_cost(b, "coins", g->gem_price, FALSE);
  } else if (loc == L_COFFEE_HOUSE) {
    add_cost(b, "coffee", g->coffee_price, FALSE);
  } else if (loc == L_PALACE) {
    const int *c = palace_cost(g->palace_step);
    for (int k = 0; k < NGOODS; k++)
      add_cost(b, kind_names[k], c[k], FALSE);
    add_cost(b, "any", c[4], FALSE);
  } else {
    int a = loc == L_SMALL_MOSQUE ? RED : YELLOW;
    for (int k = a; k <= a + 1; k++) {
      gboolean gone = g->mosque_taken[k] >= 4;
      add_cost(b, kind_names[k], gone ? 0 : mosque_requirement(g, k), gone);
    }
    reward = "tile";
  }
  json_builder_end_array(b);
  json_builder_set_member_name(b, "reward");
  json_builder_add_string_value(b, reward);
}

static char *
to_string(JsonBuilder *b)
{
  JsonNode *root = json_builder_get_root(b);
  JsonGenerator *gen = json_generator_new();
  json_generator_set_root(gen, root);
  char *s = json_generator_to_data(gen, NULL);
  g_object_unref(gen);
  json_node_unref(root);
  g_object_unref(b);
  return s;
}

char *
game_state_json(Game *g, int seat)
{
  JsonBuilder *b = json_builder_new();
  json_builder_begin_object(b);

  json_builder_set_member_name(b, "seat");
  json_builder_add_int_value(b, seat);
  json_builder_set_member_name(b, "current");
  json_builder_add_int_value(b, g->current);
  json_builder_set_member_name(b, "turn");
  json_builder_add_int_value(b, g->turn_no);
  json_builder_set_member_name(b, "last_round");
  json_builder_add_boolean_value(b, g->finishing);
  json_builder_set_member_name(b, "ended");
  json_builder_add_boolean_value(b, g->ended);
  json_builder_set_member_name(b, "waiting_for");
  json_builder_add_int_value(b, g->ended ? -1 : g->prompt_seat);
  json_builder_set_member_name(b, "waiting_text");
  json_builder_add_string_value(b, g->ended ? "" : g->prompt_text);

  json_builder_set_member_name(b, "winners");
  json_builder_begin_array(b);
  for (int i = 0; i < g->n; i++)
    if (g->winners & (1u << i))
      json_builder_add_int_value(b, i);
  json_builder_end_array(b);

  json_builder_set_member_name(b, "board");
  json_builder_begin_array(b);
  for (int c = 0; c < NLOC; c++)
    json_builder_add_int_value(b, g->board[c]);
  json_builder_end_array(b);

  json_builder_set_member_name(b, "locations");
  json_builder_begin_array(b);
  for (int l = 0; l <= NLOC; l++) {
    json_builder_begin_object(b);
    json_builder_set_member_name(b, "name");
    json_builder_add_string_value(b, loc_names[l]);
    json_builder_set_member_name(b, "text");
    json_builder_add_string_value(b, loc_texts[l]);
    char *st = l ? loc_status(g, l) : NULL;
    json_builder_set_member_name(b, "status");
    json_builder_add_string_value(b, st ? st : "");
    g_free(st);
    loc_costs(b, g, l);
    json_builder_end_object(b);
  }
  json_builder_end_array(b);

  json_builder_set_member_name(b, "players");
  json_builder_begin_array(b);
  for (int i = 0; i < g->n; i++) {
    Player *p = &g->p[i];
    int held = 0, total = 0;
    for (int a = 0; a < g->nasst; a++) {
      if (g->asst[a].owner == i)
        total++;
      if (g->asst[a].loc == 0 && g->asst[a].holder == i)
        held++;
    }
    json_builder_begin_object(b);
    json_builder_set_member_name(b, "name");
    json_builder_add_string_value(b, p->name);
    json_builder_set_member_name(b, "coins");
    json_builder_add_int_value(b, p->coins);
    json_builder_set_member_name(b, "coffee");
    json_builder_add_int_value(b, p->coffee);
    add_goods(b, "goods", p->goods);
    json_builder_set_member_name(b, "capacity");
    json_builder_add_int_value(b, cap(p));
    json_builder_set_member_name(b, "rubies");
    json_builder_add_int_value(b, p->rubies);
    json_builder_set_member_name(b, "caravan_cards");
    json_builder_add_int_value(b, p->caravan->len);
    json_builder_set_member_name(b, "guild_cards");
    json_builder_add_int_value(b, p->guild->len);
    json_builder_set_member_name(b, "merchant");
    json_builder_add_int_value(b, p->merchant);
    json_builder_set_member_name(b, "cousin");
    json_builder_add_int_value(b, p->cousin);
    json_builder_set_member_name(b, "assistants_held");
    json_builder_add_int_value(b, held);
    json_builder_set_member_name(b, "assistants_total");
    json_builder_add_int_value(b, total);
    add_tiles(b, p->tiles);
    json_builder_end_object(b);
  }
  json_builder_end_array(b);

  json_builder_set_member_name(b, "assistants");
  json_builder_begin_array(b);
  for (int a = 0; a < g->nasst; a++) {
    if (g->asst[a].loc == 0)
      continue;
    json_builder_begin_object(b);
    json_builder_set_member_name(b, "owner");
    json_builder_add_int_value(b, g->asst[a].owner);
    json_builder_set_member_name(b, "loc");
    json_builder_add_int_value(b, g->asst[a].loc);
    json_builder_set_member_name(b, "shared");
    json_builder_add_boolean_value(b, !g->asst[a].exclusive);
    json_builder_end_object(b);
  }
  json_builder_end_array(b);

  json_builder_set_member_name(b, "barriers");
  json_builder_begin_array(b);
  for (int i = 0; i < g->nbar; i++) {
    json_builder_begin_object(b);
    json_builder_set_member_name(b, "a");
    json_builder_add_int_value(b, g->board[g->bar[i].ca]);
    json_builder_set_member_name(b, "b");
    json_builder_add_int_value(b, g->board[g->bar[i].cb]);
    json_builder_set_member_name(b, "owner");
    json_builder_add_int_value(b, g->bar[i].owner);
    json_builder_end_object(b);
  }
  json_builder_end_array(b);

  json_builder_set_member_name(b, "encounters");
  json_builder_begin_array(b);
  for (int e = 0; e < NENC; e++) {
    json_builder_begin_object(b);
    json_builder_set_member_name(b, "name");
    json_builder_add_string_value(b, enc_names[e]);
    json_builder_set_member_name(b, "loc");
    json_builder_add_int_value(b, g->enc[e]);
    json_builder_end_object(b);
  }
  json_builder_end_array(b);

  json_builder_set_member_name(b, "caravan_deck");
  json_builder_add_int_value(b, g->cdeck->len);
  json_builder_set_member_name(b, "guild_deck");
  json_builder_add_int_value(b, g->gdeck->len);
  json_builder_set_member_name(b, "caravan_discard_top");
  if (g->cdisc->len)
    json_builder_add_string_value(
      b, caravan_names[g_array_index(g->cdisc, int, g->cdisc->len - 1)]);
  else
    json_builder_add_null_value(b);

  if (seat >= 0 && seat < g->n) {
    json_builder_set_member_name(b, "hand");
    json_builder_begin_object(b);
    add_hand(b, "caravan", g->p[seat].caravan, caravan_names);
    add_hand(b, "guild", g->p[seat].guild, guild_names);
    json_builder_end_object(b);
  }

  json_builder_set_member_name(b, "log_seq");
  json_builder_add_int_value(b, g->log_seq);
  json_builder_set_member_name(b, "log");
  json_builder_begin_array(b);
  guint start = g->log->len > LOG_KEEP ? g->log->len - LOG_KEEP : 0;
  for (guint i = start; i < g->log->len; i++)
    json_builder_add_string_value(b, g_ptr_array_index(g->log, i));
  json_builder_end_array(b);

  json_builder_end_object(b);
  return to_string(b);
}

char *
game_prompt_json(Game *g)
{
  JsonBuilder *b = json_builder_new();
  json_builder_begin_object(b);
  json_builder_set_member_name(b, "type");
  json_builder_add_string_value(b, "prompt");
  json_builder_set_member_name(b, "id");
  json_builder_add_int_value(b, g->prompt_id);
  json_builder_set_member_name(b, "seat");
  json_builder_add_int_value(b, g->prompt_seat);
  json_builder_set_member_name(b, "text");
  json_builder_add_string_value(b, g->prompt_text);
  json_builder_set_member_name(b, "can_undo");
  json_builder_add_boolean_value(b, game_can_undo(g));
  json_builder_set_member_name(b, "options");
  json_builder_begin_array(b);
  for (int i = 0; i < g->nopts; i++) {
    Opt *o = &g->o[i];
    json_builder_begin_object(b);
    json_builder_set_member_name(b, "i");
    json_builder_add_int_value(b, i);
    json_builder_set_member_name(b, "kind");
    json_builder_add_string_value(b, opt_kinds[o->id]);
    json_builder_set_member_name(b, "label");
    json_builder_add_string_value(b, o->label);
    json_builder_set_member_name(b, "value");
    json_builder_add_int_value(b, o->value);
    if (o->loc) {
      json_builder_set_member_name(b, "loc");
      json_builder_add_int_value(b, o->loc);
    }
    if (o->loc2) {
      json_builder_set_member_name(b, "loc2");
      json_builder_add_int_value(b, o->loc2);
    }
    json_builder_end_object(b);
  }
  json_builder_end_array(b);
  json_builder_end_object(b);
  return to_string(b);
}
