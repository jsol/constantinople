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

/* ------------------------------------------------------------------ */
/* Procedures                                                           */

const Handler proc_handlers[NPROC] = {
  [P_GAME] = h_game,
  [P_TURN] = h_turn,
  [P_ARRIVE] = h_arrive,
  [P_ASSISTANT_PHASE] = h_assistant_phase,
  [P_MERCHANT_PHASE] = h_merchant_phase,
  [P_ENCOUNTERS] = h_encounters,
  [P_ENCOUNTER] = h_encounter,
  [P_PAY_ENCOUNTER] = h_pay_encounter,
  [P_END_WINDOW] = h_end_window,
  [P_CHOOSE_GOOD] = h_choose_good,
  [P_GOODS_CHOICE] = h_goods_choice,
  [P_COUSIN_REWARD] = h_cousin_reward,
  [P_RETURN_ASSISTANT] = h_return_assistant,
  [P_FOUNTAIN_RETURN] = h_fountain_return,
  [P_ROLL_DICE] = h_roll_dice,
  [P_LOCATION] = h_location,
  [P_WAINWRIGHT] = h_wainwright,
  [P_WAREHOUSE] = h_warehouse,
  [P_CARAVANSERY] = h_caravansery,
  [P_BLACK_MARKET] = h_black_market,
  [P_TEA_HOUSE] = h_tea_house,
  [P_MARKET] = h_market,
  [P_POLICE] = h_police,
  [P_PALACE] = h_palace,
  [P_MOSQUE] = h_mosque,
  [P_GEMSTONE] = h_gemstone,
  [P_ROASTING] = h_roasting,
  [P_GUILD_HALL] = h_guild_hall,
  [P_TAVERN] = h_tavern,
  [P_TAVERN_BARRIER] = h_tavern_barrier,
  [P_COFFEE_HOUSE] = h_coffee_house,
  [P_CARAVAN] = h_caravan,
  [P_DICE_RESOURCES] = h_dice_resources,
  [P_EXCHANGE] = h_exchange,
  [P_GUILD] = h_guild,
  [P_MOSQUE_CARD] = h_mosque_card,
};

Frame *
call(Game *g, Frame *f, int next, Proc proc, int pi)
{
  if (f)
    f->step = next;
  if (g->depth >= MAX_FRAMES)
    g_error("procedure stack overflow");
  Frame *c = &g->stack[g->depth++];
  memset(c, 0, sizeof *c);
  c->proc = proc;
  c->pi = pi;
  return c;
}

gboolean
answered(Game *g)
{
  return g->answer >= 0;
}

Opt
answer(Game *g)
{
  Opt o = g->o[g->answer];
  g->answer = -1;
  return o;
}

Res
done(Game *g, int ret)
{
  g->ret = ret;
  return DONE;
}

void
game_resume(Game *g)
{
  g->waiting = FALSE;
  while (g->depth > 0) {
    Frame *f = &g->stack[g->depth - 1];
    switch (proc_handlers[f->proc](g, f)) {
    case RUN:
      break;
    case DONE:
      g->depth--;
      break;
    case STOP:
      return;
    case ASK:
      g_assert(g->nopts > 0);
      if (g->nopts == 1) {
        g->answer = 0; /* nothing to decide */
        break;
      }
      g->prompt_id++;
      g->waiting = TRUE;
      return;
    }
  }
}

gboolean
rebuild_prompt(Game *g)
{
  if (!g->waiting || g->depth == 0)
    return FALSE;
  Frame *f = &g->stack[g->depth - 1];
  Frame keep = *f;
  g->answer = -1;
  Res r = proc_handlers[f->proc](g, f);
  if (r != ASK || g->nopts < 2 || memcmp(&keep, f, sizeof keep) != 0) {
    g->waiting = FALSE;
    return FALSE;
  }
  return TRUE;
}

/* ------------------------------------------------------------------ */
/* Randomness                                                           */

/* Something random came up in a real game: the choices so far stand. */
void
record_random(Game *g)
{
  if (g->sim)
    return;
  g->turn_random++;
  if (g->turn_choices)
    g->undo_floor = g->turn_choices->len;
}

gboolean
fogged(Game *g)
{
  return g->sim;
}

/* Every die roll goes through here.  A simulation knows no dice: callers
 * turn rolls into events before they get here. */
int
die(Game *g)
{
  if (g->sim)
    return 4;
  int v = g_rand_int_range(g->rng, 1, 7);
  record_random(g);
  return v;
}

int
roll_plain(Game *g)
{
  return die(g) + die(g);
}

/* ------------------------------------------------------------------ */
/* Small helpers                                                        */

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
  if (good < 0)
    return;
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

/* Draws the top card.  In a simulation the card drawn is unknown. */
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
  if (g->sim)
    return unknown;
  record_random(g);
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
discard_caravan(Game *g, int pi, int type)
{
  remove_card(g->p[pi].caravan, type);
  g_array_append_val(g->cdisc, type);
  glog(g, "%s plays \"%s\".", g->p[pi].name, caravan_names[type]);
}

/* ------------------------------------------------------------------ */
/* Choosing goods                                                       */

Frame *
call_choose_good(Game *g, Frame *f, int next, int pi, const char *why,
                 gboolean with_coffee, gboolean only_gainable)
{
  Frame *c = call(g, f, next, P_CHOOSE_GOOD, pi);
  c->a = with_coffee;
  c->b = only_gainable;
  g_strlcpy(c->text, why, sizeof c->text);
  return c;
}

/* Lets the player pick a good: only goods below the limit (b), or only
 * goods in hand.  Returns -1 when nothing can be chosen. */
Res
h_choose_good(Game *g, Frame *f)
{
  Player *p = &g->p[f->pi];
  if (!answered(g)) {
    ask_begin(g, f->pi, "%s", f->text);
    for (int k = 0; k < NGOODS; k++) {
      if (f->b ? p->goods[k] < cap(p) : p->goods[k] > 0) {
        Opt *o = ask_add(g, O_GOOD, k, 0, "%s", good_names[k]);
        o->value = k == BLUE ? 3 : 2;
      }
    }
    if (f->a && (f->b ? p->coffee < RESOURCE_MAX : p->coffee > 0))
      ask_add(g, O_GOOD, COFFEE, 0, "coffee")->value = 2;
    if (g->nopts == 0)
      return done(g, -1);
    return ASK;
  }
  return done(g, answer(g).a);
}

/* n goods of the player's choice, one at a time. */
Res
h_goods_choice(Game *g, Frame *f)
{
  switch (f->step) {
  case 0: {
    if (f->i >= f->n)
      return done(g, 0);
    char q[160];
    g_snprintf(q, sizeof q, "%s (%d of %d)", f->text, f->i + 1, f->n);
    call_choose_good(g, f, 1, f->pi, q, FALSE, TRUE);
    return RUN;
  }
  default:
    if (g->ret < 0)
      return done(g, 0);
    gain_good(g, f->pi, g->ret, 1);
    f->i++;
    f->step = 0;
    return RUN;
  }
}

Res
h_cousin_reward(Game *g, Frame *f)
{
  if (!answered(g)) {
    ask_begin(g, f->pi, "Reward for sending a cousin back");
    if (g->cdeck->len + g->cdisc->len > 0)
      ask_add(g, O_REWARD, 0, 0, "Draw a Caravansery card")->value = 3;
    ask_add(g, O_REWARD, 1, 0, "Take 3 coins")->value = 3;
    return ASK;
  }
  if (answer(g).a == 0)
    draw_caravan(g, f->pi);
  else
    gain_coins(g, f->pi, 3);
  return done(g, 0);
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

/* Assistant i comes to pi's merchant, on top of its stack. */
void
hold_assistant(Game *g, int i, int pi)
{
  g->asst[i].loc = 0;
  g->asst[i].holder = pi;
  g->asst[i].seq = ++g->asst_seq;
}

/* The assistant pi leaves next: the one on top of the stack, or -1.  The
 * player's own assistants are all alike, so when one of them is on top it
 * is always the same one (the last in the table). */
int
top_assistant(Game *g, int pi)
{
  int top = -1;
  for (int i = 0; i < g->nasst; i++) {
    Assistant *a = &g->asst[i];
    if (a->loc == 0 && a->holder == pi && (top < 0 || a->seq > g->asst[top].seq))
      top = i;
  }
  if (top >= 0 && g->asst[top].exclusive)
    for (int i = 0; i < g->nasst; i++)
      if (g->asst[i].loc == 0 && g->asst[i].holder == pi && g->asst[i].exclusive)
        top = i;
  return top;
}

static void
return_assistant(Game *g, int pi, int i)
{
  glog(g, "%s's assistant returns from the %s.", g->p[pi].name,
       loc_names[g->asst[i].loc]);
  hold_assistant(g, i, pi);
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

/* text: the question. */
Res
h_return_assistant(Game *g, Frame *f)
{
  if (!answered(g)) {
    ask_begin(g, f->pi, "%s", f->text);
    add_assistant_options(g, f->pi);
    if (g->nopts == 0)
      return done(g, 0);
    return ASK;
  }
  return_assistant(g, f->pi, answer(g).a);
  return done(g, 0);
}

void
add_assistant(Game *g, int pi)
{
  if (g->nasst >= MAX_ASSISTANTS)
    return;
  Assistant *a = &g->asst[g->nasst++];
  a->owner = pi;
  a->exclusive = TRUE;
  hold_assistant(g, g->nasst - 1, pi);
  glog(g, "%s gains an extra assistant.", g->p[pi].name);
}

Res
h_fountain_return(Game *g, Frame *f)
{
  int pi = f->pi;
  if (!answered(g)) {
    int n = exclusive_on_board(g, pi);
    if (n == 0)
      return done(g, 0);
    ask_begin(g, pi, "Return assistants to your merchant");
    if (n > 1)
      ask_add(g, O_RETURN_ALL, 0, 0, "Return all %d assistants", n)->value = 6;
    add_assistant_options(g, pi);
    ask_add(g, O_DONE, 0, 0, "Done");
    return ASK;
  }
  Opt o = answer(g);
  if (o.id == O_DONE)
    return done(g, 0);
  if (o.id == O_RETURN_ALL) {
    for (int i = 0; i < g->nasst; i++)
      if (g->asst[i].owner == pi && g->asst[i].exclusive && g->asst[i].loc > 0)
        return_assistant(g, pi, i);
    return done(g, 0);
  }
  return_assistant(g, pi, o.a);
  return RUN; /* ask again */
}

/* ------------------------------------------------------------------ */
/* Dice                                                                 */

Frame *
call_roll_dice(Game *g, Frame *f, int next, int pi, gboolean red_ok, const char *what)
{
  Frame *c = call(g, f, next, P_ROLL_DICE, pi);
  c->a = red_ok;
  g_strlcpy(c->text, what, sizeof c->text);
  return c;
}

/* a: red tile allowed, text: what the roll is for.  Locals: c, d the dice,
 * i the red tile used.  Returns the sum; the dice are left in roll_d. */
Res
h_roll_dice(Game *g, Frame *f)
{
  Player *p = &g->p[f->pi];
  if (f->step == 0) {
    f->c = die(g);
    f->d = die(g);
    f->i = FALSE;
    glog(g, "%s rolls %d + %d for the %s.", p->name, f->c, f->d, f->text);
    f->step = 1;
    return RUN;
  }
  int d[2] = { f->c, f->d }, sum = f->c + f->d;
  if (!answered(g)) {
    ask_begin(g, f->pi, "%s: you rolled %d + %d = %d", f->text, d[0], d[1], sum);
    ask_add(g, O_DICE_ACCEPT, 0, 0, "Keep %d", sum)->value = 5;
    if (f->a && (p->tiles & TILE(RED)) && !f->i) {
      for (int k = 0; k < 2; k++)
        if (d[k] != 4)
          ask_add(g, O_DICE_MOD, k == 0 ? DM_RED4_0 : DM_RED4_1, 0,
                  "Red tile: turn the %d into a 4 (total %d)", d[k], sum - d[k] + 4)
            ->value = 5 + (4 - d[k]) * 2;
      ask_add(g, O_DICE_MOD, DM_REROLL, 0, "Red tile: reroll both dice")->value =
        sum < 7 ? 6 : 1;
    }
    if (has_card(p->caravan, C_DIE_SIX)) {
      for (int k = 0; k < 2; k++)
        if (d[k] != 6)
          ask_add(g, O_DICE_MOD, k == 0 ? DM_SIX_0 : DM_SIX_1, 0,
                  "Card: turn the %d into a 6 (total %d)", d[k], sum - d[k] + 6)
            ->value = 3 + (6 - d[k]);
    }
    return ASK;
  }
  Opt o = answer(g);
  if (o.id == O_DICE_ACCEPT) {
    g->roll_d[0] = d[0];
    g->roll_d[1] = d[1];
    return done(g, sum);
  }
  switch (o.a) {
  case DM_RED4_0:
  case DM_RED4_1:
    d[o.a == DM_RED4_0 ? 0 : 1] = 4;
    f->i = TRUE;
    glog(g, "%s uses the red tile: the dice are now %d + %d.", p->name, d[0], d[1]);
    break;
  case DM_REROLL:
    d[0] = die(g);
    d[1] = die(g);
    f->i = TRUE;
    glog(g, "%s uses the red tile to reroll: %d + %d.", p->name, d[0], d[1]);
    break;
  case DM_SIX_0:
  case DM_SIX_1:
    d[o.a == DM_SIX_0 ? 0 : 1] = 6;
    discard_caravan(g, f->pi, C_DIE_SIX);
    glog(g, "The dice are now %d + %d.", d[0], d[1]);
    break;
  }
  f->c = d[0];
  f->d = d[1];
  return RUN; /* ask again */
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
    if (((b->ca == ca && b->cb == cb) || (b->ca == cb && b->cb == ca)) && b->owner != pi)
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
  Opt *o = ask_add(g, O_MOVE, loc, how, "Move to the %s (%d)%s", loc_names[loc], loc, suffix);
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
    ask_add(g, O_YELLOW_TILE, 0, 0, "Yellow tile: pay 2 coins to return an assistant")
      ->value = 1;
}

/* Carries out an "any time" option; f goes on at step next afterwards. */
static Res
anytime(Game *g, Frame *f, int next, Opt o)
{
  if (o.id == O_CARD) {
    call(g, f, next, P_CARAVAN, f->pi)->a = o.a;
    return RUN;
  }
  if (o.id != O_YELLOW_TILE)
    g_error("unexpected option %d", o.id);
  g->p[f->pi].coins -= 2;
  g->yellow_used = TRUE;
  glog(g, "%s pays 2 coins to use the yellow tile.", g->p[f->pi].name);
  Frame *c = call(g, f, next, P_RETURN_ASSISTANT, f->pi);
  g_strlcpy(c->text, "Which assistant returns to your merchant?", sizeof c->text);
  return RUN;
}

/* ------------------------------------------------------------------ */
/* A turn                                                               */

/* a: location.  Returns TRUE when the action may be carried out. */
Res
h_assistant_phase(Game *g, Frame *f)
{
  int pi = f->pi, loc = f->a;
  Player *p = &g->p[pi];
  if (f->step == 0) {
    if (loc == L_FOUNTAIN)
      return done(g, TRUE);
    for (int i = 0; i < g->nasst; i++) {
      Assistant *a = &g->asst[i];
      if (a->owner == pi && a->exclusive && a->loc == loc) {
        hold_assistant(g, i, pi);
        glog(g, "%s picks up their assistant.", p->name);
        return done(g, TRUE);
      }
    }
    f->step = 1;
    return RUN;
  }
  if (!answered(g)) {
    int top = top_assistant(g, pi), shared_here = -1;
    for (int i = 0; i < g->nasst; i++)
      if (g->asst[i].loc == loc && !g->asst[i].exclusive)
        shared_here = i;
    ask_begin(g, pi, "Leave an assistant at the %s to carry out its action?", loc_names[loc]);
    if (top >= 0) {
      /* The assistant on top of the stack: there is no choosing which. */
      Assistant *t = &g->asst[top];
      if (!t->exclusive && t->owner == pi)
        ask_add(g, O_DROP, top, 0, "Leave your shared assistant here")->value = 4;
      else if (!t->exclusive)
        ask_add(g, O_DROP, top, 0, "Leave %s's shared assistant here", g->p[t->owner].name)
          ->value = 4;
      else if (g->opts.shared_assistant && !p->placed_any)
        ask_add(g, O_DROP, top, 0, "Leave an assistant here (your first: it becomes shared)")
          ->value = 5;
      else
        ask_add(g, O_DROP, top, 0, "Leave an assistant here")->value = 5;
    }
    if (shared_here >= 0)
      ask_add(g, O_PICKUP, shared_here, 0, "Pick up the shared assistant here")->value = 6;
    ask_add(g, O_END_TURN, 0, 0, "End the turn without an action");
    if (g->nopts == 1) {
      glog(g, "%s has no assistant to leave; no action.", p->name);
      return done(g, FALSE);
    }
    return ASK;
  }
  Opt o = answer(g);
  Assistant *a = &g->asst[o.a];
  switch (o.id) {
  case O_DROP:
    a->loc = loc;
    a->holder = -1;
    if (g->opts.shared_assistant && !p->placed_any && a->exclusive) {
      a->exclusive = FALSE;
      glog(g, "%s leaves their shared assistant at the %s.", p->name, loc_names[loc]);
    } else if (!a->exclusive && a->owner == pi) {
      glog(g, "%s leaves their shared assistant at the %s.", p->name, loc_names[loc]);
    } else if (!a->exclusive) {
      glog(g, "%s leaves %s's shared assistant at the %s.", p->name, g->p[a->owner].name,
           loc_names[loc]);
    } else {
      glog(g, "%s leaves an assistant at the %s.", p->name, loc_names[loc]);
    }
    p->placed_any = TRUE;
    return done(g, TRUE);
  case O_PICKUP:
    hold_assistant(g, o.a, pi);
    glog(g, "%s picks up the shared assistant.", p->name);
    return done(g, TRUE);
  default:
    glog(g, "%s does not carry out an action.", p->name);
    return done(g, FALSE);
  }
}

/* a: location.  Returns TRUE when the action may be carried out. */
Res
h_merchant_phase(Game *g, Frame *f)
{
  int pi = f->pi, loc = f->a;
  Player *p = &g->p[pi];
  if (!answered(g)) {
    if (loc == L_FOUNTAIN)
      return done(g, TRUE); /* the Fountain is free: no payment to other merchants */
    int others = 0;
    for (int j = 0; j < g->n; j++)
      if (j != pi && g->p[j].merchant == loc)
        others++;
    if (others == 0)
      return done(g, TRUE);
    int cost = 2 * others;
    ask_begin(g, pi, "Other merchants are at the %s: pay them to act?", loc_names[loc]);
    if (p->coins >= cost)
      ask_add(g, O_PAY, 0, 0, "Pay 2 coins to each other merchant (%d)", cost)->value = 4;
    ask_add(g, O_END_TURN, 0, 0, "End the turn without an action");
    return ASK;
  }
  if (answer(g).id != O_PAY) {
    glog(g, "%s does not pay the other merchants; no action.", p->name);
    return done(g, FALSE);
  }
  for (int j = 0; j < g->n; j++) {
    if (j != pi && g->p[j].merchant == loc) {
      p->coins -= 2;
      g->p[j].coins = MIN(RESOURCE_MAX, g->p[j].coins + 2);
      glog(g, "%s pays 2 coins to %s.", p->name, g->p[j].name);
    }
  }
  return done(g, TRUE);
}

/* a: TRUE for "2 coins or a card", FALSE for "2 coins or a good". */
Res
h_pay_encounter(Game *g, Frame *f)
{
  Player *p = &g->p[f->pi];
  if (!answered(g)) {
    if (p->tiles & T_ENCOUNTER) {
      glog(g, "%s's encounter tile makes it free.", p->name);
      return done(g, 0);
    }
    ask_begin(g, f->pi, "Pay for the encounter");
    if (p->coins >= 2)
      ask_add(g, O_PAY_COINS, 0, 0, "Pay 2 coins")->value = 2;
    if (f->a) {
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
    return ASK;
  }
  Opt o = answer(g);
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
  return done(g, 0);
}

/* a: the encounter. */
Res
h_encounter(Game *g, Frame *f)
{
  int pi = f->pi, e = f->a;
  Player *p = &g->p[pi];
  switch (f->step) {
  case 0: {
    if (!answered(g)) {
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
        return done(g, 0);
      ask_add(g, O_SKIP, 0, 0, "Ignore the %s", enc_names[e]);
      return ASK;
    }
    if (answer(g).id != O_USE)
      return done(g, 0);
    glog(g, "%s meets the %s.", p->name, enc_names[e]);
    if (pi == g->cur.seat)
      g->cur.enc_used |= 1u << e;
    switch (e) {
    case E_GOVERNOR:
      draw_caravan(g, pi);
      call(g, f, 2, P_PAY_ENCOUNTER, pi)->a = TRUE;
      return RUN;
    case E_SMUGGLER:
      call_choose_good(g, f, 1, pi, "Smuggler: which good do you take?", FALSE, TRUE);
      return RUN;
    default:
      gain_coffee(g, pi, 1);
      call(g, f, 2, P_PAY_ENCOUNTER, pi)->a = FALSE;
      return RUN;
    }
  }
  case 1: /* the Smuggler's good */
    gain_good(g, pi, g->ret, 1);
    if (pi == g->cur.seat)
      g->cur.smuggled = g->ret;
    call(g, f, 2, P_PAY_ENCOUNTER, pi)->a = FALSE;
    return RUN;
  default:
    if (fogged(g)) {
      g->enc[e] = 0; /* where it goes is unknown: off the board */
      return done(g, 0);
    }
    g->enc[e] = roll_plain(g);
    glog(g, "The %s moves to the %s.", enc_names[e], loc_names[g->enc[e]]);
    return done(g, 0);
  }
}

/* a: location.  Other players' cousins there go home; then the encounters
 * there.  i: the player or encounter being looked at. */
Res
h_encounters(Game *g, Frame *f)
{
  int pi = f->pi, loc = f->a;
  if (f->step == 0) {
    while (loc != L_POLICE && f->i < g->n) {
      int j = f->i++;
      if (j != pi && g->p[j].cousin == loc) {
        send_cousin_home(g, j);
        glog(g, "%s sends %s's cousin back to the Police Station.", g->p[pi].name,
             g->p[j].name);
        call(g, f, 0, P_COUSIN_REWARD, pi);
        return RUN;
      }
    }
    f->i = 0;
    f->step = 1;
  }
  while (f->i < NENC) {
    int e = f->i++;
    if (g->enc[e] == loc) {
      call(g, f, 1, P_ENCOUNTER, pi)->a = e;
      return RUN;
    }
  }
  return done(g, 0);
}

/* a: location. */
Res
h_arrive(Game *g, Frame *f)
{
  int pi = f->pi, loc = f->a;
  switch (f->step) {
  case 0:
    call(g, f, 1, P_ASSISTANT_PHASE, pi)->a = loc;
    return RUN;
  case 1:
    if (!g->ret)
      return done(g, 0);
    call(g, f, 2, P_MERCHANT_PHASE, pi)->a = loc;
    return RUN;
  case 2:
    if (!g->ret)
      return done(g, 0);
    f->step = 3;
    return RUN;
  case 3: {
    if (!answered(g)) {
      ask_begin(g, pi, "At the %s", loc_names[loc]);
      ask_add(g, O_ACT, loc, 0, "Go on with the %s action", loc_names[loc])->value = 5;
      add_anytime(g, pi);
      return ASK;
    }
    Opt o = answer(g);
    if (o.id == O_ACT) {
      call(g, f, 4, P_LOCATION, pi)->a = loc;
      return RUN;
    }
    return anytime(g, f, 3, o);
  }
  case 4:
    call(g, f, 5, P_ENCOUNTERS, pi)->a = loc;
    return RUN;
  default:
    return done(g, 0);
  }
}

Res
h_end_window(Game *g, Frame *f)
{
  if (!answered(g)) {
    ask_begin(g, f->pi, "End of your turn");
    add_anytime(g, f->pi);
    ask_add(g, O_END_TURN, 0, 0, "End the turn")->value = 2;
    return ASK;
  }
  Opt o = answer(g);
  if (o.id == O_END_TURN)
    return done(g, 0);
  return anytime(g, f, 0, o);
}

/* A public fingerprint of the turn about to be played, so that a planner
 * can tell one turn from the next. */
static guint64
turn_key(Game *g)
{
  guint64 h = 14695981039346656037ull;
#define MIX(v) (h = (h ^ (guint64) (v)) * 1099511628211ull)
  for (int c = 0; c < NLOC; c++)
    MIX(g->board[c]);
  MIX(g->turn_no);
  MIX(g->current);
  for (int i = 0; i < g->n; i++) {
    MIX(g->p[i].coins);
    MIX(g->p[i].rubies);
    MIX(g->p[i].merchant);
    for (int k = 0; k < NGOODS; k++)
      MIX(g->p[i].goods[k]);
  }
  MIX(g->cdeck->len);
  MIX(g->gdeck->len);
#undef MIX
  return h;
}

Res
h_turn(Game *g, Frame *f)
{
  int pi = f->pi;
  Player *p = &g->p[pi];
  switch (f->step) {
  case 0:
    if (!g->sim) {
      /* Undo restores this and resolves the turn's choices again. */
      game_free(g->turn_start);
      g->turn_start = game_clone(g);
      g_array_set_size(g->turn_choices, 0);
      g->turn_random = 0;
      g->undo_floor = 0;
      g->turn_log_len = g->log->len;
      g->turn_decisions = g->decisions->len;
      g->turn_key = turn_key(g);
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
    f->step = 1;
    return RUN;
  case 1: {
    if (!answered(g)) {
      ask_begin(g, pi, "Your turn: move your merchant, or play a card");
      add_move_options(g, pi);
      guint seen = 0;
      for (guint i = 0; i < p->guild->len; i++) {
        int t = g_array_index(p->guild, int, i);
        if (!(seen & (1u << t)) && guild_playable(g, pi, t))
          ask_add(g, O_GUILD, t, 0, "Guild card instead of moving: %s", guild_names[t])
            ->value = 3;
        seen |= 1u << t;
      }
      add_anytime(g, pi);
      return ASK;
    }
    Opt o = answer(g);
    if (o.id == O_MOVE) {
      g->cur.loc = o.a;
      do_move(g, pi, o.a, o.b);
      call(g, f, 3, P_ARRIVE, pi)->a = o.a;
      return RUN;
    }
    if (o.id == O_GUILD) {
      g->cur.guild = o.a;
      call(g, f, 2, P_GUILD, pi)->a = o.a;
      return RUN;
    }
    return anytime(g, f, 1, o);
  }
  case 2:
    /* The Fountain card gives a whole new turn. */
    f->step = g->ret ? 1 : 3;
    return RUN;
  case 3:
    call(g, f, 4, P_END_WINDOW, pi);
    return RUN;
  default:
    g->cur.actions = g->did_action;
    g->cur.coins = p->coins;
    g->cur.rubies = p->rubies;
    g->cur.tiles = p->tiles;
    if (g->history)
      g_array_append_val(g->history, g->cur);
    return done(g, 0);
  }
}

/* The order players are ranked in at the end: rubies, then coins, then
 * goods (not coffee), then Caravansery cards left.  Equal on all four is a
 * true tie.  Guild cards and coffee do not count. */
#define NRANK 4
static void
rank_key(Game *g, int i, int key[NRANK])
{
  Player *p = &g->p[i];
  key[0] = p->rubies;
  key[1] = p->coins;
  key[2] = goods_total(p);
  key[3] = (int) p->caravan->len;
}

/* Compares two rank keys: > 0 when a ranks higher.  *depth is set to the
 * index of the first key that differs (NRANK when they are equal). */
static int
rank_cmp(const int a[NRANK], const int b[NRANK], int *depth)
{
  for (int k = 0; k < NRANK; k++)
    if (a[k] != b[k]) {
      *depth = k;
      return a[k] > b[k] ? 1 : -1;
    }
  *depth = NRANK;
  return 0;
}

void
finish(Game *g)
{
  int best[NRANK], key[NRANK], depth;
  rank_key(g, 0, best);
  for (int i = 1; i < g->n; i++) {
    rank_key(g, i, key);
    if (rank_cmp(key, best, &depth) > 0)
      memcpy(best, key, sizeof best);
  }
  /* How far down the order it went to beat the closest other player. */
  int deciding = 0;
  g->winners = 0;
  for (int i = 0; i < g->n; i++) {
    rank_key(g, i, key);
    if (rank_cmp(key, best, &depth) == 0)
      g->winners |= 1u << i;
    else
      deciding = MAX(deciding, depth);
  }
  for (int i = 0; i < g->n; i++) {
    if (!(g->winners & (1u << i)))
      continue;
    const char *name = g->p[i].name;
    if (deciding <= 1)
      glog(g, "%s wins with %d rubies and %d coins!", name, best[0], best[1]);
    else if (deciding == 2)
      glog(g, "%s wins with %d rubies and %d coins, and %d goods as the tiebreaker!", name,
           best[0], best[1], best[2]);
    else
      glog(g, "%s wins with %d rubies, %d coins and %d goods, and %d Caravansery cards as "
              "the tiebreaker!",
           name, best[0], best[1], best[2], best[3]);
  }
  if (__builtin_popcount(g->winners) > 1)
    glog(g, "It is a tie: equal on rubies, coins, goods and Caravansery cards.");
  g->ended = TRUE;
  g->prompt_seat = -1;
  g->nopts = 0;
}

/* The whole game: turn after turn until someone has enough rubies and the
 * round is over.  A simulation plays only its own seat's turns and stops
 * after each one. */
Res
h_game(Game *g, Frame *f)
{
  switch (f->step) {
  case 0:
    call(g, f, 1, P_TURN, g->sim ? g->solo_seat : g->current);
    return RUN;
  case 1: {
    g->turn_no++;
    if (g->sim) {
      g->sim_turns++;
      f->step = 0;
      return STOP;
    }
    int pi = g->current;
    if (!g->finishing && g->p[pi].rubies >= RUBIES_TO_END) {
      g->finishing = TRUE;
      glog(g, "%s has %d rubies: this is the last round.", g->p[pi].name, g->p[pi].rubies);
    }
    if (g->finishing && pi == g->n - 1) {
      finish(g);
      f->step = 2;
      return STOP;
    }
    g->current = (pi + 1) % g->n;
    f->step = 0;
    return RUN;
  }
  default:
    return STOP; /* over */
  }
}

/* ------------------------------------------------------------------ */
/* Setup                                                                */

static gboolean
placement_ok(Game *g)
{
  int f = g->cell[L_FOUNTAIN];
  int fr = f / COLS, fc = f % COLS;
  if (g->opts.fountain_center && (fr == 0 || fr == ROWS - 1 || fc == 0 || fc == COLS - 1))
    return FALSE;
  if (!g->opts.gambling_apart)
    return TRUE;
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
    if (placement_ok(g))
      return;
  }
}

Game *
game_new(int nplayers, const char *const *names, const GameOptions *options, guint32 seed)
{
  g_return_val_if_fail(nplayers >= GAME_MIN_PLAYERS && nplayers <= GAME_MAX_PLAYERS, NULL);
  Game *g = g_new0(Game, 1);
  g->n = nplayers;
  if (options)
    g->opts = *options;
  g->seed = seed;
  g->rng = g_rand_new_with_seed(seed);
  g->log = g_ptr_array_new_with_free_func(g_free);
  g->history = g_array_new(FALSE, FALSE, sizeof(GameTurn));
  g->decisions = g_array_new(FALSE, FALSE, sizeof(GameDecision));
  g->o = g_new0(Opt, MAX_OPTS);
  g->turn_choices = g_array_new(FALSE, FALSE, sizeof(int));
  g->solo_seat = g->planner_seat = -1;
  g->answer = -1;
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
      a->owner = i;
      a->exclusive = TRUE;
      hold_assistant(g, g->nasst - 1, i);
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

  call(g, NULL, 0, P_GAME, 0);
  game_resume(g);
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
  g_clear_pointer(&g->decisions, g_array_unref);
  g_clear_pointer(&g->turn_choices, g_array_unref);
  game_free(g->turn_start);
  if (g->rng)
    g_rand_free(g->rng);
  g_free(g->o);
  g_free(g);
}

static GArray *
copy_array(GArray *a)
{
  if (!a)
    return NULL;
  GArray *c = g_array_sized_new(FALSE, FALSE, g_array_get_element_size(a), a->len);
  g_array_append_vals(c, a->data, a->len);
  return c;
}

/* A deep copy of the game state, procedure stack and prompt included.  The
 * copy has no log, history, decision record or turn snapshot. */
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
  c->decisions = NULL;
  c->turn_start = NULL;
  c->turn_choices = copy_array(g->turn_choices);
  return c;
}

/* ------------------------------------------------------------------ */
/* Decisions                                                            */

gboolean
game_choose(Game *g, int option)
{
  if (!g->waiting || option < 0 || option >= g->nopts)
    return FALSE;
  if (!g->sim) {
    GameDecision d = { g->prompt_seat, option };
    g_array_append_val(g->decisions, d);
    g_array_append_val(g->turn_choices, option);
    if (g->prompt_seat != g->current)
      g->undo_floor = g->turn_choices->len; /* not this player's to undo */
  }
  g->answer = option;
  game_resume(g);
  return TRUE;
}

gboolean
game_can_undo(Game *g)
{
  return !g->sim && g->waiting && g->turn_start && g->prompt_seat == g->current &&
         g->turn_choices->len > g->undo_floor;
}

/* Puts the game back as it was when the turn began, keeping what lives
 * outside a turn (log, history, decisions) and the prompt counter, which
 * must keep rising so that answers to old prompts are never taken for new
 * ones. */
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
  g_array_unref(g->turn_choices);
  if (g->rng)
    g_rand_free(g->rng);
  g_free(g->o);

  Game keep = *g;
  *g = *c;
  g_free(c);
  g->log = keep.log;
  g->log_seq = keep.log_seq;
  g->history = keep.history;
  g->decisions = keep.decisions;
  g->turn_start = keep.turn_start;
  g->turn_log_len = keep.turn_log_len;
  g->turn_decisions = keep.turn_decisions;
  g->prompt_id = keep.prompt_id;
}

/* Takes back the last choice: the turn starts over from its snapshot and
 * the choices before the last one are resolved again (the dice and cards
 * come out the same, as the random generator is part of the snapshot). */
gboolean
game_undo(Game *g)
{
  if (!game_can_undo(g))
    return FALSE;
  guint keep = g->turn_choices->len - 1;
  int *kept = g_memdup2(g->turn_choices->data, sizeof(int) * MAX(keep, 1));
  restore_turn_start(g);
  g_ptr_array_set_size(g->log, MIN(g->turn_log_len, g->log->len));
  g->log_seq++; /* the log changed: clients redraw it */
  g_array_set_size(g->decisions, g->turn_decisions);
  game_resume(g);
  for (guint i = 0; i < keep; i++)
    if (!game_choose(g, kept[i]))
      g_error("undo: the turn could not be resolved again");
  g_free(kept);
  return TRUE;
}

const GameDecision *
game_decisions(Game *g, int *n)
{
  *n = g->decisions ? (int) g->decisions->len : 0;
  return g->decisions ? (const GameDecision *) g->decisions->data : NULL;
}

Game *
game_replay(int nplayers, const char *const *names, const GameOptions *options,
            guint32 seed, const GameDecision *d, int n)
{
  Game *g = game_new(nplayers, names, options, seed);
  if (!g)
    return NULL;
  for (int i = 0; i < n; i++) {
    if (!g->waiting || g->prompt_seat != d[i].seat || !game_choose(g, d[i].option)) {
      game_free(g);
      return NULL;
    }
  }
  return g;
}

void
game_run(Game *g, const GameIO *io, gpointer data)
{
  while (g->waiting) {
    int i = io->choose(g, g->prompt_seat, data);
    if (i == GAME_CHOICE_UNDO) {
      if (!game_undo(g))
        g_warning("choose() asked to undo where it cannot");
      continue;
    }
    if (!game_choose(g, i)) {
      g_warning("choose() returned %d for %d options", i, g->nopts);
      game_choose(g, 0);
    }
  }
  if (io->finished)
    io->finished(g, data);
}

/* ------------------------------------------------------------------ */
/* Accessors                                                            */

int game_prompt_id(Game *g) { return g->prompt_id; }
int game_prompt_seat(Game *g) { return g->waiting ? g->prompt_seat : -1; }
const char *game_prompt_text(Game *g) { return g->prompt_text; }
int game_prompt_n(Game *g) { return g->waiting ? g->nopts : 0; }
int game_nplayers(Game *g) { return g->n; }
int game_turn_number(Game *g) { return g->turn_no; }
gboolean game_is_over(Game *g) { return g->ended; }
guint game_winners(Game *g) { return g->winners; }
int game_rubies(Game *g, int seat) { return g->p[seat].rubies; }
guint32 game_seed(Game *g) { return g->seed; }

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
card_count_ok(GArray *deck, GArray *disc, Player *ps, int n, gboolean caravan, int expect,
              GString *err)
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
    if (p->coins < 0 || p->coins > RESOURCE_MAX || p->coffee < 0 || p->coffee > RESOURCE_MAX) {
      g_string_append_printf(err, "%s: coins %d coffee %d\n", p->name, p->coins, p->coffee);
      ok = FALSE;
    }
    for (int k = 0; k < NGOODS; k++)
      if (p->goods[k] < 0 || p->goods[k] > cap(p)) {
        g_string_append_printf(err, "%s: %d %s (cap %d)\n", p->name, p->goods[k],
                               good_names[k], cap(p));
        ok = FALSE;
      }
    if (p->extensions < 0 || p->extensions > 3 || p->merchant < 1 || p->merchant > NLOC ||
        p->cousin < 1 || p->cousin > NLOC) {
      g_string_append_printf(err, "%s: bad position/extensions\n", p->name);
      ok = FALSE;
    }
  }
  for (int i = 0; i < g->nasst; i++) {
    Assistant *a = &g->asst[i];
    if (a->loc < 0 || a->loc > NLOC || (a->loc == 0 && (a->holder < 0 || a->holder >= g->n))) {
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
  if (!g->ended && (g->depth < 1 || g->stack[0].proc != P_GAME)) {
    g_string_append(err, "the procedure stack is broken\n");
    ok = FALSE;
  }
  return ok;
}

const char *const *
game_log(Game *g, int *n)
{
  *n = g->log ? (int) g->log->len : 0;
  return g->log ? (const char *const *) g->log->pdata : NULL;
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
