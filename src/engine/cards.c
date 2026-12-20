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

static void
dice_resources(Game *g, int pi)
{
  int d[2];
  if (fogged(g)) {
    g->ev_dice_resources++;
    return;
  }
  roll_dice(g, pi, FALSE, "resource roll", d);
  for (int i = 0; i < 2; i++) {
    switch (d[i]) {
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
}

static void
exchange(Game *g, int pi)
{
  Player *p = &g->p[pi];
  int n = 0;
  while (n < 3) {
    ask_begin(g, pi, "Exchange: give away up to 3 goods/coffee (%d given)", n);
    for (int k = 0; k < NGOODS; k++)
      if (p->goods[k] > 0)
        ask_add(g, O_PAY_GOOD, k, 0, "Give 1 %s", good_names[k]);
    if (p->coffee > 0)
      ask_add(g, O_PAY_GOOD, COFFEE, 0, "Give 1 coffee");
    if (n > 0)
      ask_add(g, O_DONE, 0, 0, "Done giving")->value = 2;
    if (g->nopts == 0)
      break;
    Opt o = ask(g);
    if (o.id == O_DONE)
      break;
    if (o.a == COFFEE)
      p->coffee--;
    else
      p->goods[o.a]--;
    glog(g, "%s gives 1 %s.", p->name, good_names[o.a]);
    n++;
  }
  for (int i = 0; i < n; i++) {
    char q[96];
    g_snprintf(q, sizeof q, "Exchange: take a good or coffee (%d of %d)",
               i + 1, n);
    int k = choose_good(g, pi, q, TRUE, TRUE);
    if (k < 0)
      break;
    gain_good(g, pi, k, 1);
  }
}

void
play_caravan(Game *g, int pi, int type)
{
  Player *p = &g->p[pi];
  discard_caravan(g, pi, type);
  switch (type) {
  case C_GOOD:
    gain_good(g, pi, choose_good(g, pi, "Take which good?", FALSE, TRUE), 1);
    break;
  case C_COINS5:
    gain_coins(g, pi, 5);
    break;
  case C_REDO_PALACE:
    location_action(g, pi, L_PALACE, CTX_REDO);
    break;
  case C_REDO_POST:
    location_action(g, pi, L_POST, CTX_REDO);
    break;
  case C_REDO_GEMSTONE:
    location_action(g, pi, L_GEMSTONE, CTX_REDO);
    break;
  case C_REDO_WAINWRIGHT:
    location_action(g, pi, L_WAINWRIGHT, CTX_REDO);
    break;
  case C_REDO_COFFEE_HOUSE:
    location_action(g, pi, L_COFFEE_HOUSE, CTX_REDO);
    break;
  case C_COUSIN:
    send_cousin_home(g, pi);
    glog(g, "%s's cousin returns to the Police Station.", p->name);
    cousin_reward(g, pi);
    break;
  case C_RETURN_ASSISTANT:
    return_assistant_choice(g, pi, "Which assistant returns to your merchant?");
    break;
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
    dice_resources(g, pi);
    break;
  case C_EXCHANGE:
    exchange(g, pi);
    break;
  default:
    g_error("caravansery card %d cannot be played here", type);
  }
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

static void
max_and_goods(Game *g, int pi, int good)
{
  Player *p = &g->p[pi];
  gain_good(g, pi, good, cap(p) - p->goods[good]);
  gain_goods_choice(g, pi, 3, "Take a good of your choice");
}

static void
mosque_card(Game *g, int pi, int a, int b)
{
  ask_begin(g, pi, "Take which mosque tile (pay 1 good of its colour)?");
  int colors[2] = { a, b };
  for (int i = 0; i < 2; i++)
    if (mosque_tile_available(g, pi, colors[i], 1))
      ask_add(g, O_TILE, colors[i], 0, "The %s tile", good_names[colors[i]])
        ->value = 10;
  take_mosque_tile(g, pi, ask(g).a);
}

/* Returns TRUE when the player gets a new turn afterwards. */
gboolean
play_guild(Game *g, int pi, int type)
{
  Player *p = &g->p[pi];
  remove_card(p->guild, type);
  g_array_append_val(g->gdisc, type);
  glog(g, "%s plays the Guild card \"%s\".", p->name, guild_names[type]);

  switch (type) {
  case G_WHEELBARROW:
    extend_wheelbarrow(g, pi);
    break;
  case G_MAX_RED:
    max_and_goods(g, pi, RED);
    break;
  case G_MAX_YELLOW:
    max_and_goods(g, pi, YELLOW);
    break;
  case G_MAX_GREEN:
    max_and_goods(g, pi, GREEN);
    break;
  case G_COINS_GOODS:
    gain_coins(g, pi, 4);
    gain_goods_choice(g, pi, 3, "Take a good of your choice");
    break;
  case G_CARAVAN3:
    for (int i = 0; i < 3; i++)
      draw_caravan(g, pi);
    break;
  case G_FOUNTAIN_TURN:
    p->merchant = L_FOUNTAIN;
    glog(g, "%s's merchant returns to the Fountain.", p->name);
    fountain_return(g, pi);
    return TRUE;
  case G_BLACK_MARKET: {
    ask_begin(g, pi, "Take 2 of which good?");
    for (int k = 0; k < BLUE; k++)
      ask_add(g, O_GOOD, k, 0, "2 %s", good_names[k])->value =
        p->goods[k] < cap(p) ? 2 : 0;
    gain_good(g, pi, ask(g).a, 2);
    if (fogged(g)) {
      g->ev_blue_roll++;
      break;
    }
    int s = roll_dice(g, pi, FALSE, "blue goods", NULL);
    int blue = s >= 7 ? 3 : s >= 4 ? 1 : 0;
    if (blue)
      gain_good(g, pi, BLUE, blue);
    break;
  }
  case G_TEA_HOUSE:
    tea_house(g, pi, FALSE, 2);
    break;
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
  case G_LOCATION: {
    ask_begin(g, pi, "Carry out the action of which location?");
    for (int l = 1; l <= NLOC; l++)
      ask_add(g, O_LOC, l, 0, "%s (%d)", loc_names[l], l)->loc = l;
    int loc = ask(g).a;
    glog(g, "%s carries out the %s action.", p->name, loc_names[loc]);
    location_action(g, pi, loc, CTX_GUILD);
    if (p->cousin != L_POLICE) {
      send_cousin_home(g, pi);
      glog(g, "%s's cousin returns to the Police Station.", p->name);
    }
    break;
  }
  case G_PALACE:
    for (int i = 0; i < 6; i++) {
      char q[64];
      g_snprintf(q, sizeof q, "Pay which good (%d of 6)?", i + 1);
      int k = choose_good(g, pi, q, FALSE, FALSE);
      p->goods[k]--;
      glog(g, "%s pays 1 %s.", p->name, good_names[k]);
    }
    gain_ruby(g, pi, L_PALACE, "from the Sultan's Palace");
    ruby_taken(g, L_PALACE);
    break;
  case G_SMALL_MOSQUE:
    mosque_card(g, pi, RED, GREEN);
    break;
  case G_GREAT_MOSQUE:
    mosque_card(g, pi, YELLOW, BLUE);
    break;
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
  case G_TAVERN: {
    int discount = 1;
    tavern_action(g, pi, &discount);
    ask_begin(g, pi, "Carry out a second Tavern action?");
    ask_add(g, O_TAVERN, 0, 0, "Yes")->value = 2;
    ask_add(g, O_SKIP, 0, 0, "No");
    if (ask(g).id == O_TAVERN)
      tavern_action(g, pi, &discount);
    break;
  }
  case G_COFFEE_HOUSE: {
    int cost = (g->coffee_price + 1) / 2;
    p->coffee -= cost;
    glog(g, "%s pays %d coffee.", p->name, cost);
    gain_ruby(g, pi, L_COFFEE_HOUSE, "from the Coffee House");
    ruby_taken(g, L_COFFEE_HOUSE);
    break;
  }
  }
  return FALSE;
}
