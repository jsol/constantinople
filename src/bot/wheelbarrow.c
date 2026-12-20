#include "bot/wheelbarrow.h"

#include "engine/game-private.h"

#include <stdlib.h>

struct WheelBot {
  WheelMode mode;
  int goal;      /* location being worked towards, 0 = none */
  int overrides;
};

WheelBot *
wheel_new(WheelMode mode)
{
  WheelBot *w = g_new0(WheelBot, 1);
  w->mode = mode;
  return w;
}

void
wheel_free(WheelBot *w)
{
  g_free(w);
}

int
wheel_overrides(WheelBot *w)
{
  return w->overrides;
}

/* ------------------------------------------------------------------ */
/* Board helpers                                                        */

static int
dist(Game *g, int a, int b)
{
  int ca = g->cell[a], cb = g->cell[b];
  return abs(ca / COLS - cb / COLS) + abs(ca % COLS - cb % COLS);
}

static int
held(Game *g, int pi)
{
  int n = 0;
  for (int i = 0; i < g->nasst; i++)
    if (g->asst[i].loc == 0 && g->asst[i].holder == pi)
      n++;
  return n;
}

static gboolean
own_assistant_at(Game *g, int pi, int loc)
{
  for (int i = 0; i < g->nasst; i++)
    if (g->asst[i].loc == loc && g->asst[i].owner == pi && g->asst[i].exclusive)
      return TRUE;
  return FALSE;
}

/* Can the merchant carry out the action there, assistant-wise? */
static gboolean
can_act(Game *g, int pi, int loc)
{
  return loc == L_FOUNTAIN || held(g, pi) > 0 || own_assistant_at(g, pi, loc);
}

static int
mosque_of(int good)
{
  return good <= GREEN ? L_SMALL_MOSQUE : L_GREAT_MOSQUE;
}

static int
partner(int good)
{
  return good == RED ? GREEN : good == GREEN ? RED : good == YELLOW ? BLUE : YELLOW;
}

static gboolean
tile_open(Game *g, int pi, int good)
{
  return !(g->p[pi].tiles & TILE(good)) && g->mosque_taken[good] < 4;
}

/* How much a tile is worth to the plan: a pair is a ruby. */
static int
tile_score(Game *g, int pi, int good)
{
  if (g->p[pi].tiles & TILE(partner(good)))
    return 3;
  return good == BLUE ? 2 : 1;
}

static const int warehouse[NGOODS] = { L_FABRIC, L_SPICE, L_FRUIT, 0 };

/* Coins the goods on hand would fetch at a market (0 when unknown). */
static int
sale_value(Game *g, int pi, int m)
{
  int seq = g->mactive[m], n = 0;
  if (seq < 0)
    return 0;
  for (int k = 0; k < NGOODS; k++)
    n += MIN(g->p[pi].goods[k], market_seq_count(m, seq, k));
  return n ? market_coins(m, MIN(n, 5)) : 0;
}

/* ------------------------------------------------------------------ */
/* The plan                                                             */

/* WHEEL_PAIR: is the Small Mosque pair a short, sure thing right now? */
static gboolean
pair_on(Game *g, int pi, gboolean anywhere)
{
  Player *p = &g->p[pi];
  if (!anywhere && (dist(g, L_FABRIC, L_SPICE) > 2 || dist(g, L_FABRIC, L_SMALL_MOSQUE) > 2 ||
      dist(g, L_SPICE, L_SMALL_MOSQUE) > 2))
    return FALSE;
  if ((p->tiles & TILE(RED)) && (p->tiles & TILE(GREEN)))
    return FALSE; /* done */
  for (int k = RED; k <= GREEN; k++)
    if (!(p->tiles & TILE(k)) &&
        (!tile_open(g, pi, k) || mosque_requirement(g, k) > cap(p)))
      return FALSE; /* someone got in the way */
  return TRUE;
}

static gboolean
is_chain(WheelBot *w)
{
  return w->mode == WHEEL_CHAIN || w->mode == WHEEL_CHAIN_ALL;
}

/* WHEEL_CHAIN after the pair: is the blue tile still the plan? */
static gboolean
chasing_blue(WheelBot *w, Game *g, int pi)
{
  Player *p = &g->p[pi];
  if (!is_chain(w) || !(p->tiles & TILE(RED)) || !(p->tiles & TILE(GREEN)))
    return FALSE;
  return tile_open(g, pi, BLUE) && mosque_requirement(g, BLUE) <= cap(p);
}

static gboolean
want_blue(WheelBot *w, Game *g, int pi)
{
  Player *p = &g->p[pi];
  return chasing_blue(w, g, pi) && p->goods[BLUE] < mosque_requirement(g, BLUE) &&
         p->goods[BLUE] < cap(p);
}

static int
pick_blue_goal(Game *g, int pi)
{
  Player *p = &g->p[pi];
  if (p->goods[BLUE] >= mosque_requirement(g, BLUE))
    return L_GREAT_MOSQUE;
  /* The Tea House pays about 7 coins with the red tile; the Black Market
   * gives about 1.6 blue goods, and coins buy more at the warehouses. */
  if (p->coins < 2)
    return L_TEA_HOUSE;
  return L_BLACK_MARKET;
}

static int
pick_pair_goal(WheelBot *w, Game *g, int pi)
{
  Player *p = &g->p[pi];
  if (chasing_blue(w, g, pi))
    return pick_blue_goal(g, pi);
  if (!pair_on(g, pi, w->mode == WHEEL_CHAIN_ALL))
    return 0;
  for (int k = RED; k <= GREEN; k++)
    if (tile_open(g, pi, k) && p->goods[k] >= mosque_requirement(g, k))
      return L_SMALL_MOSQUE;
  int goal = 0;
  for (int k = RED; k <= GREEN; k++)
    if (!(p->tiles & TILE(k)) && p->goods[k] < mosque_requirement(g, k) &&
        (!goal || dist(g, p->merchant, warehouse[k]) < dist(g, p->merchant, goal)))
      goal = warehouse[k];
  return goal;
}

static int
pick_goal(WheelBot *w, Game *g, int pi)
{
  Player *p = &g->p[pi];
  if (w->mode == WHEEL_PAIR || is_chain(w))
    return pick_pair_goal(w, g, pi);
  gboolean extending = w->mode == WHEEL_FULL && p->extensions < 3;
  /* 1. Extend the wheelbarrow whenever it can be paid for. */
  if (extending && p->coins >= 7)
    return L_WAINWRIGHT;
  /* 2. Take a mosque tile that can be taken now. */
  int best = -1, best_score = 0;
  for (int k = 0; k < NGOODS; k++)
    if (tile_open(g, pi, k) && p->goods[k] >= mosque_requirement(g, k) &&
        tile_score(g, pi, k) > best_score) {
      best = k;
      best_score = tile_score(g, pi, k);
    }
  if (best >= 0)
    return mosque_of(best);
  /* 3. Money: the plan costs 21 coins, and broke merchants stall. */
  if (p->coins < 3 || (extending && p->coins < 7)) {
    int small = sale_value(g, pi, 0), large = sale_value(g, pi, 1);
    if (MAX(small, large) >= 5)
      return large >= small ? L_LARGE_MARKET : L_SMALL_MARKET;
  }
  /* 4. Fill up for a tile that fits in the wheelbarrow. */
  int goal = 0;
  for (int k = 0; k < NGOODS; k++) {
    int need = mosque_requirement(g, k);
    if (warehouse[k] && tile_open(g, pi, k) && need <= cap(p) && p->goods[k] < need &&
        (!goal || dist(g, p->merchant, warehouse[k]) < dist(g, p->merchant, goal)))
      goal = warehouse[k];
  }
  return goal;
}

/* Where to go when the goal cannot be acted on: collect an assistant. */
static int
recover(Game *g, int pi)
{
  Player *p = &g->p[pi];
  int best = L_FOUNTAIN, bd = dist(g, p->merchant, L_FOUNTAIN) + 1;
  for (int i = 0; i < g->nasst; i++) {
    Assistant *a = &g->asst[i];
    if (a->owner == pi && a->exclusive && a->loc > 0 && a->loc != p->merchant &&
        dist(g, p->merchant, a->loc) < bd) {
      best = a->loc;
      bd = dist(g, p->merchant, a->loc);
    }
  }
  return best;
}

static int
find(Game *g, OptId id)
{
  for (int i = 0; i < g->nopts; i++)
    if (g->o[i].id == id)
      return i;
  return -1;
}

static int
steer(WheelBot *w, Game *g, int pi, int suggested)
{
  Player *p = &g->p[pi];
  int goal = pick_goal(w, g, pi);
  if (goal && !can_act(g, pi, goal))
    goal = recover(g, pi);
  w->goal = goal;
  if (!goal)
    return suggested;
  /* The moves that get closest; among them, what the other bot wanted. */
  int best_d = 99;
  for (int i = 0; i < g->nopts; i++)
    if (g->o[i].id == O_MOVE && g->o[i].a != p->merchant)
      best_d = MIN(best_d, dist(g, g->o[i].a, goal));
  if (best_d == 99 || best_d >= dist(g, p->merchant, goal))
    return suggested; /* no move gets closer */
  /* The other bot's move is fine if it reaches the goal, or, when the goal
   * is out of reach this turn, if it gets closer: that leaves it free to
   * make the stop on the way useful. */
  if (suggested >= 0 && suggested < g->nopts && g->o[suggested].id == O_MOVE) {
    int d = dist(g, g->o[suggested].a, goal);
    if (d == best_d || (best_d > 0 && d < dist(g, p->merchant, goal)))
      return suggested;
  }
  /* Prefer ordinary moves to ones that spend a card. */
  int pick = -1;
  for (int i = 0; i < g->nopts; i++)
    if (g->o[i].id == O_MOVE && g->o[i].a != p->merchant &&
        dist(g, g->o[i].a, goal) == best_d &&
        (pick < 0 || (g->o[pick].b != MV_NORMAL && g->o[i].b == MV_NORMAL)))
      pick = i;
  w->overrides++;
  return pick;
}

int
wheel_choose(WheelBot *w, Game *g, int seat, int suggested)
{
  Player *p = &g->p[seat];
  int i;
  if (find(g, O_MOVE) >= 0)
    return steer(w, g, seat, suggested);
  /* Purchases the plan is about, wherever they come up. */
  if (w->mode == WHEEL_FULL && (i = find(g, O_UPGRADE)) >= 0)
    return i;
  /* Blue goods, wherever they can be had. */
  if (want_blue(w, g, seat)) {
    const char *q = g->prompt_text;
    if (g_str_has_prefix(q, "Green tile: pay") && (i = find(g, O_PAY_COINS)) >= 0)
      return i;
    if ((g_str_has_prefix(q, "Green tile: take") || g_str_has_prefix(q, "Smuggler:")) &&
        (i = find(g, O_GOOD)) >= 0)
      for (int k = 0; k < g->nopts; k++)
        if (g->o[k].id == O_GOOD && g->o[k].a == BLUE)
          return k;
    if (g_str_has_prefix(q, "The Smuggler") && (i = find(g, O_USE)) >= 0)
      return i;
  }
  if (chasing_blue(w, g, seat) && w->goal == L_GREAT_MOSQUE && find(g, O_TILE) >= 0) {
    for (int k = 0; k < g->nopts; k++)
      if (g->o[k].id == O_TILE && g->o[k].a == BLUE)
        return k;
  }
  if (find(g, O_TILE) >= 0 &&
      ((w->mode != WHEEL_PAIR && !is_chain(w)) || w->goal == L_SMALL_MOSQUE)) {
    int best = -1;
    for (int k = 0; k < g->nopts; k++)
      if (g->o[k].id == O_TILE &&
          (best < 0 || tile_score(g, seat, g->o[k].a) > tile_score(g, seat, g->o[best].a)))
        best = k;
    return best;
  }
  /* At the goal: make sure the action happens. */
  if (w->goal && p->merchant == w->goal && find(g, O_SELL) >= 0) {
    int best = -1;
    for (int k = 0; k < g->nopts; k++)
      if (g->o[k].id == O_SELL && (best < 0 || g->o[k].value > g->o[best].value))
        best = k;
    return best;
  }
  if (w->goal && p->merchant == w->goal) {
    if ((i = find(g, O_DROP)) >= 0 || (i = find(g, O_PICKUP)) >= 0 ||
        (i = find(g, O_PAY)) >= 0 || (i = find(g, O_ACT)) >= 0)
      return i;
  }
  return suggested;
}
