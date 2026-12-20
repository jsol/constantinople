/* Game setup, turn structure, movement, assistants and encounters. */
#include "engine/game-private.h"

#include <stdarg.h>
#include <string.h>

const char *const loc_names[NLOC + 1] = {
  "",
  "Wainwright",
  "Fabric Warehouse",
  "Spice Warehouse",
  "Fruit Warehouse",
  "Post Office",
  "Caravansery",
  "Fountain",
  "Black Market",
  "Tea House",
  "Small Market",
  "Large Market",
  "Police Station",
  "Sultan's Palace",
  "Small Mosque",
  "Great Mosque",
  "Gemstone Dealer",
  "Roasting Plant",
  "Guild Hall",
  "Tavern",
  "Coffee House",
};

const char *const good_names[NGOODS + 1] = {
  "red", "green", "yellow", "blue", "coffee",
};

const char *const caravan_names[NCARAVAN + 1] = {
  [C_GOOD] = "Take 1 good",
  [C_COINS5] = "Take 5 coins",
  [C_REDO_PALACE] = "Sultan's Palace again",
  [C_REDO_POST] = "Post Office again",
  [C_COUSIN] = "Cousin to the Police Station",
  [C_MOVE0] = "Move 0 steps",
  [C_MOVE34] = "Move 3-4 steps",
  [C_RETURN_ASSISTANT] = "Return an assistant",
  [C_ANY_MARKET] = "Sell any goods at the Small Market",
  [C_COFFEE2] = "Take 2 coffee",
  [C_GUILD_FOR_COFFEE] = "2 coffee for a Guild card",
  [C_REDO_GEMSTONE] = "Gemstone Dealer again",
  [C_COFFEE_COINS] = "1 coffee for 8 coins",
  [C_DICE_RESOURCES] = "Roll for resources",
  [C_EXCHANGE] = "Exchange up to 3 goods/coffee",
  [C_DIE_SIX] = "Turn a die into a 6",
  [C_CORNER] = "Move to a corner",
  [C_REDO_WAINWRIGHT] = "Wainwright again",
  [C_REDO_COFFEE_HOUSE] = "Coffee House again",
  [C_UNKNOWN] = "Unknown card",
};

static const int caravan_counts[NCARAVAN] = {
  [C_GOOD] = 4, [C_COINS5] = 4, [C_REDO_PALACE] = 2, [C_REDO_POST] = 2,
  [C_COUSIN] = 2, [C_MOVE0] = 2, [C_MOVE34] = 2, [C_RETURN_ASSISTANT] = 2,
  [C_ANY_MARKET] = 2, [C_COFFEE2] = 2, [C_GUILD_FOR_COFFEE] = 2,
  [C_REDO_GEMSTONE] = 2, [C_COFFEE_COINS] = 2, [C_DICE_RESOURCES] = 2,
  [C_EXCHANGE] = 2, [C_DIE_SIX] = 2, [C_CORNER] = 2,
  [C_REDO_WAINWRIGHT] = 2, [C_REDO_COFFEE_HOUSE] = 2,
};

const char *const guild_names[NGUILD + 1] = {
  [G_WHEELBARROW] = "Free wheelbarrow extension",
  [G_MAX_RED] = "Max red + 3 goods",
  [G_MAX_YELLOW] = "Max yellow + 3 goods",
  [G_MAX_GREEN] = "Max green + 3 goods",
  [G_COINS_GOODS] = "4 coins + 3 goods",
  [G_CARAVAN3] = "3 Caravansery cards",
  [G_FOUNTAIN_TURN] = "Back to the Fountain, then a new turn",
  [G_BLACK_MARKET] = "2 goods + roll for blue",
  [G_TEA_HOUSE] = "Tea House with double income",
  [G_SELL15] = "Red + green + yellow for 15 coins",
  [G_SELL20] = "Red + blue + green for 20 coins",
  [G_LOCATION] = "Any location action, cousin home",
  [G_PALACE] = "6 goods for a Palace ruby",
  [G_SMALL_MOSQUE] = "Small Mosque tile for 1 good",
  [G_GREAT_MOSQUE] = "Great Mosque tile for 1 good",
  [G_GEMSTONE] = "15 coins for a Gemstone ruby",
  [G_COFFEE5] = "Take 5 coffee",
  [G_COFFEE_GUILD] = "1 coffee + 2 Guild cards",
  [G_TAVERN] = "1-2 Tavern actions, 1 coffee off",
  [G_COFFEE_HOUSE] = "Coffee House ruby at half price",
  [G_UNKNOWN] = "Unknown card",
};

const char *const enc_names[NENC] = {
  [E_GOVERNOR] = "Governor",
  [E_SMUGGLER] = "Smuggler",
  [E_COFFEE_TRADER] = "Coffee Trader",
};

const char *const opt_kinds[NOPTKIND] = {
  [O_MOVE] = "move",
  [O_GUILD] = "guild",
  [O_CARD] = "card",
  [O_YELLOW_TILE] = "yellow_tile",
  [O_END_TURN] = "end_turn",
  [O_DROP] = "drop",
  [O_PICKUP] = "pickup",
  [O_PAY] = "pay",
  [O_ACT] = "act",
  [O_SKIP] = "skip",
  [O_GOOD] = "good",
  [O_LOC] = "loc",
  [O_ASSISTANT] = "assistant",
  [O_NUMBER] = "number",
  [O_DICE_ACCEPT] = "dice_accept",
  [O_DICE_MOD] = "dice_mod",
  [O_SELL] = "sell",
  [O_RUBY] = "ruby",
  [O_UPGRADE] = "upgrade",
  [O_TILE] = "tile",
  [O_DRAW] = "draw",
  [O_DISCARD] = "discard",
  [O_PAY_COINS] = "pay_coins",
  [O_PAY_GOOD] = "pay_good",
  [O_REWARD] = "reward",
  [O_BARRIER] = "barrier",
  [O_TAVERN] = "tavern",
  [O_DONE] = "done",
  [O_USE] = "use",
  [O_RETURN_ALL] = "return_all",
};

/* ------------------------------------------------------------------ */
/* Log and prompts                                                      */

void
glog(Game *g, const char *fmt, ...)
{
  if (!g->log)
    return;
  va_list ap;
  va_start(ap, fmt);
  char *s = g_strdup_vprintf(fmt, ap);
  va_end(ap);
  g_ptr_array_add(g->log, s);
  g->log_seq++;
  if (g->log->len > LOG_KEEP * 2) {
    guint cut = g->log->len - LOG_KEEP;
    g_ptr_array_remove_range(g->log, 0, cut);
    g->turn_log_len = g->turn_log_len > cut ? g->turn_log_len - cut : 0;
  }
}

void
ask_begin(Game *g, int seat, const char *fmt, ...)
{
  va_list ap;
  va_start(ap, fmt);
  g_vsnprintf(g->prompt_text, sizeof g->prompt_text, fmt, ap);
  va_end(ap);
  g->prompt_seat = seat;
  g->nopts = 0;
}

Opt *
ask_add(Game *g, OptId id, int a, int b, const char *fmt, ...)
{
  if (g->nopts >= MAX_OPTS)
    g_error("too many options in prompt '%s'", g->prompt_text);
  Opt *o = &g->o[g->nopts++];
  memset(o, 0, sizeof *o);
  o->id = id;
  o->a = a;
  o->b = b;
  va_list ap;
  va_start(ap, fmt);
  g_vsnprintf(o->label, sizeof o->label, fmt, ap);
  va_end(ap);
  return o;
}

gboolean
game_can_undo(Game *g)
{
  return !g->sim && g->undo_jb && g->turn_choices && g->nopts > 0 &&
         g->prompt_seat == g->current && g->turn_choices->len > g->undo_floor;
}

/* Puts the game back as it was when the turn began, keeping what lives
 * outside a turn (log, history, io) and the prompt counter, which must keep
 * rising so that answers to old prompts are never taken for new ones. */
static void
restore_turn_start(Game *g)
{
  Game *c = game_clone(g->turn_start);
  for (int i = 0; i < g->n; i++) {
    g_array_unref(g->p[i].caravan);
    g_array_unref(g->p[i].guild);
  }
  g_array_unref(g->cdeck);
  g_array_unref(g->cdisc);
  g_array_unref(g->gdeck);
  g_array_unref(g->gdisc);
  if (g->rng)
    g_rand_free(g->rng);
  g_free(g->o);
  g_clear_pointer(&g->rand_script, g_array_unref);
  g_clear_pointer(&g->choice_script, g_array_unref);

  Game keep = *g;
  *g = *c;
  g_free(c);
  g->io = keep.io;
  g->io_data = keep.io_data;
  g->log = keep.log;
  g->log_seq = keep.log_seq;
  g->history = keep.history;
  g->turn_start = keep.turn_start;
  g->turn_choices = keep.turn_choices;
  g->turn_random = keep.turn_random;
  g->undo_jb = keep.undo_jb;
  g->replay = keep.replay;
  g->replay_pos = keep.replay_pos;
  g->turn_log_len = keep.turn_log_len;
  g->prompt_id = keep.prompt_id;
}

/* Takes back the last choice: the turn starts over and the choices before
 * it are replayed (the dice and cards come out the same, as the random
 * generator is restored too), then the prompt is asked again. */
static G_NORETURN void
undo_last(Game *g)
{
  GArray *replay = g_array_new(FALSE, FALSE, sizeof(int));
  g_array_append_vals(replay, g->turn_choices->data, g->turn_choices->len - 1);
  const char *name = g->p[g->current].name;
  g_ptr_array_set_size(g->log, MIN(g->turn_log_len, g->log->len));
  g->log_seq++; /* the log changed: clients redraw it */
  g_debug("%s takes back a choice (%u kept).", name, replay->len);
  restore_turn_start(g);
  g_clear_pointer(&g->replay, g_array_unref);
  g->replay = replay;
  g->replay_pos = 0;
  longjmp(*g->undo_jb, 1);
}

Opt
ask(Game *g)
{
  g_assert(g->nopts > 0);
  int i = 0;
  if (g->nopts > 1) {
    g->prompt_id++;
    if (g->replay && g->replay_pos < g->replay->len) {
      i = g_array_index(g->replay, int, g->replay_pos++);
    } else {
      g_clear_pointer(&g->replay, g_array_unref);
      for (;;) {
        i = g->io->choose(g, g->prompt_seat, g->io_data);
        if (i != GAME_CHOICE_UNDO)
          break;
        if (game_can_undo(g))
          undo_last(g);
        g_warning("choose() asked to undo where it cannot");
      }
    }
    if (i < 0 || i >= g->nopts) {
      g_warning("choose() returned %d for %d options", i, g->nopts);
      i = 0;
    }
    if (!g->sim && g->turn_choices) {
      g_array_append_val(g->turn_choices, i);
      if (g->prompt_seat != g->current)
        g->undo_floor = g->turn_choices->len; /* not this player's to undo */
    }
  }
  return g->o[i];
}

/* ------------------------------------------------------------------ */
/* Small helpers                                                        */

void
record_random(Game *g, int v)
{
  if (!g->sim && g->turn_random) {
    g_array_append_val(g->turn_random, v);
    /* Something new came to light: the choices so far stand. */
    if (g->turn_choices)
      g->undo_floor = g->turn_choices->len;
  }
}

int
replay_random(Game *g)
{
  if (g->rand_script && g->rand_pos < g->rand_script->len)
    return g_array_index(g->rand_script, int, g->rand_pos++);
  return -1;
}

gboolean
fogged(Game *g)
{
  return g->sim && g->fog;
}

/* Every die roll goes through here, so that a planning simulation can replay
 * the rolls already seen this turn. */
int
die(Game *g)
{
  if (g->sim) {
    int v = g->fog ? -1 : replay_random(g);
    return v >= 1 && v <= 6 ? v : 4;
  }
  int v = g_rand_int_range(g->rng, 1, 7);
  record_random(g, v);
  return v;
}

int
roll_plain(Game *g)
{
  return die(g) + die(g);
}

int
cap(const Player *p)
{
  return 2 + p->extensions;
}

int
goods_total(const Player *p)
{
  int t = 0;
  for (int i = 0; i < NGOODS; i++)
    t += p->goods[i];
  return t;
}

void
gain_good(Game *g, int pi, int good, int n)
{
  Player *p = &g->p[pi];
  if (good == COFFEE) {
    gain_coffee(g, pi, n);
    return;
  }
  int got = MIN(n, cap(p) - p->goods[good]);
  if (got <= 0)
    return;
  p->goods[good] += got;
  glog(g, "%s gains %d %s.", p->name, got, good_names[good]);
}

void
gain_coins(Game *g, int pi, int n)
{
  Player *p = &g->p[pi];
  p->coins = MIN(RESOURCE_MAX, p->coins + n);
  glog(g, "%s gains %d coins.", p->name, n);
}

void
gain_coffee(Game *g, int pi, int n)
{
  Player *p = &g->p[pi];
  p->coffee = MIN(RESOURCE_MAX, p->coffee + n);
  glog(g, "%s gains %d coffee.", p->name, n);
}

void
gain_ruby(Game *g, int pi, int loc, const char *how)
{
  Player *p = &g->p[pi];
  p->rubies++;
  if (pi == g->cur.seat && g->cur.nrubies < GAME_TURN_MAX_RUBIES)
    g->cur.ruby_loc[g->cur.nrubies++] = loc;
  glog(g, "%s takes a ruby %s (now %d).", p->name, how, p->rubies);
}

/* Lets the player pick a good to gain: only goods below the limit.
 * Returns -1 when nothing can be gained. */
int
choose_good(Game *g, int pi, const char *why, gboolean with_coffee,
            gboolean only_gainable)
{
  Player *p = &g->p[pi];
  ask_begin(g, pi, "%s", why);
  for (int k = 0; k < NGOODS; k++) {
    if (only_gainable ? p->goods[k] < cap(p) : p->goods[k] > 0) {
      Opt *o = ask_add(g, O_GOOD, k, 0, "%s", good_names[k]);
      o->value = k == BLUE ? 3 : 2;
    }
  }
  if (with_coffee && (only_gainable ? p->coffee < RESOURCE_MAX : p->coffee > 0))
    ask_add(g, O_GOOD, COFFEE, 0, "coffee")->value = 2;
  if (g->nopts == 0)
    return -1;
  return ask(g).a;
}

void
gain_goods_choice(Game *g, int pi, int n, const char *why)
{
  for (int i = 0; i < n; i++) {
    char q[160];
    g_snprintf(q, sizeof q, "%s (%d of %d)", why, i + 1, n);
    int k = choose_good(g, pi, q, FALSE, TRUE);
    if (k < 0)
      return;
    gain_good(g, pi, k, 1);
  }
}

int
has_card(GArray *hand, int type)
{
  int n = 0;
  for (guint i = 0; i < hand->len; i++)
    if (g_array_index(hand, int, i) == type)
      n++;
  return n;
}

void
remove_card(GArray *hand, int type)
{
  for (guint i = 0; i < hand->len; i++) {
    if (g_array_index(hand, int, i) == type) {
      g_array_remove_index(hand, i);
      return;
    }
  }
  g_error("removing a card that is not in the hand");
}

static void
shuffle(Game *g, GArray *a)
{
  if (g->sim)
    return; /* the order of a simulated deck is unknown anyway */
  for (guint i = a->len; i > 1; i--) {
    guint j = g_rand_int_range(g->rng, 0, i);
    int t = g_array_index(a, int, i - 1);
    g_array_index(a, int, i - 1) = g_array_index(a, int, j);
    g_array_index(a, int, j) = t;
  }
}

/* Draws the top card.  In a simulation the card drawn is the one recorded in
 * the real game while replaying, and unknown after the decision point. */
static int
pop_card(Game *g, GArray *deck, GArray *disc, int unknown)
{
  if (deck->len == 0 && disc->len > 0) {
    g_array_append_vals(deck, disc->data, disc->len);
    g_array_set_size(disc, 0);
    if (g->sim) {
      for (guint i = 0; i < deck->len; i++)
        g_array_index(deck, int, i) = unknown;
    } else {
      shuffle(g, deck);
    }
    glog(g, "The discard pile is shuffled into a new draw pile.");
  }
  if (deck->len == 0)
    return -1;
  int c = g_array_index(deck, int, deck->len - 1);
  g_array_set_size(deck, deck->len - 1);
  if (g->sim) {
    int r = g->fog ? -1 : replay_random(g);
    return r >= 0 && r <= unknown ? r : unknown;
  }
  record_random(g, c);
  return c;
}

gboolean
draw_caravan(Game *g, int pi)
{
  int c = pop_card(g, g->cdeck, g->cdisc, C_UNKNOWN);
  if (c < 0) {
    glog(g, "There are no Caravansery cards left to draw.");
    return FALSE;
  }
  g_array_append_val(g->p[pi].caravan, c);
  glog(g, "%s draws a Caravansery card.", g->p[pi].name);
  return TRUE;
}

gboolean
draw_guild(Game *g, int pi)
{
  int c = pop_card(g, g->gdeck, g->gdisc, G_UNKNOWN);
  if (c < 0) {
    glog(g, "There are no Guild cards left to draw.");
    return FALSE;
  }
  g_array_append_val(g->p[pi].guild, c);
  glog(g, "%s draws a Guild card.", g->p[pi].name);
  return TRUE;
}

void
send_cousin_home(Game *g, int pi)
{
  g->p[pi].cousin = L_POLICE;
}

void
cousin_reward(Game *g, int pi)
{
  ask_begin(g, pi, "Reward for sending a cousin back");
  if (g->cdeck->len + g->cdisc->len > 0)
    ask_add(g, O_REWARD, 0, 0, "Draw a Caravansery card")->value = 3;
  ask_add(g, O_REWARD, 1, 0, "Take 3 coins")->value = 3;
  if (ask(g).a == 0)
    draw_caravan(g, pi);
  else
    gain_coins(g, pi, 3);
}

/* ------------------------------------------------------------------ */
/* Assistants                                                           */

int
exclusive_on_board(Game *g, int pi)
{
  int n = 0;
  for (int i = 0; i < g->nasst; i++)
    if (g->asst[i].owner == pi && g->asst[i].exclusive && g->asst[i].loc > 0)
      n++;
  return n;
}

static void
return_assistant(Game *g, int pi, int i)
{
  glog(g, "%s's assistant returns from the %s.", g->p[pi].name,
       loc_names[g->asst[i].loc]);
  g->asst[i].loc = 0;
  g->asst[i].holder = pi;
}

static void
add_assistant_options(Game *g, int pi)
{
  for (int i = 0; i < g->nasst; i++) {
    Assistant *a = &g->asst[i];
    if (a->owner == pi && a->exclusive && a->loc > 0) {
      Opt *o = ask_add(g, O_ASSISTANT, i, 0, "Assistant at the %s (%d)",
                       loc_names[a->loc], a->loc);
      o->loc = a->loc;
      o->value = 2;
    }
  }
}

void
return_assistant_choice(Game *g, int pi, const char *why)
{
  ask_begin(g, pi, "%s", why);
  add_assistant_options(g, pi);
  if (g->nopts == 0)
    return;
  return_assistant(g, pi, ask(g).a);
}

void
add_assistant(Game *g, int pi)
{
  if (g->nasst >= MAX_ASSISTANTS)
    return;
  Assistant *a = &g->asst[g->nasst++];
  a->owner = pi;
  a->holder = pi;
  a->loc = 0;
  a->exclusive = TRUE;
  glog(g, "%s gains an extra assistant.", g->p[pi].name);
}

void
fountain_return(Game *g, int pi)
{
  for (;;) {
    int n = exclusive_on_board(g, pi);
    if (n == 0)
      return;
    ask_begin(g, pi, "Return assistants to your merchant");
    if (n > 1)
      ask_add(g, O_RETURN_ALL, 0, 0, "Return all %d assistants", n)->value = 6;
    add_assistant_options(g, pi);
    ask_add(g, O_DONE, 0, 0, "Done");
    Opt o = ask(g);
    if (o.id == O_DONE)
      return;
    if (o.id == O_RETURN_ALL) {
      for (int i = 0; i < g->nasst; i++)
        if (g->asst[i].owner == pi && g->asst[i].exclusive &&
            g->asst[i].loc > 0)
          return_assistant(g, pi, i);
      return;
    }
    return_assistant(g, pi, o.a);
  }
}

/* ------------------------------------------------------------------ */
/* Dice                                                                 */

int
roll_dice(Game *g, int pi, gboolean red_ok, const char *what, int out[2])
{
  Player *p = &g->p[pi];
  int d[2] = { die(g), die(g) };
  gboolean red_used = FALSE;
  glog(g, "%s rolls %d + %d for the %s.", p->name, d[0], d[1], what);
  for (;;) {
    int sum = d[0] + d[1];
    ask_begin(g, pi, "%s: you rolled %d + %d = %d", what, d[0], d[1], sum);
    ask_add(g, O_DICE_ACCEPT, 0, 0, "Keep %d", sum)->value = 5;
    if (red_ok && (p->tiles & TILE(RED)) && !red_used) {
      for (int k = 0; k < 2; k++)
        if (d[k] != 4)
          ask_add(g, O_DICE_MOD, k == 0 ? DM_RED4_0 : DM_RED4_1, 0,
                  "Red tile: turn the %d into a 4 (total %d)", d[k],
                  sum - d[k] + 4)
            ->value = 5 + (4 - d[k]) * 2;
      ask_add(g, O_DICE_MOD, DM_REROLL, 0, "Red tile: reroll both dice")
        ->value = sum < 7 ? 6 : 1;
    }
    if (has_card(p->caravan, C_DIE_SIX)) {
      for (int k = 0; k < 2; k++)
        if (d[k] != 6)
          ask_add(g, O_DICE_MOD, k == 0 ? DM_SIX_0 : DM_SIX_1, 0,
                  "Card: turn the %d into a 6 (total %d)", d[k],
                  sum - d[k] + 6)
            ->value = 3 + (6 - d[k]);
    }
    Opt o = ask(g);
    if (o.id == O_DICE_ACCEPT) {
      if (out) {
        out[0] = d[0];
        out[1] = d[1];
      }
      return sum;
    }
    switch (o.a) {
    case DM_RED4_0:
    case DM_RED4_1:
      d[o.a == DM_RED4_0 ? 0 : 1] = 4;
      red_used = TRUE;
      glog(g, "%s uses the red tile: the dice are now %d + %d.", p->name,
           d[0], d[1]);
      break;
    case DM_REROLL:
      d[0] = die(g);
      d[1] = die(g);
      red_used = TRUE;
      glog(g, "%s uses the red tile to reroll: %d + %d.", p->name, d[0], d[1]);
      break;
    case DM_SIX_0:
    case DM_SIX_1:
      d[o.a == DM_SIX_0 ? 0 : 1] = 6;
      discard_caravan(g, pi, C_DIE_SIX);
      glog(g, "The dice are now %d + %d.", d[0], d[1]);
      break;
    }
  }
}

/* ------------------------------------------------------------------ */
/* Movement                                                             */

static int
neighbours(int c, int out[4])
{
  int n = 0, r = c / COLS, col = c % COLS;
  if (r > 0)
    out[n++] = c - COLS;
  if (r < ROWS - 1)
    out[n++] = c + COLS;
  if (col > 0)
    out[n++] = c - 1;
  if (col < COLS - 1)
    out[n++] = c + 1;
  return n;
}

static gboolean
blocked(Game *g, int pi, int ca, int cb)
{
  for (int i = 0; i < g->nbar; i++) {
    Barrier *b = &g->bar[i];
    if (((b->ca == ca && b->cb == cb) || (b->ca == cb && b->cb == ca)) &&
        b->owner != pi)
      return TRUE;
  }
  return FALSE;
}

static void
walk(Game *g, int pi, int c, int len, int minl, int maxl, guint visited,
     gboolean reach[NLOC])
{
  if (len >= minl && len > 0)
    reach[c] = TRUE;
  if (len == maxl)
    return;
  int nb[4], n = neighbours(c, nb);
  for (int i = 0; i < n; i++)
    if (!(visited & (1u << nb[i])) && !blocked(g, pi, c, nb[i]))
      walk(g, pi, nb[i], len + 1, minl, maxl, visited | (1u << nb[i]), reach);
}

static void
reachable(Game *g, int pi, int minl, int maxl, gboolean reach[NLOC])
{
  int s = g->cell[g->p[pi].merchant];
  memset(reach, 0, sizeof(gboolean) * NLOC);
  walk(g, pi, s, 0, minl, maxl, 1u << s, reach);
}

static void
straight_lines(Game *g, int pi, gboolean reach[NLOC])
{
  static const int dr[4] = { -1, 1, 0, 0 }, dc[4] = { 0, 0, -1, 1 };
  int s = g->cell[g->p[pi].merchant];
  memset(reach, 0, sizeof(gboolean) * NLOC);
  for (int d = 0; d < 4; d++) {
    int r = s / COLS, c = s % COLS, cur = s;
    for (;;) {
      r += dr[d];
      c += dc[d];
      if (r < 0 || r >= ROWS || c < 0 || c >= COLS)
        break;
      int nx = r * COLS + c;
      if (blocked(g, pi, cur, nx))
        break;
      reach[nx] = TRUE;
      cur = nx;
    }
  }
}

static int
move_value(Game *g, int pi, int loc)
{
  int v = 2;
  for (int i = 0; i < g->nasst; i++)
    if (g->asst[i].loc == loc && g->asst[i].owner == pi)
      v += 2;
  return v;
}

static void
add_move(Game *g, int pi, int loc, int how, const char *suffix)
{
  Opt *o = ask_add(g, O_MOVE, loc, how, "Move to the %s (%d)%s",
                   loc_names[loc], loc, suffix);
  o->loc = loc;
  o->value = how == MV_NORMAL || how == MV_STRAIGHT ? move_value(g, pi, loc) : 0;
}

static void
add_move_options(Game *g, int pi)
{
  Player *p = &g->p[pi];
  gboolean normal[NLOC], other[NLOC];
  int here = g->cell[p->merchant];

  reachable(g, pi, 1, 2, normal);
  int nnormal = 0;
  for (int c = 0; c < NLOC; c++)
    if (normal[c]) {
      add_move(g, pi, g->board[c], MV_NORMAL, "");
      nnormal++;
    }
  if (p->tiles & T_MOVEMENT) {
    straight_lines(g, pi, other);
    for (int c = 0; c < NLOC; c++)
      if (other[c] && !normal[c]) {
        add_move(g, pi, g->board[c], MV_STRAIGHT, " [movement tile]");
        nnormal++;
      }
  }
  if (nnormal == 0)
    add_move(g, pi, p->merchant, MV_STAY, " (blocked in: stay)");
  if (has_card(p->caravan, C_MOVE0))
    add_move(g, pi, p->merchant, MV_ZERO, " [card: move 0 steps]");
  if (has_card(p->caravan, C_MOVE34)) {
    reachable(g, pi, 3, 4, other);
    for (int c = 0; c < NLOC; c++)
      if (other[c] && !normal[c])
        add_move(g, pi, g->board[c], MV_34, " [card: move 3-4 steps]");
  }
  if (has_card(p->caravan, C_CORNER)) {
    static const int corners[4] = { 0, COLS - 1, NLOC - COLS, NLOC - 1 };
    for (int i = 0; i < 4; i++)
      if (corners[i] != here && !normal[corners[i]])
        add_move(g, pi, g->board[corners[i]], MV_CORNER, " [card: corner]");
  }
}

void
discard_caravan(Game *g, int pi, int type)
{
  remove_card(g->p[pi].caravan, type);
  g_array_append_val(g->cdisc, type);
  glog(g, "%s plays \"%s\".", g->p[pi].name, caravan_names[type]);
}

static void
do_move(Game *g, int pi, int loc, int how)
{
  switch (how) {
  case MV_ZERO:
    discard_caravan(g, pi, C_MOVE0);
    break;
  case MV_34:
    discard_caravan(g, pi, C_MOVE34);
    break;
  case MV_CORNER:
    discard_caravan(g, pi, C_CORNER);
    break;
  }
  g->p[pi].merchant = loc;
  glog(g, "%s moves to the %s.", g->p[pi].name, loc_names[loc]);
}

/* ------------------------------------------------------------------ */
/* Cards playable "at any time"                                         */

static void
add_anytime(Game *g, int pi)
{
  Player *p = &g->p[pi];
  guint seen = 0;
  for (guint i = 0; i < p->caravan->len; i++) {
    int t = g_array_index(p->caravan, int, i);
    if (seen & (1u << t))
      continue;
    seen |= 1u << t;
    if (caravan_anytime_ok(g, pi, t))
      ask_add(g, O_CARD, t, 0, "Play card: %s", caravan_names[t])->value = 1;
  }
  if ((p->tiles & TILE(YELLOW)) && !g->yellow_used && p->coins >= 2 &&
      exclusive_on_board(g, pi) > 0)
    ask_add(g, O_YELLOW_TILE, 0, 0,
            "Yellow tile: pay 2 coins to return an assistant")
      ->value = 1;
}

static void
handle_anytime(Game *g, int pi, const Opt *o)
{
  if (o->id == O_CARD) {
    play_caravan(g, pi, o->a);
  } else if (o->id == O_YELLOW_TILE) {
    g->p[pi].coins -= 2;
    g->yellow_used = TRUE;
    glog(g, "%s pays 2 coins to use the yellow tile.", g->p[pi].name);
    return_assistant_choice(g, pi, "Which assistant returns to your merchant?");
  } else {
    g_error("unexpected option %d", o->id);
  }
}

/* ------------------------------------------------------------------ */
/* A turn                                                               */

static gboolean
assistant_phase(Game *g, int pi, int loc)
{
  Player *p = &g->p[pi];
  if (loc == L_FOUNTAIN)
    return TRUE;
  for (int i = 0; i < g->nasst; i++) {
    Assistant *a = &g->asst[i];
    if (a->owner == pi && a->exclusive && a->loc == loc) {
      a->loc = 0;
      a->holder = pi;
      glog(g, "%s picks up their assistant.", p->name);
      return TRUE;
    }
  }
  int held_excl = -1, held_shared = -1, shared_here = -1;
  for (int i = 0; i < g->nasst; i++) {
    Assistant *a = &g->asst[i];
    if (a->loc == 0 && a->holder == pi) {
      if (a->exclusive)
        held_excl = i;
      else
        held_shared = i;
    }
    if (a->loc == loc && !a->exclusive)
      shared_here = i;
  }
  ask_begin(g, pi, "Leave an assistant at the %s to carry out its action?",
            loc_names[loc]);
  if (held_excl >= 0)
    ask_add(g, O_DROP, held_excl, 0, "Leave an assistant here")->value = 5;
  if (held_shared >= 0)
    ask_add(g, O_DROP, held_shared, 0, "Leave the shared assistant here")
      ->value = 4;
  if (shared_here >= 0)
    ask_add(g, O_PICKUP, shared_here, 0, "Pick up the shared assistant here")
      ->value = 6;
  ask_add(g, O_END_TURN, 0, 0, "End the turn without an action");
  if (g->nopts == 1) {
    glog(g, "%s has no assistant to leave; no action.", p->name);
    return FALSE;
  }
  Opt o = ask(g);
  Assistant *a = &g->asst[o.a];
  switch (o.id) {
  case O_DROP:
    a->loc = loc;
    a->holder = -1;
    if (g->opts.shared_assistant && !p->placed_any && a->exclusive) {
      a->exclusive = FALSE;
      glog(g, "%s leaves their shared assistant at the %s.", p->name,
           loc_names[loc]);
    } else {
      glog(g, "%s leaves an assistant at the %s.", p->name, loc_names[loc]);
    }
    p->placed_any = TRUE;
    return TRUE;
  case O_PICKUP:
    a->loc = 0;
    a->holder = pi;
    glog(g, "%s picks up the shared assistant.", p->name);
    return TRUE;
  default:
    glog(g, "%s does not carry out an action.", p->name);
    return FALSE;
  }
}

static gboolean
merchant_phase(Game *g, int pi, int loc)
{
  Player *p = &g->p[pi];
  int others = 0;
  if (loc == L_FOUNTAIN)
    return TRUE; /* the Fountain is free: no payment to other merchants */
  for (int j = 0; j < g->n; j++)
    if (j != pi && g->p[j].merchant == loc)
      others++;
  if (others == 0)
    return TRUE;
  int cost = 2 * others;
  ask_begin(g, pi, "Other merchants are at the %s: pay them to act?",
            loc_names[loc]);
  if (p->coins >= cost)
    ask_add(g, O_PAY, 0, 0, "Pay 2 coins to each other merchant (%d)", cost)
      ->value = 4;
  ask_add(g, O_END_TURN, 0, 0, "End the turn without an action");
  if (ask(g).id != O_PAY) {
    glog(g, "%s does not pay the other merchants; no action.", p->name);
    return FALSE;
  }
  for (int j = 0; j < g->n; j++) {
    if (j != pi && g->p[j].merchant == loc) {
      p->coins -= 2;
      g->p[j].coins = MIN(RESOURCE_MAX, g->p[j].coins + 2);
      glog(g, "%s pays 2 coins to %s.", p->name, g->p[j].name);
    }
  }
  return TRUE;
}

static void
pay_encounter(Game *g, int pi, gboolean coins_or_card)
{
  Player *p = &g->p[pi];
  if (p->tiles & T_ENCOUNTER) {
    glog(g, "%s's encounter tile makes it free.", p->name);
    return;
  }
  ask_begin(g, pi, "Pay for the encounter");
  if (p->coins >= 2)
    ask_add(g, O_PAY_COINS, 0, 0, "Pay 2 coins")->value = 2;
  if (coins_or_card) {
    guint seen = 0;
    for (guint i = 0; i < p->caravan->len; i++) {
      int t = g_array_index(p->caravan, int, i);
      if (!(seen & (1u << t))) {
        seen |= 1u << t;
        ask_add(g, O_DISCARD, t, 0, "Discard \"%s\"", caravan_names[t]);
      }
    }
  } else {
    for (int k = 0; k < NGOODS; k++)
      if (p->goods[k] > 0)
        ask_add(g, O_PAY_GOOD, k, 0, "Pay 1 %s", good_names[k]);
  }
  Opt o = ask(g);
  if (o.id == O_PAY_COINS) {
    p->coins -= 2;
    glog(g, "%s pays 2 coins.", p->name);
  } else if (o.id == O_DISCARD) {
    remove_card(p->caravan, o.a);
    g_array_append_val(g->cdisc, o.a);
    glog(g, "%s discards \"%s\".", p->name, caravan_names[o.a]);
  } else {
    p->goods[o.a]--;
    glog(g, "%s pays 1 %s.", p->name, good_names[o.a]);
  }
}

static void
encounter(Game *g, int pi, int e)
{
  Player *p = &g->p[pi];
  gboolean free = (p->tiles & T_ENCOUNTER) != 0;
  gboolean can_gain = FALSE;
  for (int k = 0; k < NGOODS; k++)
    if (p->goods[k] < cap(p))
      can_gain = TRUE;

  ask_begin(g, pi, "The %s is here", enc_names[e]);
  switch (e) {
  case E_GOVERNOR:
    if (g->cdeck->len + g->cdisc->len > 0)
      ask_add(g, O_USE, 0, 0, "Governor: draw a Caravansery card%s",
              free ? "" : ", then pay 2 coins or discard a card")
        ->value = 3;
    break;
  case E_SMUGGLER:
    if (can_gain)
      ask_add(g, O_USE, 0, 0, "Smuggler: gain a good%s",
              free ? "" : ", then pay a good or 2 coins")
        ->value = 3;
    break;
  case E_COFFEE_TRADER:
    if (free || p->coins >= 2 || goods_total(p) > 0)
      ask_add(g, O_USE, 0, 0, "Coffee Trader: gain 1 coffee%s",
              free ? "" : ", then pay a good or 2 coins")
        ->value = 3;
    break;
  }
  if (g->nopts == 0)
    return;
  ask_add(g, O_SKIP, 0, 0, "Ignore the %s", enc_names[e]);
  if (ask(g).id != O_USE)
    return;

  glog(g, "%s meets the %s.", p->name, enc_names[e]);
  if (pi == g->cur.seat)
    g->cur.enc_used |= 1u << e;
  switch (e) {
  case E_GOVERNOR:
    draw_caravan(g, pi);
    pay_encounter(g, pi, TRUE);
    break;
  case E_SMUGGLER: {
    int k = choose_good(g, pi, "Smuggler: which good do you take?", FALSE, TRUE);
    gain_good(g, pi, k, 1);
    if (pi == g->cur.seat)
      g->cur.smuggled = k;
    pay_encounter(g, pi, FALSE);
    break;
  }
  case E_COFFEE_TRADER:
    gain_coffee(g, pi, 1);
    pay_encounter(g, pi, FALSE);
    break;
  }
  if (fogged(g)) {
    g->enc[e] = 0; /* where it goes is unknown: off the board */
    return;
  }
  g->enc[e] = roll_plain(g);
  glog(g, "The %s moves to the %s.", enc_names[e], loc_names[g->enc[e]]);
}

static void
encounters(Game *g, int pi, int loc)
{
  if (loc != L_POLICE) {
    for (int j = 0; j < g->n; j++) {
      if (j != pi && g->p[j].cousin == loc) {
        send_cousin_home(g, j);
        glog(g, "%s sends %s's cousin back to the Police Station.",
             g->p[pi].name, g->p[j].name);
        cousin_reward(g, pi);
      }
    }
  }
  for (int e = 0; e < NENC; e++)
    if (g->enc[e] == loc)
      encounter(g, pi, e);
}

static void
arrive(Game *g, int pi, int loc)
{
  if (!assistant_phase(g, pi, loc))
    return;
  if (!merchant_phase(g, pi, loc))
    return;
  for (;;) {
    ask_begin(g, pi, "At the %s", loc_names[loc]);
    ask_add(g, O_ACT, loc, 0, "Go on with the %s action", loc_names[loc])
      ->value = 5;
    add_anytime(g, pi);
    Opt o = ask(g);
    if (o.id == O_ACT)
      break;
    handle_anytime(g, pi, &o);
  }
  location_action(g, pi, loc, CTX_MERCHANT);
  encounters(g, pi, loc);
}

static void
end_window(Game *g, int pi)
{
  for (;;) {
    ask_begin(g, pi, "End of your turn");
    add_anytime(g, pi);
    ask_add(g, O_END_TURN, 0, 0, "End the turn")->value = 2;
    Opt o = ask(g);
    if (o.id == O_END_TURN)
      return;
    handle_anytime(g, pi, &o);
  }
}

static void
play_turn(Game *g, int pi)
{
  Player *p = &g->p[pi];
  if (!g->sim) {
    game_free(g->turn_start);
    g->turn_start = game_clone(g);
    g_array_set_size(g->turn_choices, 0);
    g_array_set_size(g->turn_random, 0);
    g->undo_floor = 0;
    g->turn_log_len = g->log->len;
  }
  g->yellow_used = FALSE;
  g->did_action = 0;
  memset(&g->cur, 0, sizeof g->cur);
  g->cur.seat = pi;
  g->cur.round = g->turn_no / g->n;
  g->cur.guild = -1;
  g->cur.smuggled = -1;
  for (int e = 0; e < NENC; e++)
    g->cur.enc_at[e] = g->enc[e];
  glog(g, "-- %s's turn --", p->name);
  for (;;) {
    ask_begin(g, pi, "Your turn: move your merchant, or play a card");
    add_move_options(g, pi);
    guint seen = 0;
    for (guint i = 0; i < p->guild->len; i++) {
      int t = g_array_index(p->guild, int, i);
      if (!(seen & (1u << t)) && guild_playable(g, pi, t))
        ask_add(g, O_GUILD, t, 0, "Guild card instead of moving: %s",
                guild_names[t])
          ->value = 3;
      seen |= 1u << t;
    }
    add_anytime(g, pi);
    Opt o = ask(g);
    if (o.id == O_MOVE) {
      g->cur.loc = o.a;
      do_move(g, pi, o.a, o.b);
      arrive(g, pi, o.a);
      break;
    }
    if (o.id == O_GUILD) {
      g->cur.guild = o.a;
      if (play_guild(g, pi, o.a))
        continue; /* the fountain card gives a whole new turn */
      break;
    }
    handle_anytime(g, pi, &o);
  }
  end_window(g, pi);
  g->cur.actions = g->did_action;
  g->cur.coins = p->coins;
  g->cur.rubies = p->rubies;
  g->cur.tiles = p->tiles;
  if (g->history)
    g_array_append_val(g->history, g->cur);
}

/* ------------------------------------------------------------------ */
/* Setup and running                                                    */

static gboolean
placement_ok(Game *g)
{
  int f = g->cell[L_FOUNTAIN];
  int fr = f / COLS, fc = f % COLS;
  if (fr == 0 || fr == ROWS - 1 || fc == 0 || fc == COLS - 1)
    return FALSE;
  int a = g->cell[L_TEA_HOUSE], b = g->cell[L_BLACK_MARKET];
  int ar = a / COLS, ac = a % COLS, br = b / COLS, bc = b % COLS;
  if (ar == br || ac == bc)
    return FALSE;
  return ABS(ar - br) + ABS(ac - bc) > 2;
}

static void
setup_board(Game *g)
{
  for (;;) {
    for (int c = 0; c < NLOC; c++)
      g->board[c] = c + 1;
    for (int c = NLOC; c > 1; c--) {
      int j = g_rand_int_range(g->rng, 0, c);
      int t = g->board[c - 1];
      g->board[c - 1] = g->board[j];
      g->board[j] = t;
    }
    for (int c = 0; c < NLOC; c++)
      g->cell[g->board[c]] = c;
    if (!g->opts.tile_placement || placement_ok(g))
      return;
  }
}

Game *
game_new(int nplayers, const char *const *names, const GameOptions *options,
         guint32 seed, const GameIO *io, gpointer io_data)
{
  g_return_val_if_fail(nplayers >= GAME_MIN_PLAYERS &&
                         nplayers <= GAME_MAX_PLAYERS,
                       NULL);
  Game *g = g_new0(Game, 1);
  g->n = nplayers;
  if (options)
    g->opts = *options;
  g->rng = g_rand_new_with_seed(seed);
  g->io = io;
  g->io_data = io_data;
  g->log = g_ptr_array_new_with_free_func(g_free);
  g->history = g_array_new(FALSE, FALSE, sizeof(GameTurn));
  g->o = g_new0(Opt, MAX_OPTS);
  g->turn_choices = g_array_new(FALSE, FALSE, sizeof(int));
  g->turn_random = g_array_new(FALSE, FALSE, sizeof(int));
  g->solo_seat = g->planner_seat = -1;
  g->cdeck = g_array_new(FALSE, FALSE, sizeof(int));
  g->cdisc = g_array_new(FALSE, FALSE, sizeof(int));
  g->gdeck = g_array_new(FALSE, FALSE, sizeof(int));
  g->gdisc = g_array_new(FALSE, FALSE, sizeof(int));

  setup_board(g);

  for (int t = 0; t < NCARAVAN; t++)
    for (int k = 0; k < caravan_counts[t]; k++)
      g_array_append_val(g->cdeck, t);
  shuffle(g, g->cdeck);
  for (int t = 0; t < NGUILD; t++)
    g_array_append_val(g->gdeck, t);
  shuffle(g, g->gdeck);

  for (int i = 0; i < nplayers; i++) {
    Player *p = &g->p[i];
    g_strlcpy(p->name, names && names[i] ? names[i] : "Player", sizeof p->name);
    if (!names || !names[i])
      g_snprintf(p->name, sizeof p->name, "Player %d", i + 1);
    p->coins = 2 + i;
    p->merchant = L_FOUNTAIN;
    p->cousin = L_POLICE;
    p->caravan = g_array_new(FALSE, FALSE, sizeof(int));
    p->guild = g_array_new(FALSE, FALSE, sizeof(int));
    for (int k = 0; k < 4; k++) {
      Assistant *a = &g->asst[g->nasst++];
      a->owner = a->holder = i;
      a->loc = 0;
      a->exclusive = TRUE;
    }
    int c = pop_card(g, g->cdeck, g->cdisc, C_UNKNOWN);
    g_array_append_val(p->caravan, c);
  }

  for (int e = 0; e < NENC; e++)
    g->enc[e] = roll_plain(g);

  for (int m = 0; m < 2; m++) {
    for (int k = 0; k < 5; k++)
      g->morder[m][k] = k;
    for (int k = 5; k > 1; k--) {
      int j = g_rand_int_range(g->rng, 0, k);
      int t = g->morder[m][k - 1];
      g->morder[m][k - 1] = g->morder[m][j];
      g->morder[m][j] = t;
    }
    g->mactive[m] = g->morder[m][0];
  }

  g->palace_step = nplayers >= 4 ? 0 : 1;
  g->gem_price = nplayers >= 4 ? 12 : nplayers == 3 ? 14 : 15;
  g->coffee_price = 6;
  g->prompt_seat = -1;
  glog(g, "The game begins with %d players.", nplayers);
  return g;
}

void
game_free(Game *g)
{
  if (!g)
    return;
  for (int i = 0; i < g->n; i++) {
    g_clear_pointer(&g->p[i].caravan, g_array_unref);
    g_clear_pointer(&g->p[i].guild, g_array_unref);
  }
  g_clear_pointer(&g->cdeck, g_array_unref);
  g_clear_pointer(&g->cdisc, g_array_unref);
  g_clear_pointer(&g->gdeck, g_array_unref);
  g_clear_pointer(&g->gdisc, g_array_unref);
  g_clear_pointer(&g->log, g_ptr_array_unref);
  g_clear_pointer(&g->history, g_array_unref);
  g_clear_pointer(&g->turn_choices, g_array_unref);
  g_clear_pointer(&g->turn_random, g_array_unref);
  g_clear_pointer(&g->rand_script, g_array_unref);
  g_clear_pointer(&g->choice_script, g_array_unref);
  g_clear_pointer(&g->replay, g_array_unref);
  game_free(g->turn_start);
  if (g->rng)
    g_rand_free(g->rng);
  g_free(g->o);
  g_free(g);
}

static void
finish(Game *g)
{
  int best_r = -1, best_c = -1;
  for (int i = 0; i < g->n; i++) {
    Player *p = &g->p[i];
    if (p->rubies > best_r || (p->rubies == best_r && p->coins > best_c)) {
      best_r = p->rubies;
      best_c = p->coins;
    }
  }
  g->winners = 0;
  for (int i = 0; i < g->n; i++)
    if (g->p[i].rubies == best_r && g->p[i].coins == best_c) {
      g->winners |= 1u << i;
      glog(g, "%s wins with %d rubies and %d coins!", g->p[i].name, best_r,
           best_c);
    }
  g->ended = TRUE;
  g->prompt_seat = -1;
  g->nopts = 0;
  if (g->io->finished)
    g->io->finished(g, g->io_data);
}

static GArray *
copy_array(GArray *a)
{
  if (!a)
    return NULL;
  GArray *c = g_array_sized_new(FALSE, FALSE, sizeof(int), a->len);
  g_array_append_vals(c, a->data, a->len);
  return c;
}

/* A deep copy of the game state.  The copy has no log and no turn record. */
Game *
game_clone(Game *g)
{
  Game *c = g_new(Game, 1);
  *c = *g;
  for (int i = 0; i < g->n; i++) {
    c->p[i].caravan = copy_array(g->p[i].caravan);
    c->p[i].guild = copy_array(g->p[i].guild);
  }
  c->cdeck = copy_array(g->cdeck);
  c->cdisc = copy_array(g->cdisc);
  c->gdeck = copy_array(g->gdeck);
  c->gdisc = copy_array(g->gdisc);
  c->rng = g->rng ? g_rand_copy(g->rng) : NULL;
  c->o = g_new(Opt, MAX_OPTS);
  memcpy(c->o, g->o, sizeof(Opt) * g->nopts);
  c->log = NULL;
  c->history = NULL;
  c->turn_start = NULL;
  c->turn_choices = NULL;
  c->turn_random = NULL;
  c->rand_script = copy_array(g->rand_script);
  c->choice_script = copy_array(g->choice_script);
  c->undo_jb = NULL;
  c->replay = NULL;
  return c;
}

/* One turn of a real game.  An undo jumps back here with the game restored
 * to the start of the turn, and the turn is played again from its replay. */
static void
run_turn(Game *g)
{
  jmp_buf jb;
  g->undo_jb = &jb;
  if (setjmp(jb) != 0) {
    /* Restored: nothing on this frame changed since setjmp. */
  }
  play_turn(g, g->current);
  g->undo_jb = NULL;
}

void
game_run(Game *g)
{
  if (g->sim) {
    /* A planning simulation plays only one seat, turn after turn, until the
     * io's turn_done callback leaves (it never returns normally). */
    for (;;) {
      play_turn(g, g->solo_seat);
      g->turn_no++;
      if (g->io->turn_done)
        g->io->turn_done(g, g->solo_seat, g->io_data);
    }
  }
  while (!g->ended) {
    run_turn(g);
    int pi = g->current;
    g->turn_no++;
    if (!g->finishing && g->p[pi].rubies >= RUBIES_TO_END) {
      g->finishing = TRUE;
      glog(g, "%s has %d rubies: this is the last round.", g->p[pi].name,
           g->p[pi].rubies);
    }
    if (g->finishing && pi == g->n - 1)
      finish(g);
    else
      g->current = (pi + 1) % g->n;
  }
}

/* ------------------------------------------------------------------ */
/* Accessors                                                            */

int game_prompt_id(Game *g) { return g->prompt_id; }
int game_prompt_seat(Game *g) { return g->prompt_seat; }
const char *game_prompt_text(Game *g) { return g->prompt_text; }
int game_prompt_n(Game *g) { return g->nopts; }
int game_nplayers(Game *g) { return g->n; }
int game_turn_number(Game *g) { return g->turn_no; }
gboolean game_is_over(Game *g) { return g->ended; }
guint game_winners(Game *g) { return g->winners; }
int game_rubies(Game *g, int seat) { return g->p[seat].rubies; }

const char *
game_prompt_kind(Game *g, int i)
{
  g_return_val_if_fail(i >= 0 && i < g->nopts, NULL);
  return opt_kinds[g->o[i].id];
}

const char *
game_prompt_label(Game *g, int i)
{
  g_return_val_if_fail(i >= 0 && i < g->nopts, NULL);
  return g->o[i].label;
}

int
game_prompt_value(Game *g, int i)
{
  g_return_val_if_fail(i >= 0 && i < g->nopts, 0);
  return g->o[i].value;
}

static gboolean
card_count_ok(GArray *deck, GArray *disc, Player *ps, int n, gboolean caravan,
              int expect, GString *err)
{
  int total = deck->len + disc->len;
  for (int i = 0; i < n; i++)
    total += caravan ? ps[i].caravan->len : ps[i].guild->len;
  if (total != expect) {
    g_string_append_printf(err, "%s cards: %d, expected %d\n",
                           caravan ? "caravansery" : "guild", total, expect);
    return FALSE;
  }
  return TRUE;
}

gboolean
game_check_invariants(Game *g, GString *err)
{
  gboolean ok = TRUE;
  for (int i = 0; i < g->n; i++) {
    Player *p = &g->p[i];
    if (p->coins < 0 || p->coins > RESOURCE_MAX || p->coffee < 0 ||
        p->coffee > RESOURCE_MAX) {
      g_string_append_printf(err, "%s: coins %d coffee %d\n", p->name,
                             p->coins, p->coffee);
      ok = FALSE;
    }
    for (int k = 0; k < NGOODS; k++)
      if (p->goods[k] < 0 || p->goods[k] > cap(p)) {
        g_string_append_printf(err, "%s: %d %s (cap %d)\n", p->name,
                               p->goods[k], good_names[k], cap(p));
        ok = FALSE;
      }
    if (p->extensions < 0 || p->extensions > 3 || p->merchant < 1 ||
        p->merchant > NLOC || p->cousin < 1 || p->cousin > NLOC) {
      g_string_append_printf(err, "%s: bad position/extensions\n", p->name);
      ok = FALSE;
    }
  }
  for (int i = 0; i < g->nasst; i++) {
    Assistant *a = &g->asst[i];
    if (a->loc < 0 || a->loc > NLOC ||
        (a->loc == 0 && (a->holder < 0 || a->holder >= g->n))) {
      g_string_append_printf(err, "assistant %d is lost\n", i);
      ok = FALSE;
    }
  }
  int total = 0;
  for (int t = 0; t < NCARAVAN; t++)
    total += caravan_counts[t];
  ok &= card_count_ok(g->cdeck, g->cdisc, g->p, g->n, TRUE, total, err);
  ok &= card_count_ok(g->gdeck, g->gdisc, g->p, g->n, FALSE, NGUILD, err);
  for (int e = 0; e < NENC; e++)
    if ((g->enc[e] < 2 || g->enc[e] > 12) && !(g->sim && g->enc[e] == 0)) {
      g_string_append_printf(err, "encounter %d at %d\n", e, g->enc[e]);
      ok = FALSE;
    }
  return ok;
}

const GameTurn *
game_history(Game *g, int *n)
{
  *n = g->history ? (int) g->history->len : 0;
  return g->history ? (const GameTurn *) g->history->data : NULL;
}

int
game_location_cell(Game *g, int loc)
{
  return loc >= 1 && loc <= NLOC ? g->cell[loc] : -1;
}

int
game_coins(Game *g, int seat)
{
  return seat >= 0 && seat < g->n ? g->p[seat].coins : 0;
}

const char *
game_location_name(int loc)
{
  return loc >= 1 && loc <= NLOC ? loc_names[loc] : "";
}

const char *
game_guild_name(int card)
{
  return card >= 0 && card < NGUILD ? guild_names[card] : "";
}
