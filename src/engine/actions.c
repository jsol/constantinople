/* The twenty location actions. */
#include "engine/game-private.h"

#include <string.h>

/* Post office rewards per visit: red, green, yellow, blue, coins. */
static const int post_table[4][5] = {
  { 0, 1, 1, 0, 2 },
  { 1, 0, 1, 0, 3 },
  { 1, 0, 0, 1, 3 },
  { 1, 0, 0, 1, 4 },
};

/* Market sequences [market][sequence][good] (red, green, yellow, blue). */
static const int market_table[2][5][NGOODS] = {
  {
    { 0, 2, 2, 1 },
    { 1, 2, 1, 1 },
    { 1, 3, 1, 0 },
    { 1, 2, 2, 0 },
    { 1, 1, 2, 1 },
  },
  {
    { 1, 1, 1, 2 },
    { 1, 1, 0, 3 },
    { 2, 0, 1, 2 },
    { 2, 1, 0, 2 },
    { 1, 0, 1, 3 },
  },
};

static const int market_pay[2][6] = {
  { 0, 2, 5, 9, 14, 20 },
  { 0, 3, 7, 12, 18, 25 },
};

/* Sultan's palace price steps: red, green, yellow, blue, any. */
static const int palace_table[6][5] = {
  { 1, 1, 1, 1, 1 },
  { 1, 1, 1, 2, 1 },
  { 2, 1, 1, 2, 1 },
  { 2, 2, 1, 2, 1 },
  { 2, 2, 2, 2, 1 },
  { 2, 2, 2, 2, 2 },
};

int
post_reward(int visit, int what)
{
  return post_table[visit % 4][what];
}

int
market_seq_count(int market, int seq, int good)
{
  return market_table[market][seq][good];
}

int
market_coins(int market, int n)
{
  return market_pay[market][CLAMP(n, 0, 5)];
}

const int *
palace_cost(int step)
{
  return palace_table[CLAMP(step, 0, 5)];
}

gboolean
ruby_left(Game *g, int loc)
{
  switch (loc) {
  case L_PALACE:
    return g->palace_step < PALACE_SOLD_OUT;
  case L_GEMSTONE:
    return g->gem_price < GEM_SOLD_OUT;
  case L_COFFEE_HOUSE:
    return g->coffee_price < COFFEE_SOLD_OUT;
  default:
    return FALSE;
  }
}

void
ruby_taken(Game *g, int loc)
{
  g_return_if_fail(ruby_left(g, loc));
  if (loc == L_PALACE)
    g->palace_step++;
  else if (loc == L_GEMSTONE)
    g->gem_price++;
  else
    g->coffee_price++;
  if (ruby_left(g, loc))
    glog(g, "The price at the %s goes up.", loc_names[loc]);
  else
    glog(g, "The %s has no rubies left.", loc_names[loc]);
}

int
mosque_requirement(Game *g, int good)
{
  switch (g->mosque_taken[good]) {
  case 0:
    return 2;
  case 1:
    return g->n == 2 ? 4 : 3;
  case 2:
    return 3;
  default:
    return 4;
  }
}

int
tavern_ruby_goods(int alt, int good)
{
  if (alt == 0)
    return good == YELLOW ? 3 : 0;
  return good == YELLOW ? 0 : 1;
}

void
goods_desc(char *buf, gsize len, const int c[NGOODS])
{
  buf[0] = '\0';
  for (int k = 0; k < NGOODS; k++) {
    if (c[k] == 0)
      continue;
    char part[32];
    g_snprintf(part, sizeof part, "%s%d %s", buf[0] ? ", " : "", c[k],
               good_names[k]);
    g_strlcat(buf, part, len);
  }
  if (!buf[0])
    g_strlcpy(buf, "nothing", len);
}

/* ------------------------------------------------------------------ */

void
extend_wheelbarrow(Game *g, int pi)
{
  Player *p = &g->p[pi];
  if (p->extensions >= 3)
    return;
  p->extensions++;
  glog(g, "%s extends the wheelbarrow (%d of 3): room for %d of each good.",
       p->name, p->extensions, cap(p));
  if (p->extensions == 3)
    gain_ruby(g, pi, L_WAINWRIGHT, "for the third wheelbarrow extension");
}

static void
wainwright(Game *g, int pi)
{
  Player *p = &g->p[pi];
  if (p->extensions >= 3) {
    glog(g, "%s's wheelbarrow is already fully extended.", p->name);
    return;
  }
  ask_begin(g, pi, "Wainwright: buy a wheelbarrow extension?");
  if (p->coins >= 7)
    ask_add(g, O_UPGRADE, 0, 0, "Pay 7 coins for extension %d of 3%s",
            p->extensions + 1, p->extensions == 2 ? " (and a ruby)" : "")
      ->value = p->extensions == 2 ? 40 : 12;
  ask_add(g, O_SKIP, 0, 0, "Skip");
  if (ask(g).id != O_UPGRADE)
    return;
  p->coins -= 7;
  extend_wheelbarrow(g, pi);
}

static void
warehouse(Game *g, int pi, int good)
{
  Player *p = &g->p[pi];
  gain_good(g, pi, good, cap(p) - p->goods[good]);
  gboolean can_gain = FALSE;
  for (int k = 0; k < NGOODS; k++)
    if (p->goods[k] < cap(p))
      can_gain = TRUE;
  if (!(p->tiles & TILE(GREEN)) || p->coins < 2 || !can_gain)
    return;
  ask_begin(g, pi, "Green tile: pay 2 coins for a good?");
  ask_add(g, O_PAY_COINS, 0, 0, "Pay 2 coins for a good of your choice")
    ->value = 4;
  ask_add(g, O_SKIP, 0, 0, "Skip");
  if (ask(g).id != O_PAY_COINS)
    return;
  p->coins -= 2;
  glog(g, "%s pays 2 coins for the green tile.", p->name);
  gain_good(g, pi, choose_good(g, pi, "Green tile: take which good?", FALSE, TRUE), 1);
}

static void
post_office(Game *g, int pi)
{
  int v = g->post_visits++ % 4;
  glog(g, "%s collects the post (delivery %d).", g->p[pi].name, v + 1);
  for (int k = 0; k < NGOODS; k++)
    if (post_table[v][k])
      gain_good(g, pi, k, post_table[v][k]);
  gain_coins(g, pi, post_table[v][4]);
}

static void
caravansery(Game *g, int pi)
{
  Player *p = &g->p[pi];
  for (int k = 0; k < 2; k++) {
    ask_begin(g, pi, "Caravansery: take card %d of 2", k + 1);
    if (g->cdeck->len + g->cdisc->len > 0)
      ask_add(g, O_DRAW, 0, 0, "Draw from the draw pile")->value = 3;
    if (g->cdisc->len > 0) {
      int top = g_array_index(g->cdisc, int, g->cdisc->len - 1);
      ask_add(g, O_DRAW, 1, 0, "Take \"%s\" from the discard pile",
              caravan_names[top])
        ->value = 3;
    }
    if (g->nopts == 0)
      break;
    if (ask(g).a == 0) {
      draw_caravan(g, pi);
    } else {
      int top = g_array_index(g->cdisc, int, g->cdisc->len - 1);
      g_array_set_size(g->cdisc, g->cdisc->len - 1);
      g_array_append_val(p->caravan, top);
      glog(g, "%s takes \"%s\" from the discard pile.", p->name,
           caravan_names[top]);
    }
  }
  if (p->caravan->len > 0) {
    ask_begin(g, pi, "Caravansery: discard one card (face up)");
    guint seen = 0;
    for (guint i = 0; i < p->caravan->len; i++) {
      int t = g_array_index(p->caravan, int, i);
      if (!(seen & (1u << t)))
        ask_add(g, O_DISCARD, t, 0, "Discard \"%s\"", caravan_names[t]);
      seen |= 1u << t;
    }
    int t = ask(g).a;
    remove_card(p->caravan, t);
    g_array_append_val(g->cdisc, t);
    glog(g, "%s discards \"%s\".", p->name, caravan_names[t]);
  }
  gain_coffee(g, pi, 1);
}

static void
black_market(Game *g, int pi)
{
  Player *p = &g->p[pi];
  if (fogged(g)) {
    /* The roll is valued by the bot's weights. */
    if (p->tiles & TILE(RED))
      g->ev_black_market_red++;
    else
      g->ev_black_market++;
  } else {
    int s = roll_dice(g, pi, TRUE, "Black Market", NULL);
    int blue = s >= 11 ? 3 : s >= 9 ? 2 : s >= 7 ? 1 : 0;
    if (blue)
      gain_good(g, pi, BLUE, blue);
    else
      glog(g, "%s gets no blue goods.", p->name);
  }
  ask_begin(g, pi, "Black Market: take a red, green or yellow good");
  for (int k = 0; k < BLUE; k++)
    if (p->goods[k] < cap(p))
      ask_add(g, O_GOOD, k, 0, "%s", good_names[k])->value = 2;
  if (g->nopts > 0)
    gain_good(g, pi, ask(g).a, 1);
}

void
tea_house(Game *g, int pi, gboolean red_ok, int mult)
{
  static const int ways[13] = { 0, 0, 1, 2, 3, 4, 5, 6, 5, 4, 3, 2, 1 };
  if (fogged(g)) {
    /* Valued by the bot's weights; the red tile only helps at the Tea
     * House itself, not with the Guild card's roll. */
    if (red_ok && (g->p[pi].tiles & TILE(RED)))
      g->ev_tea_red += mult;
    else
      g->ev_tea += mult;
    return;
  }
  ask_begin(g, pi, "Tea House: announce a number (3-12)%s",
            mult > 1 ? ", income doubled" : "");
  for (int n = 3; n <= 12; n++) {
    int at_least = 0;
    for (int s = n; s <= 12; s++)
      at_least += ways[s];
    /* Expected coins, in tenths, as a hint for bots. */
    int ev = (at_least * n * 10 + (36 - at_least) * 2 * 10) / 36;
    ask_add(g, O_NUMBER, n, 0, "%d", n)->value = ev / 5;
  }
  int n = ask(g).a;
  glog(g, "%s announces %d.", g->p[pi].name, n);
  int s = roll_dice(g, pi, red_ok, "Tea House", NULL);
  int coins = (s >= n ? n : 2) * mult;
  gain_coins(g, pi, coins);
}

static void
pack_counts(int c[NGOODS], int packed)
{
  for (int k = 0; k < NGOODS; k++)
    c[k] = (packed >> (4 * k)) & 0xf;
}

static void
market(Game *g, int pi, int m)
{
  Player *p = &g->p[pi];
  int seq = g->mactive[m];
  if (seq < 0) {
    glog(g, "%s does not know what the market buys.", p->name);
    return;
  }
  const int *want = market_table[m][seq];
  char desc[96];
  goods_desc(desc, sizeof desc, want);
  ask_begin(g, pi, "%s: sell goods from the sequence %s",
            loc_names[m ? L_LARGE_MARKET : L_SMALL_MARKET], desc);

  gboolean card = m == 0 && has_card(p->caravan, C_ANY_MARKET);
  int c[NGOODS];
  for (c[0] = 0; c[0] <= MIN(5, p->goods[0]); c[0]++)
    for (c[1] = 0; c[1] <= MIN(5, p->goods[1]); c[1]++)
      for (c[2] = 0; c[2] <= MIN(5, p->goods[2]); c[2]++)
        for (c[3] = 0; c[3] <= MIN(5, p->goods[3]); c[3]++) {
          int n = c[0] + c[1] + c[2] + c[3];
          if (n == 0 || n > 5)
            continue;
          gboolean fits = TRUE;
          for (int k = 0; k < NGOODS; k++)
            if (c[k] > want[k])
              fits = FALSE;
          if (!fits && !card)
            continue;
          int packed = c[0] | c[1] << 4 | c[2] << 8 | c[3] << 12;
          goods_desc(desc, sizeof desc, c);
          Opt *o = ask_add(g, O_SELL, packed, !fits, "Sell %s for %d coins%s",
                           desc, market_pay[m][n],
                           fits ? "" : " [card: any goods]");
          o->value = market_pay[m][n] - (fits ? 0 : 4);
        }
  ask_add(g, O_SKIP, 0, 0, "Sell nothing");
  Opt o = ask(g);
  if (o.id != O_SELL)
    return;
  if (o.b) {
    discard_caravan(g, pi, C_ANY_MARKET);
  }
  pack_counts(c, o.a);
  int n = 0;
  for (int k = 0; k < NGOODS; k++) {
    p->goods[k] -= c[k];
    n += c[k];
  }
  goods_desc(desc, sizeof desc, c);
  glog(g, "%s sells %s.", p->name, desc);
  gain_coins(g, pi, market_pay[m][n]);

  if (g->sim) {
    /* Replaying: the sequence that came up; later on: unknown. */
    int r = g->fog ? -1 : replay_random(g);
    g->mactive[m] = r >= 0 && r < 5 ? r : -1;
    return;
  }
  if (++g->mpos[m] == 5) {
    g->mpos[m] = 0;
    for (int k = 5; k > 1; k--) {
      int j = g_rand_int_range(g->rng, 0, k);
      int t = g->morder[m][k - 1];
      g->morder[m][k - 1] = g->morder[m][j];
      g->morder[m][j] = t;
    }
  }
  g->mactive[m] = g->morder[m][g->mpos[m]];
  record_random(g, g->mactive[m]);
}

static void
police(Game *g, int pi)
{
  Player *p = &g->p[pi];
  if (p->cousin != L_POLICE) {
    glog(g, "%s's cousin is not at the Police Station.", p->name);
    return;
  }
  ask_begin(g, pi, "Police Station: send your cousin to carry out an action");
  for (int l = 1; l <= NLOC; l++)
    if (l != L_POLICE)
      ask_add(g, O_LOC, l, 0, "%s (%d)", loc_names[l], l)->loc = l;
  ask_add(g, O_SKIP, 0, 0, "Keep the cousin at the Police Station");
  Opt o = ask(g);
  if (o.id != O_LOC)
    return;
  p->cousin = o.a;
  glog(g, "%s's cousin goes to the %s.", p->name, loc_names[o.a]);
  location_action(g, pi, o.a, CTX_COUSIN);
}

static void
palace(Game *g, int pi)
{
  Player *p = &g->p[pi];
  if (!ruby_left(g, L_PALACE))
    return;
  const int *c = palace_table[g->palace_step];
  int fixed = 0;
  gboolean ok = TRUE;
  for (int k = 0; k < NGOODS; k++) {
    fixed += c[k];
    if (p->goods[k] < c[k])
      ok = FALSE;
  }
  if (goods_total(p) - fixed < c[4])
    ok = FALSE;
  char desc[96];
  goods_desc(desc, sizeof desc, c);
  ask_begin(g, pi, "Sultan's Palace: %s + %d of any for a ruby", desc, c[4]);
  if (ok)
    ask_add(g, O_RUBY, 0, 0, "Pay %s + %d of any for a ruby", desc, c[4])
      ->value = 50;
  ask_add(g, O_SKIP, 0, 0, "Skip");
  if (ask(g).id != O_RUBY)
    return;
  for (int k = 0; k < NGOODS; k++)
    p->goods[k] -= c[k];
  glog(g, "%s pays %s.", p->name, desc);
  for (int i = 0; i < c[4]; i++) {
    int k = choose_good(g, pi, "Sultan's Palace: pay which good as \"any\"?",
                        FALSE, FALSE);
    p->goods[k]--;
    glog(g, "%s pays 1 %s.", p->name, good_names[k]);
  }
  gain_ruby(g, pi, L_PALACE, "from the Sultan's Palace");
  ruby_taken(g, L_PALACE);
}

gboolean
mosque_tile_available(Game *g, int pi, int good, int need)
{
  Player *p = &g->p[pi];
  return !(p->tiles & TILE(good)) && g->mosque_taken[good] < 4 &&
         p->goods[good] >= MAX(need, 1);
}

static const char *const tile_effects[NGOODS] = {
  "dice at the Black Market and Tea House may be changed",
  "pay 2 coins for a good at the warehouses",
  "pay 2 coins to return an assistant",
  "an extra assistant",
};

void
take_mosque_tile(Game *g, int pi, int good)
{
  Player *p = &g->p[pi];
  p->goods[good]--;
  p->tiles |= TILE(good);
  g->mosque_taken[good]++;
  glog(g, "%s pays 1 %s and takes the %s tile (%s).", p->name,
       good_names[good], good_names[good], tile_effects[good]);
  if (good == BLUE)
    add_assistant(g, pi);
  int other = good == RED ? GREEN : good == GREEN ? RED
            : good == YELLOW ? BLUE : YELLOW;
  if (p->tiles & TILE(other))
    gain_ruby(g, pi, good <= GREEN ? L_SMALL_MOSQUE : L_GREAT_MOSQUE,
                   good <= GREEN ? "for two Small Mosque tiles"
                                 : "for two Great Mosque tiles");
}

static void
mosque(Game *g, int pi, int a, int b, int loc)
{
  Player *p = &g->p[pi];
  ask_begin(g, pi, "%s: take a tile?", loc_names[loc]);
  int colors[2] = { a, b };
  for (int i = 0; i < 2; i++) {
    int k = colors[i];
    int need = mosque_requirement(g, k);
    if (mosque_tile_available(g, pi, k, need))
      ask_add(g, O_TILE, k, 0, "Take the %s tile (need %d %s, pay 1)",
              good_names[k], need, good_names[k])
        ->value = (p->tiles & TILE(colors[1 - i])) ? 45 : 15;
  }
  if (g->nopts == 0) {
    glog(g, "%s cannot take a tile at the %s.", p->name, loc_names[loc]);
    return;
  }
  ask_add(g, O_SKIP, 0, 0, "Skip");
  Opt o = ask(g);
  if (o.id == O_TILE)
    take_mosque_tile(g, pi, o.a);
}

static void
gemstone(Game *g, int pi)
{
  Player *p = &g->p[pi];
  if (!ruby_left(g, L_GEMSTONE))
    return;
  ask_begin(g, pi, "Gemstone Dealer: a ruby costs %d coins", g->gem_price);
  if (p->coins >= g->gem_price)
    ask_add(g, O_RUBY, 0, 0, "Pay %d coins for a ruby", g->gem_price)->value = 50;
  ask_add(g, O_SKIP, 0, 0, "Skip");
  if (ask(g).id != O_RUBY)
    return;
  p->coins -= g->gem_price;
  glog(g, "%s pays %d coins.", p->name, g->gem_price);
  gain_ruby(g, pi, L_GEMSTONE, "from the Gemstone Dealer");
  ruby_taken(g, L_GEMSTONE);
}

static void
roasting(Game *g, int pi)
{
  Player *p = &g->p[pi];
  for (int i = 0; i < 3; i++) {
    ask_begin(g, pi, "Roasting Plant: get 2 coffee (%d of 3)", i + 1);
    if (p->coins >= 2)
      ask_add(g, O_PAY_COINS, 0, 0, "Pay 2 coins")->value = 3;
    for (int k = 0; k < NGOODS; k++)
      if (p->goods[k] > 0)
        ask_add(g, O_PAY_GOOD, k, 0, "Pay 1 %s", good_names[k])->value = 2;
    guint seen = 0;
    for (guint j = 0; j < p->caravan->len; j++) {
      int t = g_array_index(p->caravan, int, j);
      if (!(seen & (1u << t)))
        ask_add(g, O_DISCARD, t, 0, "Discard \"%s\"", caravan_names[t]);
      seen |= 1u << t;
    }
    seen = 0;
    for (guint j = 0; j < p->guild->len; j++) {
      int t = g_array_index(p->guild, int, j);
      if (!(seen & (1u << t)))
        ask_add(g, O_DISCARD, t, 1, "Discard Guild card \"%s\"", guild_names[t]);
      seen |= 1u << t;
    }
    ask_add(g, O_DONE, 0, 0, "Done")->value = 2;
    Opt o = ask(g);
    switch (o.id) {
    case O_PAY_COINS:
      p->coins -= 2;
      glog(g, "%s pays 2 coins.", p->name);
      break;
    case O_PAY_GOOD:
      p->goods[o.a]--;
      glog(g, "%s pays 1 %s.", p->name, good_names[o.a]);
      break;
    case O_DISCARD:
      if (o.b) {
        remove_card(p->guild, o.a);
        g_array_append_val(g->gdisc, o.a);
        glog(g, "%s discards a Guild card.", p->name);
      } else {
        remove_card(p->caravan, o.a);
        g_array_append_val(g->cdisc, o.a);
        glog(g, "%s discards \"%s\".", p->name, caravan_names[o.a]);
      }
      break;
    default:
      return;
    }
    gain_coffee(g, pi, 2);
  }
}

static void
guild_hall(Game *g, int pi)
{
  Player *p = &g->p[pi];
  draw_guild(g, pi);
  draw_guild(g, pi);
  if (p->guild->len > 0) {
    ask_begin(g, pi, "Guild Hall: discard one Guild card (face down)");
    guint seen = 0;
    for (guint i = 0; i < p->guild->len; i++) {
      int t = g_array_index(p->guild, int, i);
      if (!(seen & (1u << t)))
        ask_add(g, O_DISCARD, t, 1, "Discard \"%s\"", guild_names[t]);
      seen |= 1u << t;
    }
    int t = ask(g).a;
    remove_card(p->guild, t);
    g_array_append_val(g->gdisc, t);
    glog(g, "%s discards a Guild card.", p->name);
  }
  gain_coffee(g, pi, 1);
}

static void
pay_coffee(Game *g, int pi, int base, int *discount)
{
  int cost = MAX(0, base - *discount);
  if (base > 0 && *discount > 0)
    *discount = 0;
  g->p[pi].coffee -= cost;
  glog(g, "%s pays %d coffee.", g->p[pi].name, cost);
}

static void
tavern_barrier(Game *g, int pi)
{
  Player *p = &g->p[pi];
  /* There is a single barrier: placing it moves it, and it then belongs to
   * whoever placed it last. */
  ask_begin(g, pi, "Tavern: where does the barrier go?");
  for (int c = 0; c < NLOC; c++) {
    int right = c + 1, down = c + COLS;
    int nb[2] = { (c % COLS) < COLS - 1 ? right : -1, down < NLOC ? down : -1 };
    for (int i = 0; i < 2; i++) {
      if (nb[i] < 0)
        continue;
      int la = g->board[c], lb = g->board[nb[i]];
      if (la == L_TAVERN && lb == L_TAVERN)
        continue;
      gboolean here = g->nbar > 0 &&
                      ((g->bar[0].ca == c && g->bar[0].cb == nb[i]) ||
                       (g->bar[0].ca == nb[i] && g->bar[0].cb == c));
      Opt *o = ask_add(g, O_BARRIER, c, nb[i], "Between the %s and the %s%s",
                       loc_names[la], loc_names[lb],
                       here ? " (where it is now)" : "");
      o->loc = la;
      o->loc2 = lb;
      o->value = 1;
    }
  }
  if (g->nopts == 0)
    return;
  Opt o = ask(g);
  Barrier *b = &g->bar[0];
  g->nbar = 1;
  b->ca = o.a;
  b->cb = o.b;
  b->owner = pi;
  int la = g->board[o.a], lb = g->board[o.b];
  glog(g, "%s places the barrier between the %s and the %s.", p->name,
       loc_names[la], loc_names[lb]);

  ask_begin(g, pi, "Tavern: carry out the action of which location?");
  if (la != L_TAVERN)
    ask_add(g, O_LOC, la, 0, "%s (%d)", loc_names[la], la)->loc = la;
  if (lb != L_TAVERN)
    ask_add(g, O_LOC, lb, 0, "%s (%d)", loc_names[lb], lb)->loc = lb;
  int loc = ask(g).a;
  glog(g, "%s carries out the %s action.", p->name, loc_names[loc]);
  location_action(g, pi, loc, CTX_TAVERN);
}

void
tavern_action(Game *g, int pi, int *discount)
{
  Player *p = &g->p[pi];
  static const guint tile_bits[2] = { T_MOVEMENT, T_ENCOUNTER };
  static const char *const tile_names[2] = { "Movement", "Encounter" };
  int d = *discount;

  ask_begin(g, pi, "Tavern: choose one");
  if (p->coffee >= MAX(0, 2 - d))
    ask_add(g, O_TAVERN, 0, 0,
            "Pay %d coffee: move the barrier and act at one of its sides",
            MAX(0, 2 - d))
      ->value = 3;
  for (int t = 0; t < 2; t++) {
    int cost = MAX(0, g->tavern_taken[t] + 1 - d);
    if (!(p->tiles & tile_bits[t]) && g->tavern_taken[t] < 4 &&
        p->coffee >= cost)
      ask_add(g, O_TAVERN, 1 + t, 0, "Pay %d coffee: take the %s tile", cost,
              tile_names[t])
        ->value = 10;
  }
  gboolean goods_ok = TRUE;
  int need[NGOODS];
  for (int k = 0; k < NGOODS; k++) {
    need[k] = tavern_ruby_goods(g->tavern_alt, k);
    if (p->goods[k] < need[k])
      goods_ok = FALSE;
  }
  char desc[96];
  goods_desc(desc, sizeof desc, need);
  static const int locs[3] = { L_PALACE, L_GEMSTONE, L_COFFEE_HOUSE };
  gboolean any_left = FALSE;
  for (int i = 0; i < 3; i++)
    any_left |= ruby_left(g, locs[i]);
  if (goods_ok && any_left && p->coffee >= MAX(0, 4 - d))
    ask_add(g, O_TAVERN, 3, 0,
            "Pay %d coffee and %s: a ruby from the Palace, Gemstone Dealer "
            "or Coffee House",
            MAX(0, 4 - d), desc)
      ->value = 50;
  ask_add(g, O_SKIP, 0, 0, "Skip");
  Opt o = ask(g);
  if (o.id != O_TAVERN)
    return;
  switch (o.a) {
  case 0:
    pay_coffee(g, pi, 2, discount);
    tavern_barrier(g, pi);
    break;
  case 1:
  case 2: {
    int t = o.a - 1;
    pay_coffee(g, pi, g->tavern_taken[t] + 1, discount);
    g->tavern_taken[t]++;
    p->tiles |= tile_bits[t];
    glog(g, "%s takes the %s tile.", p->name, tile_names[t]);
    break;
  }
  case 3: {
    pay_coffee(g, pi, 4, discount);
    for (int k = 0; k < NGOODS; k++)
      p->goods[k] -= need[k];
    glog(g, "%s pays %s.", p->name, desc);
    g->tavern_alt ^= 1;
    ask_begin(g, pi, "Tavern: take the ruby from which location?");
    for (int i = 0; i < 3; i++)
      if (ruby_left(g, locs[i]))
        ask_add(g, O_LOC, locs[i], 0, "%s", loc_names[locs[i]])->loc = locs[i];
    int loc = ask(g).a;
    gain_ruby(g, pi, L_TAVERN, "at the Tavern");
    ruby_taken(g, loc);
    break;
  }
  }
}

static void
coffee_house(Game *g, int pi)
{
  Player *p = &g->p[pi];
  if (!ruby_left(g, L_COFFEE_HOUSE))
    return;
  ask_begin(g, pi, "Coffee House: a ruby costs %d coffee", g->coffee_price);
  if (p->coffee >= g->coffee_price)
    ask_add(g, O_RUBY, 0, 0, "Pay %d coffee for a ruby", g->coffee_price)
      ->value = 50;
  ask_add(g, O_SKIP, 0, 0, "Skip");
  if (ask(g).id != O_RUBY)
    return;
  p->coffee -= g->coffee_price;
  glog(g, "%s pays %d coffee.", p->name, g->coffee_price);
  gain_ruby(g, pi, L_COFFEE_HOUSE, "from the Coffee House");
  ruby_taken(g, L_COFFEE_HOUSE);
}

void
location_action(Game *g, int pi, int loc, Ctx ctx)
{
  g->did_action |= 1u << loc;
  switch (loc) {
  case L_WAINWRIGHT:
    wainwright(g, pi);
    break;
  case L_FABRIC:
    warehouse(g, pi, RED);
    break;
  case L_SPICE:
    warehouse(g, pi, GREEN);
    break;
  case L_FRUIT:
    warehouse(g, pi, YELLOW);
    break;
  case L_POST:
    post_office(g, pi);
    break;
  case L_CARAVANSERY:
    caravansery(g, pi);
    break;
  case L_FOUNTAIN:
    fountain_return(g, pi);
    break;
  case L_BLACK_MARKET:
    black_market(g, pi);
    break;
  case L_TEA_HOUSE:
    tea_house(g, pi, TRUE, 1);
    break;
  case L_SMALL_MARKET:
    market(g, pi, 0);
    break;
  case L_LARGE_MARKET:
    market(g, pi, 1);
    break;
  case L_POLICE:
    police(g, pi);
    break;
  case L_PALACE:
    palace(g, pi);
    break;
  case L_SMALL_MOSQUE:
    mosque(g, pi, RED, GREEN, loc);
    break;
  case L_GREAT_MOSQUE:
    mosque(g, pi, YELLOW, BLUE, loc);
    break;
  case L_GEMSTONE:
    gemstone(g, pi);
    break;
  case L_ROASTING:
    roasting(g, pi);
    break;
  case L_GUILD_HALL:
    guild_hall(g, pi);
    break;
  case L_TAVERN: {
    int discount = 0;
    tavern_action(g, pi, &discount);
    break;
  }
  case L_COFFEE_HOUSE:
    coffee_house(g, pi);
    break;
  }
  (void) ctx;
}
