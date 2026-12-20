/* A hand-coded "wheelbarrow" strategy, played on top of another bot.
 *
 * The human plan: extend the wheelbarrow to its full size early (the third
 * extension is a ruby), fill it at the warehouses, and use the room to take
 * the mosque tiles that need 3 or 4 goods, completing pairs for rubies.  The
 * strategy only steers: it picks where to go while it has a goal and makes
 * sure the purchase happens when it gets there.  Every other decision is
 * left to the bot underneath (usually the planner). */
#pragma once

#include "engine/game.h"

G_BEGIN_DECLS

typedef struct WheelBot WheelBot;

typedef enum {
  WHEEL_FULL,   /* extensions, warehouses, all mosque tiles */
  WHEEL_MOSQUE, /* the same without the extensions */
  WHEEL_PAIR,   /* only the Small Mosque pair, and only when the Fabric and
                 * Spice warehouses and the Small Mosque are one move apart */
  WHEEL_CHAIN,  /* the pair, then the blue tile: Black Market and Tea House
                 * with the red tile's better rolls, blue goods bought with
                 * the green tile and from the Smuggler */
  WHEEL_CHAIN_ALL, /* WHEEL_CHAIN on every board, near or not */
} WheelMode;

WheelBot *wheel_new(WheelMode mode);
void wheel_free(WheelBot *w);

/* Called in GameIO.choose with the decision the underlying bot would make
 * (or -1).  Returns the option to take instead, or `suggested` to keep it. */
int wheel_choose(WheelBot *w, Game *game, int seat, int suggested);

/* Statistics: moves the strategy decided instead of the underlying bot. */
int wheel_overrides(WheelBot *w);

G_END_DECLS
