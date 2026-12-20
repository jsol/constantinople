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

Res
h_wainwright(Game *g, Frame *f)
{
  int pi = f->pi;
  Player *p = &g->p[pi];
  if (!answered(g)) {
    if (p->extensions >= 3) {
      glog(g, "%s's wheelbarrow is already fully extended.", p->name);
      return done(g, 0);
    }
    ask_begin(g, pi, "Wainwright: buy a wheelbarrow extension?");
    if (p->coins >= 7)
      ask_add(g, O_UPGRADE, 0, 0, "Pay 7 coins for extension %d of 3%s", p->extensions + 1,
              p->extensions == 2 ? " (and a ruby)" : "")
        ->value = p->extensions == 2 ? 40 : 12;
    ask_add(g, O_SKIP, 0, 0, "Skip");
    return ASK;
  }
  if (answer(g).id == O_UPGRADE) {
    p->coins -= 7;
    extend_wheelbarrow(g, pi);
  }
  return done(g, 0);
}

/* a: the good. */
Res
h_warehouse(Game *g, Frame *f)
{
  int pi = f->pi;
  Player *p = &g->p[pi];
  switch (f->step) {
  case 0: {
    gain_good(g, pi, f->a, cap(p) - p->goods[f->a]);
    gboolean can_gain = FALSE;
    for (int k = 0; k < NGOODS; k++)
      if (p->goods[k] < cap(p))
        can_gain = TRUE;
    if (!(p->tiles & TILE(GREEN)) || p->coins < 2 || !can_gain)
      return done(g, 0);
    f->step = 1;
    return RUN;
  }
  case 1:
    if (!answered(g)) {
      ask_begin(g, pi, "Green tile: pay 2 coins for a good?");
      ask_add(g, O_PAY_COINS, 0, 0, "Pay 2 coins for a good of your choice")->value = 4;
      ask_add(g, O_SKIP, 0, 0, "Skip");
      return ASK;
    }
    if (answer(g).id != O_PAY_COINS)
      return done(g, 0);
    p->coins -= 2;
    glog(g, "%s pays 2 coins for the green tile.", p->name);
    call_choose_good(g, f, 2, pi, "Green tile: take which good?", FALSE, TRUE);
    return RUN;
  default:
    gain_good(g, pi, g->ret, 1);
    return done(g, 0);
  }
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

/* i: the card being taken (0, 1). */
Res
h_caravansery(Game *g, Frame *f)
{
  int pi = f->pi;
  Player *p = &g->p[pi];
  if (f->step == 0) {
    if (f->i < 2) {
      if (!answered(g)) {
        ask_begin(g, pi, "Caravansery: take card %d of 2", f->i + 1);
        if (g->cdeck->len + g->cdisc->len > 0)
          ask_add(g, O_DRAW, 0, 0, "Draw from the draw pile")->value = 3;
        if (g->cdisc->len > 0) {
          int top = g_array_index(g->cdisc, int, g->cdisc->len - 1);
          ask_add(g, O_DRAW, 1, 0, "Take \"%s\" from the discard pile", caravan_names[top])
            ->value = 3;
        }
        if (g->nopts > 0)
          return ASK;
        f->step = 1;
        return RUN;
      }
      if (answer(g).a == 0) {
        draw_caravan(g, pi);
      } else {
        int top = g_array_index(g->cdisc, int, g->cdisc->len - 1);
        g_array_set_size(g->cdisc, g->cdisc->len - 1);
        g_array_append_val(p->caravan, top);
        glog(g, "%s takes \"%s\" from the discard pile.", p->name, caravan_names[top]);
      }
      f->i++;
      return RUN;
    }
    f->step = 1;
  }
  if (p->caravan->len > 0) {
    if (!answered(g)) {
      ask_begin(g, pi, "Caravansery: discard one card (face up)");
      guint seen = 0;
      for (guint i = 0; i < p->caravan->len; i++) {
        int t = g_array_index(p->caravan, int, i);
        if (!(seen & (1u << t)))
          ask_add(g, O_DISCARD, t, 0, "Discard \"%s\"", caravan_names[t]);
        seen |= 1u << t;
      }
      return ASK;
    }
    int t = answer(g).a;
    remove_card(p->caravan, t);
    g_array_append_val(g->cdisc, t);
    glog(g, "%s discards \"%s\".", p->name, caravan_names[t]);
  }
  gain_coffee(g, pi, 1);
  return done(g, 0);
}

Res
h_black_market(Game *g, Frame *f)
{
  int pi = f->pi;
  Player *p = &g->p[pi];
  switch (f->step) {
  case 0:
    if (fogged(g)) {
      /* The roll is valued by the bot's weights. */
      if (p->tiles & TILE(RED))
        g->ev_black_market_red++;
      else
        g->ev_black_market++;
      f->step = 2;
      return RUN;
    }
    call_roll_dice(g, f, 1, pi, TRUE, "Black Market");
    return RUN;
  case 1: {
    int s = g->ret;
    int blue = s >= 11 ? 3 : s >= 9 ? 2 : s >= 7 ? 1 : 0;
    if (blue)
      gain_good(g, pi, BLUE, blue);
    else
      glog(g, "%s gets no blue goods.", p->name);
    f->step = 2;
    return RUN;
  }
  default:
    if (!answered(g)) {
      ask_begin(g, pi, "Black Market: take a red, green or yellow good");
      for (int k = 0; k < BLUE; k++)
        if (p->goods[k] < cap(p))
          ask_add(g, O_GOOD, k, 0, "%s", good_names[k])->value = 2;
      if (g->nopts == 0)
        return done(g, 0);
      return ASK;
    }
    gain_good(g, pi, answer(g).a, 1);
    return done(g, 0);
  }
}

/* a: red tile allowed, b: income multiplier.  c: the number announced. */
Res
h_tea_house(Game *g, Frame *f)
{
  static const int ways[13] = { 0, 0, 1, 2, 3, 4, 5, 6, 5, 4, 3, 2, 1 };
  int pi = f->pi;
  switch (f->step) {
  case 0:
    if (fogged(g)) {
      /* Valued by the bot's weights; the red tile only helps at the Tea
       * House itself, not with the Guild card's roll. */
      if (f->a && (g->p[pi].tiles & TILE(RED)))
        g->ev_tea_red += f->b;
      else
        g->ev_tea += f->b;
      return done(g, 0);
    }
    f->step = 1;
    return RUN;
  case 1:
    /* A planning copy made at this prompt goes on from here, with dice that
     * come up 4. */
    if (!answered(g)) {
      ask_begin(g, pi, "Tea House: announce a number (3-12)%s",
                f->b > 1 ? ", income doubled" : "");
      for (int n = 3; n <= 12; n++) {
        int at_least = 0;
        for (int s = n; s <= 12; s++)
          at_least += ways[s];
        /* Expected coins, in tenths, as a hint for bots. */
        int ev = (at_least * n * 10 + (36 - at_least) * 2 * 10) / 36;
        ask_add(g, O_NUMBER, n, 0, "%d", n)->value = ev / 5;
      }
      return ASK;
    }
    f->c = answer(g).a;
    glog(g, "%s announces %d.", g->p[pi].name, f->c);
    call_roll_dice(g, f, 2, pi, f->a, "Tea House");
    return RUN;
  default:
    gain_coins(g, pi, (g->ret >= f->c ? f->c : 2) * f->b);
    return done(g, 0);
  }
}

static void
pack_counts(int c[NGOODS], int packed)
{
  for (int k = 0; k < NGOODS; k++)
    c[k] = (packed >> (4 * k)) & 0xf;
}

/* a: which market (0 small, 1 large). */
Res
h_market(Game *g, Frame *f)
{
  int pi = f->pi, m = f->a;
  Player *p = &g->p[pi];
  int seq = g->mactive[m];
  if (seq < 0) {
    glog(g, "%s does not know what the market buys.", p->name);
    return done(g, 0);
  }
  const int *want = market_table[m][seq];
  char desc[96];
  int c[NGOODS];
  if (!answered(g)) {
    goods_desc(desc, sizeof desc, want);
    ask_begin(g, pi, "%s: sell goods from the sequence %s",
              loc_names[m ? L_LARGE_MARKET : L_SMALL_MARKET], desc);
    gboolean card = m == 0 && has_card(p->caravan, C_ANY_MARKET);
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
            Opt *o = ask_add(g, O_SELL, packed, !fits, "Sell %s for %d coins%s", desc,
                             market_pay[m][n], fits ? "" : " [card: any goods]");
            o->value = market_pay[m][n] - (fits ? 0 : 4);
          }
    ask_add(g, O_SKIP, 0, 0, "Sell nothing");
    return ASK;
  }
  Opt o = answer(g);
  if (o.id != O_SELL)
    return done(g, 0);
  if (o.b)
    discard_caravan(g, pi, C_ANY_MARKET);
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
    g->mactive[m] = -1; /* the next sequence is unknown */
    return done(g, 0);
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
  record_random(g);
  return done(g, 0);
}

Res
h_police(Game *g, Frame *f)
{
  int pi = f->pi;
  Player *p = &g->p[pi];
  if (f->step > 0)
    return done(g, 0);
  if (!answered(g)) {
    if (p->cousin != L_POLICE) {
      glog(g, "%s's cousin is not at the Police Station.", p->name);
      return done(g, 0);
    }
    ask_begin(g, pi, "Police Station: send your cousin to carry out an action");
    for (int l = 1; l <= NLOC; l++)
      if (l != L_POLICE)
        ask_add(g, O_LOC, l, 0, "%s (%d)", loc_names[l], l)->loc = l;
    ask_add(g, O_SKIP, 0, 0, "Keep the cousin at the Police Station");
    return ASK;
  }
  Opt o = answer(g);
  if (o.id != O_LOC)
    return done(g, 0);
  p->cousin = o.a;
  glog(g, "%s's cousin goes to the %s.", p->name, loc_names[o.a]);
  call(g, f, 1, P_LOCATION, pi)->a = o.a;
  return RUN;
}

/* i: the "any" goods paid so far. */
Res
h_palace(Game *g, Frame *f)
{
  int pi = f->pi;
  Player *p = &g->p[pi];
  const int *c = palace_table[g->palace_step];
  char desc[96];
  goods_desc(desc, sizeof desc, c);
  switch (f->step) {
  case 0: {
    if (!ruby_left(g, L_PALACE))
      return done(g, 0);
    if (!answered(g)) {
      int fixed = 0;
      gboolean ok = TRUE;
      for (int k = 0; k < NGOODS; k++) {
        fixed += c[k];
        if (p->goods[k] < c[k])
          ok = FALSE;
      }
      if (goods_total(p) - fixed < c[4])
        ok = FALSE;
      ask_begin(g, pi, "Sultan's Palace: %s + %d of any for a ruby", desc, c[4]);
      if (ok)
        ask_add(g, O_RUBY, 0, 0, "Pay %s + %d of any for a ruby", desc, c[4])->value = 50;
      ask_add(g, O_SKIP, 0, 0, "Skip");
      return ASK;
    }
    if (answer(g).id != O_RUBY)
      return done(g, 0);
    for (int k = 0; k < NGOODS; k++)
      p->goods[k] -= c[k];
    glog(g, "%s pays %s.", p->name, desc);
    f->step = 1;
    return RUN;
  }
  case 1:
    if (f->i < c[4]) {
      call_choose_good(g, f, 2, pi, "Sultan's Palace: pay which good as \"any\"?", FALSE,
                       FALSE);
      return RUN;
    }
    gain_ruby(g, pi, L_PALACE, "from the Sultan's Palace");
    ruby_taken(g, L_PALACE);
    return done(g, 0);
  default:
    p->goods[g->ret]--;
    glog(g, "%s pays 1 %s.", p->name, good_names[g->ret]);
    f->i++;
    f->step = 1;
    return RUN;
  }
}

gboolean
mosque_tile_available(Game *g, int pi, int good, int need)
{
  Player *p = &g->p[pi];
  return !(p->tiles & TILE(good)) && g->mosque_taken[good] < 4 && p->goods[good] >= MAX(need, 1);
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
  glog(g, "%s pays 1 %s and takes the %s tile (%s).", p->name, good_names[good],
       good_names[good], tile_effects[good]);
  if (good == BLUE)
    add_assistant(g, pi);
  int other = good == RED ? GREEN : good == GREEN ? RED : good == YELLOW ? BLUE : YELLOW;
  if (p->tiles & TILE(other))
    gain_ruby(g, pi, good <= GREEN ? L_SMALL_MOSQUE : L_GREAT_MOSQUE,
              good <= GREEN ? "for two Small Mosque tiles" : "for two Great Mosque tiles");
}

/* a: the location (Small or Great Mosque). */
Res
h_mosque(Game *g, Frame *f)
{
  int pi = f->pi, loc = f->a;
  Player *p = &g->p[pi];
  if (!answered(g)) {
    ask_begin(g, pi, "%s: take a tile?", loc_names[loc]);
    int colors[2] = { loc == L_SMALL_MOSQUE ? RED : YELLOW, loc == L_SMALL_MOSQUE ? GREEN : BLUE };
    for (int i = 0; i < 2; i++) {
      int k = colors[i];
      int need = mosque_requirement(g, k);
      if (mosque_tile_available(g, pi, k, need))
        ask_add(g, O_TILE, k, 0, "Take the %s tile (need %d %s, pay 1)", good_names[k], need,
                good_names[k])
          ->value = (p->tiles & TILE(colors[1 - i])) ? 45 : 15;
    }
    if (g->nopts == 0) {
      glog(g, "%s cannot take a tile at the %s.", p->name, loc_names[loc]);
      return done(g, 0);
    }
    ask_add(g, O_SKIP, 0, 0, "Skip");
    return ASK;
  }
  Opt o = answer(g);
  if (o.id == O_TILE)
    take_mosque_tile(g, pi, o.a);
  return done(g, 0);
}

Res
h_gemstone(Game *g, Frame *f)
{
  int pi = f->pi;
  Player *p = &g->p[pi];
  if (!answered(g)) {
    if (!ruby_left(g, L_GEMSTONE))
      return done(g, 0);
    ask_begin(g, pi, "Gemstone Dealer: a ruby costs %d coins", g->gem_price);
    if (p->coins >= g->gem_price)
      ask_add(g, O_RUBY, 0, 0, "Pay %d coins for a ruby", g->gem_price)->value = 50;
    ask_add(g, O_SKIP, 0, 0, "Skip");
    return ASK;
  }
  if (answer(g).id != O_RUBY)
    return done(g, 0);
  p->coins -= g->gem_price;
  glog(g, "%s pays %d coins.", p->name, g->gem_price);
  gain_ruby(g, pi, L_GEMSTONE, "from the Gemstone Dealer");
  ruby_taken(g, L_GEMSTONE);
  return done(g, 0);
}

/* i: the round (0-2). */
Res
h_roasting(Game *g, Frame *f)
{
  int pi = f->pi;
  Player *p = &g->p[pi];
  if (f->i >= 3)
    return done(g, 0);
  if (!answered(g)) {
    ask_begin(g, pi, "Roasting Plant: get 2 coffee (%d of 3)", f->i + 1);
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
    return ASK;
  }
  Opt o = answer(g);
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
    return done(g, 0);
  }
  gain_coffee(g, pi, 2);
  f->i++;
  return RUN;
}

Res
h_guild_hall(Game *g, Frame *f)
{
  int pi = f->pi;
  Player *p = &g->p[pi];
  if (f->step == 0) {
    draw_guild(g, pi);
    draw_guild(g, pi);
    f->step = 1;
  }
  if (p->guild->len > 0) {
    if (!answered(g)) {
      ask_begin(g, pi, "Guild Hall: discard one Guild card (face down)");
      guint seen = 0;
      for (guint i = 0; i < p->guild->len; i++) {
        int t = g_array_index(p->guild, int, i);
        if (!(seen & (1u << t)))
          ask_add(g, O_DISCARD, t, 1, "Discard \"%s\"", guild_names[t]);
        seen |= 1u << t;
      }
      return ASK;
    }
    int t = answer(g).a;
    remove_card(p->guild, t);
    g_array_append_val(g->gdisc, t);
    glog(g, "%s discards a Guild card.", p->name);
  }
  gain_coffee(g, pi, 1);
  return done(g, 0);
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

/* There is a single barrier: placing it moves it, and it then belongs to
 * whoever placed it last. */
Res
h_tavern_barrier(Game *g, Frame *f)
{
  int pi = f->pi;
  Player *p = &g->p[pi];
  switch (f->step) {
  case 0: {
    if (!answered(g)) {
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
          gboolean here = g->nbar > 0 && ((g->bar[0].ca == c && g->bar[0].cb == nb[i]) ||
                                          (g->bar[0].ca == nb[i] && g->bar[0].cb == c));
          Opt *o = ask_add(g, O_BARRIER, c, nb[i], "Between the %s and the %s%s",
                           loc_names[la], loc_names[lb], here ? " (where it is now)" : "");
          o->loc = la;
          o->loc2 = lb;
          o->value = 1;
        }
      }
      if (g->nopts == 0)
        return done(g, 0);
      return ASK;
    }
    Opt o = answer(g);
    Barrier *b = &g->bar[0];
    g->nbar = 1;
    b->ca = o.a;
    b->cb = o.b;
    b->owner = pi;
    glog(g, "%s places the barrier between the %s and the %s.", p->name,
         loc_names[g->board[o.a]], loc_names[g->board[o.b]]);
    f->step = 1;
    return RUN;
  }
  case 1: {
    int la = g->board[g->bar[0].ca], lb = g->board[g->bar[0].cb];
    if (!answered(g)) {
      ask_begin(g, pi, "Tavern: carry out the action of which location?");
      if (la != L_TAVERN)
        ask_add(g, O_LOC, la, 0, "%s (%d)", loc_names[la], la)->loc = la;
      if (lb != L_TAVERN)
        ask_add(g, O_LOC, lb, 0, "%s (%d)", loc_names[lb], lb)->loc = lb;
      return ASK;
    }
    int loc = answer(g).a;
    glog(g, "%s carries out the %s action.", p->name, loc_names[loc]);
    call(g, f, 2, P_LOCATION, pi)->a = loc;
    return RUN;
  }
  default:
    return done(g, 0);
  }
}

static const int ruby_locs[3] = { L_PALACE, L_GEMSTONE, L_COFFEE_HOUSE };

/* a: coffee discount.  Returns the discount left. */
Res
h_tavern(Game *g, Frame *f)
{
  int pi = f->pi;
  Player *p = &g->p[pi];
  static const guint tile_bits[2] = { T_MOVEMENT, T_ENCOUNTER };
  static const char *const tile_names[2] = { "Movement", "Encounter" };
  int d = f->a;

  switch (f->step) {
  case 0: {
    gboolean goods_ok = TRUE;
    int need[NGOODS];
    for (int k = 0; k < NGOODS; k++) {
      need[k] = tavern_ruby_goods(g->tavern_alt, k);
      if (p->goods[k] < need[k])
        goods_ok = FALSE;
    }
    char desc[96];
    goods_desc(desc, sizeof desc, need);
    if (!answered(g)) {
      ask_begin(g, pi, "Tavern: choose one");
      if (p->coffee >= MAX(0, 2 - d))
        ask_add(g, O_TAVERN, 0, 0, "Pay %d coffee: move the barrier and act at one of its sides",
                MAX(0, 2 - d))
          ->value = 3;
      for (int t = 0; t < 2; t++) {
        int cost = MAX(0, g->tavern_taken[t] + 1 - d);
        if (!(p->tiles & tile_bits[t]) && g->tavern_taken[t] < 4 && p->coffee >= cost)
          ask_add(g, O_TAVERN, 1 + t, 0, "Pay %d coffee: take the %s tile", cost, tile_names[t])
            ->value = 10;
      }
      gboolean any_left = FALSE;
      for (int i = 0; i < 3; i++)
        any_left |= ruby_left(g, ruby_locs[i]);
      if (goods_ok && any_left && p->coffee >= MAX(0, 4 - d))
        ask_add(g, O_TAVERN, 3, 0,
                "Pay %d coffee and %s: a ruby from the Palace, Gemstone Dealer "
                "or Coffee House",
                MAX(0, 4 - d), desc)
          ->value = 50;
      ask_add(g, O_SKIP, 0, 0, "Skip");
      return ASK;
    }
    Opt o = answer(g);
    if (o.id != O_TAVERN)
      return done(g, f->a);
    switch (o.a) {
    case 0:
      pay_coffee(g, pi, 2, &f->a);
      call(g, f, 1, P_TAVERN_BARRIER, pi);
      return RUN;
    case 1:
    case 2: {
      int t = o.a - 1;
      pay_coffee(g, pi, g->tavern_taken[t] + 1, &f->a);
      g->tavern_taken[t]++;
      p->tiles |= tile_bits[t];
      glog(g, "%s takes the %s tile.", p->name, tile_names[t]);
      return done(g, f->a);
    }
    default:
      pay_coffee(g, pi, 4, &f->a);
      for (int k = 0; k < NGOODS; k++)
        p->goods[k] -= need[k];
      glog(g, "%s pays %s.", p->name, desc);
      g->tavern_alt ^= 1;
      f->step = 2;
      return RUN;
    }
  }
  case 1:
    return done(g, f->a);
  default: {
    if (!answered(g)) {
      ask_begin(g, pi, "Tavern: take the ruby from which location?");
      for (int i = 0; i < 3; i++)
        if (ruby_left(g, ruby_locs[i]))
          ask_add(g, O_LOC, ruby_locs[i], 0, "%s", loc_names[ruby_locs[i]])->loc = ruby_locs[i];
      return ASK;
    }
    int loc = answer(g).a;
    gain_ruby(g, pi, L_TAVERN, "at the Tavern");
    ruby_taken(g, loc);
    return done(g, f->a);
  }
  }
}

Res
h_coffee_house(Game *g, Frame *f)
{
  int pi = f->pi;
  Player *p = &g->p[pi];
  if (!answered(g)) {
    if (!ruby_left(g, L_COFFEE_HOUSE))
      return done(g, 0);
    ask_begin(g, pi, "Coffee House: a ruby costs %d coffee", g->coffee_price);
    if (p->coffee >= g->coffee_price)
      ask_add(g, O_RUBY, 0, 0, "Pay %d coffee for a ruby", g->coffee_price)->value = 50;
    ask_add(g, O_SKIP, 0, 0, "Skip");
    return ASK;
  }
  if (answer(g).id != O_RUBY)
    return done(g, 0);
  p->coffee -= g->coffee_price;
  glog(g, "%s pays %d coffee.", p->name, g->coffee_price);
  gain_ruby(g, pi, L_COFFEE_HOUSE, "from the Coffee House");
  ruby_taken(g, L_COFFEE_HOUSE);
  return done(g, 0);
}

/* A location's action.  a: the location. */
Res
h_location(Game *g, Frame *f)
{
  int pi = f->pi, loc = f->a;
  if (f->step > 0)
    return done(g, 0);
  g->did_action |= 1u << loc;
  static const Proc procs[NLOC + 1] = {
    [L_WAINWRIGHT] = P_WAINWRIGHT,     [L_FABRIC] = P_WAREHOUSE,
    [L_SPICE] = P_WAREHOUSE,           [L_FRUIT] = P_WAREHOUSE,
    [L_CARAVANSERY] = P_CARAVANSERY,   [L_FOUNTAIN] = P_FOUNTAIN_RETURN,
    [L_BLACK_MARKET] = P_BLACK_MARKET, [L_TEA_HOUSE] = P_TEA_HOUSE,
    [L_SMALL_MARKET] = P_MARKET,       [L_LARGE_MARKET] = P_MARKET,
    [L_POLICE] = P_POLICE,             [L_PALACE] = P_PALACE,
    [L_SMALL_MOSQUE] = P_MOSQUE,       [L_GREAT_MOSQUE] = P_MOSQUE,
    [L_GEMSTONE] = P_GEMSTONE,         [L_ROASTING] = P_ROASTING,
    [L_GUILD_HALL] = P_GUILD_HALL,     [L_TAVERN] = P_TAVERN,
    [L_COFFEE_HOUSE] = P_COFFEE_HOUSE,
  };
  if (loc == L_POST) {
    post_office(g, pi);
    return done(g, 0);
  }
  Frame *c = call(g, f, 1, procs[loc], pi);
  switch (loc) {
  case L_FABRIC:
    c->a = RED;
    break;
  case L_SPICE:
    c->a = GREEN;
    break;
  case L_FRUIT:
    c->a = YELLOW;
    break;
  case L_TEA_HOUSE:
    c->a = TRUE;
    c->b = 1;
    break;
  case L_SMALL_MARKET:
  case L_LARGE_MARKET:
    c->a = loc == L_LARGE_MARKET;
    break;
  case L_SMALL_MOSQUE:
  case L_GREAT_MOSQUE:
    c->a = loc;
    break;
  }
  return RUN;
}
