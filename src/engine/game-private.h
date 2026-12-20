/* Internal state of the rules engine, shared by the engine's source files. */
#pragma once

#include "engine/game.h"

#include <setjmp.h>

#define ROWS 4
#define COLS 5
#define NLOC 20
#define MAX_OPTS 256
#define MAX_ASSISTANTS 32
#define MAX_BARRIERS 1 /* there is a single barrier, which moves */
#define LOG_KEEP 150
#define RESOURCE_MAX 250
#define RUBIES_TO_END 6

/* Goods.  The value doubles as the bit index of the matching mosque tile. */
enum { RED, GREEN, YELLOW, BLUE, NGOODS };
#define COFFEE NGOODS /* used where a choice may also be coffee */

enum {
  L_WAINWRIGHT = 1,
  L_FABRIC,
  L_SPICE,
  L_FRUIT,
  L_POST,
  L_CARAVANSERY,
  L_FOUNTAIN,
  L_BLACK_MARKET,
  L_TEA_HOUSE,
  L_SMALL_MARKET,
  L_LARGE_MARKET,
  L_POLICE,
  L_PALACE,
  L_SMALL_MOSQUE,
  L_GREAT_MOSQUE,
  L_GEMSTONE,
  L_ROASTING,
  L_GUILD_HALL,
  L_TAVERN,
  L_COFFEE_HOUSE,
};

/* Tiles: the four mosque tiles use the goods' bit index. */
#define TILE(good) (1u << (good))
#define T_MOVEMENT (1u << 4)
#define T_ENCOUNTER (1u << 5)
G_STATIC_ASSERT(TILE(RED) == GAME_TILE_RED && TILE(BLUE) == GAME_TILE_BLUE &&
                T_MOVEMENT == GAME_TILE_MOVEMENT && T_ENCOUNTER == GAME_TILE_ENCOUNTER);

enum {
  C_GOOD,
  C_COINS5,
  C_REDO_PALACE,
  C_REDO_POST,
  C_COUSIN,
  C_MOVE0,
  C_MOVE34,
  C_RETURN_ASSISTANT,
  C_ANY_MARKET,
  C_COFFEE2,
  C_GUILD_FOR_COFFEE,
  C_REDO_GEMSTONE,
  C_COFFEE_COINS,
  C_DICE_RESOURCES,
  C_EXCHANGE,
  C_DIE_SIX,
  C_CORNER,
  C_REDO_WAINWRIGHT,
  C_REDO_COFFEE_HOUSE,
  NCARAVAN
};
/* A card whose face the viewer cannot know (planning simulations only). */
#define C_UNKNOWN NCARAVAN

enum {
  G_WHEELBARROW,
  G_MAX_RED,
  G_MAX_YELLOW,
  G_MAX_GREEN,
  G_COINS_GOODS,
  G_CARAVAN3,
  G_FOUNTAIN_TURN,
  G_BLACK_MARKET,
  G_TEA_HOUSE,
  G_SELL15,
  G_SELL20,
  G_LOCATION,
  G_PALACE,
  G_SMALL_MOSQUE,
  G_GREAT_MOSQUE,
  G_GEMSTONE,
  G_COFFEE5,
  G_COFFEE_GUILD,
  G_TAVERN,
  G_COFFEE_HOUSE,
  NGUILD
};
#define G_UNKNOWN NGUILD

enum { E_GOVERNOR, E_SMUGGLER, E_COFFEE_TRADER, NENC };
/* GameTurn.enc_at and enc_used use this order. */
G_STATIC_ASSERT(NENC == 3 && E_GOVERNOR == 0 && E_SMUGGLER == 1 && E_COFFEE_TRADER == 2);

/* Option ids.  Each maps to a kind string (for GUI and bots) in game.c. */
typedef enum {
  O_MOVE,
  O_GUILD,
  O_CARD,
  O_YELLOW_TILE,
  O_END_TURN,
  O_DROP,
  O_PICKUP,
  O_PAY,
  O_ACT,
  O_SKIP,
  O_GOOD,
  O_LOC,
  O_ASSISTANT,
  O_NUMBER,
  O_DICE_ACCEPT,
  O_DICE_MOD,
  O_SELL,
  O_RUBY,
  O_UPGRADE,
  O_TILE,
  O_DRAW,
  O_DISCARD,
  O_PAY_COINS,
  O_PAY_GOOD,
  O_REWARD,
  O_BARRIER,
  O_TAVERN,
  O_DONE,
  O_USE,
  O_RETURN_ALL,
  NOPTKIND
} OptId;

/* Movement methods (Opt.b for O_MOVE). */
enum { MV_NORMAL, MV_STRAIGHT, MV_ZERO, MV_34, MV_CORNER, MV_STAY };

/* Dice modifications (Opt.a for O_DICE_MOD). */
enum { DM_RED4_0, DM_RED4_1, DM_REROLL, DM_SIX_0, DM_SIX_1 };

/* Why a location action is carried out. */
typedef enum { CTX_MERCHANT, CTX_COUSIN, CTX_TAVERN, CTX_GUILD, CTX_REDO } Ctx;

typedef struct {
  OptId id;
  int a, b;
  int loc, loc2; /* locations the option refers to, for the GUI */
  int value;     /* rough worth, a hint for bots */
  char label[128];
} Opt;

typedef struct {
  int owner;  /* player the assistant originally belongs to */
  int holder; /* player whose merchant carries it (when loc == 0) */
  int loc;    /* location it is placed on, 0 = with a merchant */
  gboolean exclusive;
} Assistant;

typedef struct {
  int ca, cb; /* cells */
  int owner;
} Barrier;

typedef struct {
  char name[64];
  int coins, coffee;
  int goods[NGOODS];
  int extensions;
  int rubies;
  GArray *caravan; /* int card types */
  GArray *guild;   /* int card types */
  int merchant;    /* location */
  int cousin;      /* location */
  guint tiles;
  gboolean placed_any;
} Player;

struct Game {
  int n;
  Player p[GAME_MAX_PLAYERS];
  GameOptions opts;
  GRand *rng;
  const GameIO *io;
  gpointer io_data;

  int board[NLOC];      /* cell -> location */
  int cell[NLOC + 1];   /* location -> cell */

  Assistant asst[MAX_ASSISTANTS];
  int nasst;
  Barrier bar[MAX_BARRIERS];
  int nbar;
  int enc[NENC];

  GArray *cdeck, *cdisc, *gdeck, *gdisc;

  int post_visits;
  int morder[2][5]; /* shuffled sequence order, per market */
  int mpos[2];      /* index into morder of the active sequence */
  int mactive[2];   /* active sequence per market, -1 when unknown */
  /* Ruby prices; one step past the last price means sold out. */
  int palace_step;  /* 0-5, PALACE_SOLD_OUT */
  int gem_price;    /* 12-23, GEM_SOLD_OUT */
  int coffee_price; /* 6-10, COFFEE_SOLD_OUT */
  int tavern_alt;
  int mosque_taken[NGOODS];
  int tavern_taken[2]; /* movement, encounter */

  int current;
  int turn_no;
  gboolean finishing, ended;
  guint winners;

  /* Prompt being asked. */
  int prompt_seat;
  int prompt_id;
  char prompt_text[256];
  Opt *o; /* MAX_OPTS entries */
  int nopts;

  /* Per turn. */
  gboolean yellow_used;
  guint did_action; /* bit per location whose action was done this turn */

  GPtrArray *log; /* NULL in simulations */
  GArray *history; /* of GameTurn; NULL in simulations */
  GameTurn cur;    /* the turn in progress */
  int log_seq;

  /* Record of the turn in progress, for planning bots: the game as it was
   * when the turn began, the choices made since (prompts with more than one
   * option) and every random outcome since. */
  Game *turn_start;
  GArray *turn_choices;
  GArray *turn_random;

  /* Undo (real games only).  turn_choices up to undo_floor cannot be taken
   * back: something was revealed, or another seat decided, after them.  An
   * undo restores turn_start and replays the choices kept, from replay. */
  jmp_buf *undo_jb;   /* set while a turn is played */
  guint undo_floor;
  GArray *replay;
  guint replay_pos;
  guint turn_log_len; /* log length when the turn began */

  /* Simulation (planning) state; see sim.c. */
  gboolean sim;         /* this is a planning copy */
  int solo_seat;        /* simulations only play this seat's turns */
  int planner_seat;     /* in a planning context: whose view it is */
  gboolean fog;         /* past the decision point: randomness is unknown */
  GArray *rand_script;  /* random outcomes to replay (simulations) */
  guint rand_pos;
  GArray *choice_script; /* choices to replay up to the decision point */
  int ev_tea, ev_black_market, ev_blue_roll, ev_dice_resources;
  /* The same events for a player with the red tile, which improves the roll
   * (Tea House 4.9 -> 7.1 coins, Black Market 0.94 -> 1.63 blue goods). */
  int ev_tea_red, ev_black_market_red;
};

/* game.c */
extern const char *const loc_names[NLOC + 1];
extern const char *const good_names[NGOODS + 1];
extern const char *const caravan_names[NCARAVAN + 1];
extern const char *const guild_names[NGUILD + 1];
extern const char *const enc_names[NENC];
extern const char *const opt_kinds[NOPTKIND];

void glog(Game *g, const char *fmt, ...) G_GNUC_PRINTF(2, 3);
void ask_begin(Game *g, int seat, const char *fmt, ...) G_GNUC_PRINTF(3, 4);
Opt *ask_add(Game *g, OptId id, int a, int b, const char *fmt, ...) G_GNUC_PRINTF(5, 6);
Opt ask(Game *g);

int die(Game *g);
int random_below(Game *g, int n);
void record_random(Game *g, int v);
int replay_random(Game *g);
gboolean fogged(Game *g);
Game *game_clone(Game *g);

/* sim.c */
guint64 game_sim_hash(Game *g);
guint64 game_prompt_signature(Game *g);
int roll_plain(Game *g);
int roll_dice(Game *g, int pi, gboolean red_ok, const char *what, int out[2]);
void discard_caravan(Game *g, int pi, int type);
int goods_total(const Player *p);
int cap(const Player *p);
void gain_good(Game *g, int pi, int good, int n);
void gain_coins(Game *g, int pi, int n);
void gain_coffee(Game *g, int pi, int n);
void gain_ruby(Game *g, int pi, int loc, const char *how);
int choose_good(Game *g, int pi, const char *why, gboolean with_coffee, gboolean only_gainable);
void gain_goods_choice(Game *g, int pi, int n, const char *why);
int has_card(GArray *hand, int type);
void remove_card(GArray *hand, int type);
gboolean draw_caravan(Game *g, int pi);
gboolean draw_guild(Game *g, int pi);
void cousin_reward(Game *g, int pi);
void send_cousin_home(Game *g, int pi);
int exclusive_on_board(Game *g, int pi);
void return_assistant_choice(Game *g, int pi, const char *why);
void add_assistant(Game *g, int pi);
void fountain_return(Game *g, int pi);

/* actions.c */
void extend_wheelbarrow(Game *g, int pi);
void goods_desc(char *buf, gsize len, const int c[NGOODS]);
void location_action(Game *g, int pi, int loc, Ctx ctx);
void tea_house(Game *g, int pi, gboolean red_ok, int mult);
void tavern_action(Game *g, int pi, int *discount);
gboolean mosque_tile_available(Game *g, int pi, int good, int need);
void take_mosque_tile(Game *g, int pi, int good);
const int *palace_cost(int step);
enum { PALACE_SOLD_OUT = 6, GEM_SOLD_OUT = 24, COFFEE_SOLD_OUT = 11 };
/* The Sultan's Palace, Gemstone Dealer and Coffee House: rubies left? */
gboolean ruby_left(Game *g, int loc);
/* A ruby was taken from one of them: next price, or sold out. */
void ruby_taken(Game *g, int loc);
int market_seq_count(int market, int seq, int good);
int market_coins(int market, int n);
int post_reward(int visit, int what);
int mosque_requirement(Game *g, int good);
int tavern_ruby_goods(int alt, int good);

/* cards.c */
gboolean caravan_anytime_ok(Game *g, int pi, int type);
void play_caravan(Game *g, int pi, int type);
gboolean guild_playable(Game *g, int pi, int type);
gboolean play_guild(Game *g, int pi, int type);
