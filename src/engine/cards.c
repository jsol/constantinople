/* Caravansery and Guild cards. */
#include "engine/game-private.h"

static gboolean
any_gainable(const Player *p)
{
  for (int k = 0; k < NGOODS; k++)
    if (p->goods[k] < cap(p))
      return TRUE;
  return FALSE;
}

gboolean
caravan_anytime_ok(Game *g, int pi, int type)
{
  Player *p = &g->p[pi];
  switch (type) {
  case C_GOOD:
    return any_gainable(p);
  case C_COINS5:
  case C_COFFEE2:
  case C_DICE_RESOURCES:
    return TRUE;
  case C_REDO_PALACE:
    return (g->did_action & (1u << L_PALACE)) != 0 && ruby_left(g, L_PALACE);
  case C_REDO_POST:
    return (g->did_action & (1u << L_POST)) != 0;
  case C_REDO_GEMSTONE:
    return (g->did_action & (1u << L_GEMSTONE)) != 0 && ruby_left(g, L_GEMSTONE);
  case C_REDO_WAINWRIGHT:
    return (g->did_action & (1u << L_WAINWRIGHT)) != 0;
  case C_REDO_COFFEE_HOUSE:
    return (g->did_action & (1u << L_COFFEE_HOUSE)) != 0 && ruby_left(g, L_COFFEE_HOUSE);
  case C_COUSIN:
    return p->cousin != L_POLICE;
  case C_RETURN_ASSISTANT:
    return exclusive_on_board(g, pi) > 0;
  case C_GUILD_FOR_COFFEE:
    return p->coffee >= 2 && g->gdeck->len + g->gdisc->len > 0;
  case C_COFFEE_COINS:
    return p->coffee >= 1;
  case C_EXCHANGE:
    return goods_total(p) + p->coffee > 0;
  default:
    /* Movement cards, the die card and the market card are offered where
     * they apply. */
    return FALSE;
  }
}


/* Two dice: each one gives something. */
Res
h_dice_resources(Game *g, Frame *f)
{
  int pi = f->pi;
  if (f->step == 0) {
    if (fogged(g)) {
      g->ev_dice_resources++;
      return done(g, 0);
    }
    call_roll_dice(g, f, 1, pi, FALSE, "resource roll");
    return RUN;
  }
  for (int i = 0; i < 2; i++) {
    switch (g->roll_d[i]) {
    case 1:
      gain_coins(g, pi, 2);
      break;
    case 2:
      gain_good(g, pi, YELLOW, 1);
      break;
    case 3:
      gain_good(g, pi, GREEN, 1);
      break;
    case 4:
      gain_good(g, pi, RED, 1);
      break;
    case 5:
      gain_good(g, pi, BLUE, 1);
      break;
    case 6:
      gain_coffee(g, pi, 1);
      break;
    }
  }
  return done(g, 0);
}

/* Up to 3 goods or coffee given away (n), as many taken back (i). */
Res
h_exchange(Game *g, Frame *f)
{
  int pi = f->pi;
  Player *p = &g->p[pi];
  switch (f->step) {
  case 0:
    if (f->n >= 3) {
      f->step = 1;
      return RUN;
    }
    if (!answered(g)) {
      ask_begin(g, pi, "Exchange: give away up to 3 goods/coffee (%d given)", f->n);
      for (int k = 0; k < NGOODS; k++)
        if (p->goods[k] > 0)
          ask_add(g, O_PAY_GOOD, k, 0, "Give 1 %s", good_names[k]);
      if (p->coffee > 0)
        ask_add(g, O_PAY_GOOD, COFFEE, 0, "Give 1 coffee");
      if (f->n > 0)
        ask_add(g, O_DONE, 0, 0, "Done giving")->value = 2;
      if (g->nopts > 0)
        return ASK;
      f->step = 1;
      return RUN;
    }
    {
      Opt o = answer(g);
      if (o.id == O_DONE) {
        f->step = 1;
        return RUN;
      }
      if (o.a == COFFEE)
        p->coffee--;
      else
        p->goods[o.a]--;
      glog(g, "%s gives 1 %s.", p->name, good_names[o.a]);
      f->n++;
      return RUN;
    }
  case 1: {
    if (f->i >= f->n)
      return done(g, 0);
    char q[96];
    g_snprintf(q, sizeof q, "Exchange: take a good or coffee (%d of %d)", f->i + 1, f->n);
    call_choose_good(g, f, 2, pi, q, TRUE, TRUE);
    return RUN;
  }
  default:
    if (g->ret < 0)
      return done(g, 0);
    gain_good(g, pi, g->ret, 1);
    f->i++;
    f->step = 1;
    return RUN;
  }
}

/* a: the card. */
Res
h_caravan(Game *g, Frame *f)
{
  int pi = f->pi, type = f->a;
  Player *p = &g->p[pi];
  static const int redo[NCARAVAN] = {
    [C_REDO_PALACE] = L_PALACE,         [C_REDO_POST] = L_POST,
    [C_REDO_GEMSTONE] = L_GEMSTONE,     [C_REDO_WAINWRIGHT] = L_WAINWRIGHT,
    [C_REDO_COFFEE_HOUSE] = L_COFFEE_HOUSE,
  };
  switch (f->step) {
  case 0:
    break;
  case 1: /* the good of C_GOOD */
    gain_good(g, pi, g->ret, 1);
    return done(g, 0);
  default:
    return done(g, 0);
  }
  discard_caravan(g, pi, type);
  switch (type) {
  case C_GOOD:
    call_choose_good(g, f, 1, pi, "Take which good?", FALSE, TRUE);
    return RUN;
  case C_COINS5:
    gain_coins(g, pi, 5);
    break;
  case C_REDO_PALACE:
  case C_REDO_POST:
  case C_REDO_GEMSTONE:
  case C_REDO_WAINWRIGHT:
  case C_REDO_COFFEE_HOUSE:
    call(g, f, 2, P_LOCATION, pi)->a = redo[type];
    return RUN;
  case C_COUSIN:
    send_cousin_home(g, pi);
    glog(g, "%s's cousin returns to the Police Station.", p->name);
    call(g, f, 2, P_COUSIN_REWARD, pi);
    return RUN;
  case C_RETURN_ASSISTANT:
    g_strlcpy(call(g, f, 2, P_RETURN_ASSISTANT, pi)->text,
              "Which assistant returns to your merchant?", sizeof f->text);
    return RUN;
  case C_COFFEE2:
    gain_coffee(g, pi, 2);
    break;
  case C_GUILD_FOR_COFFEE:
    p->coffee -= 2;
    glog(g, "%s pays 2 coffee.", p->name);
    draw_guild(g, pi);
    break;
  case C_COFFEE_COINS:
    p->coffee -= 1;
    glog(g, "%s pays 1 coffee.", p->name);
    gain_coins(g, pi, 8);
    break;
  case C_DICE_RESOURCES:
    call(g, f, 2, P_DICE_RESOURCES, pi);
    return RUN;
  case C_EXCHANGE:
    call(g, f, 2, P_EXCHANGE, pi);
    return RUN;
  default:
    g_error("caravansery card %d cannot be played here", type);
  }
  return done(g, 0);
}

static gboolean
mosque_card_ok(Game *g, int pi, int a, int b)
{
  return mosque_tile_available(g, pi, a, 1) || mosque_tile_available(g, pi, b, 1);
}

gboolean
guild_playable(Game *g, int pi, int type)
{
  Player *p = &g->p[pi];
  switch (type) {
  case G_WHEELBARROW:
    return p->extensions < 3;
  case G_SELL15:
    return p->goods[RED] && p->goods[GREEN] && p->goods[YELLOW];
  case G_SELL20:
    return p->goods[RED] && p->goods[BLUE] && p->goods[GREEN];
  case G_PALACE:
    return goods_total(p) >= 6 && ruby_left(g, L_PALACE);
  case G_SMALL_MOSQUE:
    return mosque_card_ok(g, pi, RED, GREEN);
  case G_GREAT_MOSQUE:
    return mosque_card_ok(g, pi, YELLOW, BLUE);
  case G_GEMSTONE:
    return p->coins >= 15 && ruby_left(g, L_GEMSTONE);
  case G_COFFEE_HOUSE:
    return p->coffee >= (g->coffee_price + 1) / 2 && ruby_left(g, L_COFFEE_HOUSE);
  case G_UNKNOWN:
    return FALSE;
  default:
    return TRUE;
  }
}

/* a, b: the two tile colours. */
Res
h_mosque_card(Game *g, Frame *f)
{
  if (!answered(g)) {
    ask_begin(g, f->pi, "Take which mosque tile (pay 1 good of its colour)?");
    int colors[2] = { f->a, f->b };
    for (int i = 0; i < 2; i++)
      if (mosque_tile_available(g, f->pi, colors[i], 1))
        ask_add(g, O_TILE, colors[i], 0, "The %s tile", good_names[colors[i]])->value = 10;
    return ASK;
  }
  take_mosque_tile(g, f->pi, answer(g).a);
  return done(g, 0);
}

enum {
  GS_START,
  GS_DONE,
  GS_NEW_TURN,
  GS_BLACK_MARKET,
  GS_BLUE_ROLL,
  GS_LOCATION,
  GS_LOCATION_DONE,
  GS_PALACE,
  GS_PALACE_PAID,
  GS_TAVERN_FIRST,
  GS_TAVERN_SECOND,
};

static Res
goods_choice(Game *g, Frame *f, int n)
{
  Frame *c = call(g, f, GS_DONE, P_GOODS_CHOICE, f->pi);
  c->n = n;
  g_strlcpy(c->text, "Take a good of your choice", sizeof c->text);
  return RUN;
}

/* a: the card.  Returns TRUE when the player gets a new turn afterwards.
 * i: goods paid (Palace card), c: discount left (Tavern card). */
Res
h_guild(Game *g, Frame *f)
{
  int pi = f->pi, type = f->a;
  Player *p = &g->p[pi];
  switch (f->step) {
  case GS_START:
    break;
  case GS_DONE:
    return done(g, FALSE);
  case GS_NEW_TURN:
    return done(g, TRUE);
  case GS_BLACK_MARKET:
    if (!answered(g)) {
      ask_begin(g, pi, "Take 2 of which good?");
      for (int k = 0; k < BLUE; k++)
        ask_add(g, O_GOOD, k, 0, "2 %s", good_names[k])->value = p->goods[k] < cap(p) ? 2 : 0;
      return ASK;
    }
    gain_good(g, pi, answer(g).a, 2);
    if (fogged(g)) {
      g->ev_blue_roll++;
      return done(g, FALSE);
    }
    call_roll_dice(g, f, GS_BLUE_ROLL, pi, FALSE, "blue goods");
    return RUN;
  case GS_BLUE_ROLL: {
    int s = g->ret;
    int blue = s >= 7 ? 3 : s >= 4 ? 1 : 0;
    if (blue)
      gain_good(g, pi, BLUE, blue);
    return done(g, FALSE);
  }
  case GS_LOCATION:
    if (!answered(g)) {
      ask_begin(g, pi, "Carry out the action of which location?");
      for (int l = 1; l <= NLOC; l++)
        ask_add(g, O_LOC, l, 0, "%s (%d)", loc_names[l], l)->loc = l;
      return ASK;
    } else {
      int loc = answer(g).a;
      glog(g, "%s carries out the %s action.", p->name, loc_names[loc]);
      call(g, f, GS_LOCATION_DONE, P_LOCATION, pi)->a = loc;
      return RUN;
    }
  case GS_LOCATION_DONE:
    if (p->cousin != L_POLICE) {
      send_cousin_home(g, pi);
      glog(g, "%s's cousin returns to the Police Station.", p->name);
    }
    return done(g, FALSE);
  case GS_PALACE:
    if (f->i < 6) {
      char q[64];
      g_snprintf(q, sizeof q, "Pay which good (%d of 6)?", f->i + 1);
      call_choose_good(g, f, GS_PALACE_PAID, pi, q, FALSE, FALSE);
      return RUN;
    }
    gain_ruby(g, pi, L_PALACE, "from the Sultan's Palace");
    ruby_taken(g, L_PALACE);
    return done(g, FALSE);
  case GS_PALACE_PAID:
    p->goods[g->ret]--;
    glog(g, "%s pays 1 %s.", p->name, good_names[g->ret]);
    f->i++;
    f->step = GS_PALACE;
    return RUN;
  case GS_TAVERN_FIRST:
    f->c = g->ret;
    f->step = GS_TAVERN_SECOND;
    return RUN;
  case GS_TAVERN_SECOND:
    if (!answered(g)) {
      ask_begin(g, pi, "Carry out a second Tavern action?");
      ask_add(g, O_TAVERN, 0, 0, "Yes")->value = 2;
      ask_add(g, O_SKIP, 0, 0, "No");
      return ASK;
    }
    if (answer(g).id != O_TAVERN)
      return done(g, FALSE);
    call(g, f, GS_DONE, P_TAVERN, pi)->a = f->c;
    return RUN;
  }

  remove_card(p->guild, type);
  g_array_append_val(g->gdisc, type);
  glog(g, "%s plays the Guild card \"%s\".", p->name, guild_names[type]);

  switch (type) {
  case G_WHEELBARROW:
    extend_wheelbarrow(g, pi);
    break;
  case G_MAX_RED:
  case G_MAX_YELLOW:
  case G_MAX_GREEN: {
    int good = type == G_MAX_RED ? RED : type == G_MAX_YELLOW ? YELLOW : GREEN;
    gain_good(g, pi, good, cap(p) - p->goods[good]);
    return goods_choice(g, f, 3);
  }
  case G_COINS_GOODS:
    gain_coins(g, pi, 4);
    return goods_choice(g, f, 3);
  case G_CARAVAN3:
    for (int i = 0; i < 3; i++)
      draw_caravan(g, pi);
    break;
  case G_FOUNTAIN_TURN:
    p->merchant = L_FOUNTAIN;
    glog(g, "%s's merchant returns to the Fountain.", p->name);
    call(g, f, GS_NEW_TURN, P_FOUNTAIN_RETURN, pi);
    return RUN;
  case G_BLACK_MARKET:
    f->step = GS_BLACK_MARKET;
    return RUN;
  case G_TEA_HOUSE: {
    Frame *c = call(g, f, GS_DONE, P_TEA_HOUSE, pi);
    c->a = FALSE;
    c->b = 2;
    return RUN;
  }
  case G_SELL15:
  case G_SELL20: {
    int other = type == G_SELL15 ? YELLOW : BLUE;
    p->goods[RED]--;
    p->goods[GREEN]--;
    p->goods[other]--;
    glog(g, "%s pays 1 red, 1 green and 1 %s.", p->name, good_names[other]);
    gain_coins(g, pi, type == G_SELL15 ? 15 : 20);
    break;
  }
  case G_LOCATION:
    f->step = GS_LOCATION;
    return RUN;
  case G_PALACE:
    f->step = GS_PALACE;
    return RUN;
  case G_SMALL_MOSQUE:
  case G_GREAT_MOSQUE: {
    Frame *c = call(g, f, GS_DONE, P_MOSQUE_CARD, pi);
    c->a = type == G_SMALL_MOSQUE ? RED : YELLOW;
    c->b = type == G_SMALL_MOSQUE ? GREEN : BLUE;
    return RUN;
  }
  case G_GEMSTONE:
    p->coins -= 15;
    glog(g, "%s pays 15 coins.", p->name);
    gain_ruby(g, pi, L_GEMSTONE, "from the Gemstone Dealer");
    ruby_taken(g, L_GEMSTONE);
    gain_coffee(g, pi, p->rubies);
    break;
  case G_COFFEE5:
    gain_coffee(g, pi, 5);
    break;
  case G_COFFEE_GUILD:
    gain_coffee(g, pi, 1);
    draw_guild(g, pi);
    draw_guild(g, pi);
    break;
  case G_TAVERN:
    call(g, f, GS_TAVERN_FIRST, P_TAVERN, pi)->a = 1;
    return RUN;
  case G_COFFEE_HOUSE: {
    int cost = (g->coffee_price + 1) / 2;
    p->coffee -= cost;
    glog(g, "%s pays %d coffee.", p->name, cost);
    gain_ruby(g, pi, L_COFFEE_HOUSE, "from the Coffee House");
    ruby_taken(g, L_COFFEE_HOUSE);
    break;
  }
  }
  return done(g, FALSE);
}
