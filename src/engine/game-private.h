/* Internal state of the rules engine, shared by the engine's source files. */
#pragma once

#include "engine/game.h"

#define ROWS 4
#define COLS 5
#define NLOC 20
#define MAX_OPTS 256
#define MAX_ASSISTANTS 32
#define MAX_BARRIERS 1 /* there is a single barrier, which moves */
#define LOG_KEEP 150 /* log lines in the state JSON */
#define MAX_FRAMES 48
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

/* ------------------------------------------------------------------ */
/* Procedures
 *
 * The rules run as procedures on an explicit stack of frames, so that the
 * whole game, including where it is in the middle of a turn, is plain data:
 * it can be copied, saved and restored at any decision.
 *
 * A procedure is a handler that is called with its frame and returns what
 * the driver should do next:
 *   RUN   go on: the handler moved to another step or called a procedure
 *         (pushed a frame) that runs first;
 *   ASK   the handler built a prompt and waits for the answer: the driver
 *         calls it again, at the same step, with g->answer set;
 *   DONE  the procedure is finished (its frame is popped); a result for
 *         the caller is in g->ret;
 *   STOP  leave the driver (end of a simulated turn, end of the game).
 * Building a prompt must not change anything, so that the prompt can be
 * built again from the state alone (see rebuild_prompt()). */
typedef enum { RUN, ASK, DONE, STOP } Res;

typedef enum {
  /* game.c */
  P_GAME,
  P_TURN,
  P_ARRIVE,
  P_ASSISTANT_PHASE,
  P_MERCHANT_PHASE,
  P_ENCOUNTERS,
  P_ENCOUNTER,
  P_PAY_ENCOUNTER,
  P_END_WINDOW,
  P_CHOOSE_GOOD,
  P_GOODS_CHOICE,
  P_COUSIN_REWARD,
  P_RETURN_ASSISTANT,
  P_FOUNTAIN_RETURN,
  P_ROLL_DICE,
  /* actions.c */
  P_LOCATION,
  P_WAINWRIGHT,
  P_WAREHOUSE,
  P_CARAVANSERY,
  P_BLACK_MARKET,
  P_TEA_HOUSE,
  P_MARKET,
  P_POLICE,
  P_PALACE,
  P_MOSQUE,
  P_GEMSTONE,
  P_ROASTING,
  P_GUILD_HALL,
  P_TAVERN,
  P_TAVERN_BARRIER,
  P_COFFEE_HOUSE,
  /* cards.c */
  P_CARAVAN,
  P_DICE_RESOURCES,
  P_EXCHANGE,
  P_GUILD,
  P_MOSQUE_CARD,
  NPROC
} Proc;

typedef struct {
  int proc; /* Proc */
  int step;
  int pi;   /* the player it is about */
  /* Arguments and locals; what they mean depends on the procedure. */
  int a, b, c, d;
  int i, n;
  char text[96]; /* prompt text argument */
} Frame;

typedef Res (*Handler)(Game *g, Frame *f);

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
  int seq;    /* when it came to its merchant: a merchant's assistants are a
               * stack, and the one that came last is left first */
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
  guint32 seed;
  GRand *rng; /* NULL in simulations */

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

  /* Where the rules are: the procedure stack. */
  Frame stack[MAX_FRAMES];
  int depth;
  int asst_seq; /* Assistant.seq of the latest one to come to a merchant */
  int answer; /* for the top frame's prompt, -1: none yet */
  int ret;    /* result of the procedure that just finished */

  /* Prompt being asked. */
  int prompt_seat;
  int prompt_id;
  char prompt_text[256];
  Opt *o; /* MAX_OPTS entries */
  int nopts;

  /* Per turn. */
  int roll_d[2]; /* the dice of the last P_ROLL_DICE */
  gboolean yellow_used;
  guint did_action; /* bit per location whose action was done this turn */

  GPtrArray *log; /* NULL in simulations */
  GArray *history; /* of GameTurn; NULL in simulations */
  GameTurn cur;    /* the turn in progress */
  int log_seq;

  /* Every decision of the game, in order (real games only). */
  GArray *decisions; /* GameDecision */

  /* The turn in progress: the game as it was when the turn began, the
   * choices made since and how many random outcomes came up.  Undo restores
   * turn_start and resolves the choices kept again; choices up to
   * undo_floor cannot be taken back (something was revealed, or another
   * seat decided, after them).  Planning contexts carry the choices, too. */
  Game *turn_start;     /* real games only */
  GArray *turn_choices; /* int */
  int turn_random;
  guint undo_floor;
  guint turn_log_len;   /* log length when the turn began */
  guint turn_decisions; /* decisions->len when the turn began */

  /* Simulation (planning) state; see sim.c.  A simulation knows nothing
   * random: dice rolls and draws become events and unknown cards. */
  gboolean sim;     /* this is a planning copy */
  int solo_seat;    /* simulations only play this seat's turns */
  int planner_seat; /* in a planning context: whose view it is */
  int sim_turns;    /* turns a simulation has finished */
  gboolean waiting; /* stopped at a prompt with several options */
  guint64 turn_key; /* identifies the turn in progress (public facts only) */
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

/* Procedures (see above). */
extern const Handler proc_handlers[NPROC];
/* Calls procedure `proc` for player pi; the caller f goes on at step `next`
 * when it is done.  Returns the new frame, for its arguments. */
Frame *call(Game *g, Frame *f, int next, Proc proc, int pi);
/* Is there an answer to the prompt this frame asked?  answer() takes it. */
gboolean answered(Game *g);
Opt answer(Game *g);
/* Finishes a procedure with a result for its caller. */
Res done(Game *g, int ret);
/* Runs the procedures until a decision is needed, or the game (or a
 * simulated turn) ends. */
void game_resume(Game *g);
/* Builds the pending prompt again from the state (after a restore). */
gboolean rebuild_prompt(Game *g);
/* Ends the game: ranks the players and logs the winners. */
void finish(Game *g);

int die(Game *g);
int random_below(Game *g, int n);
void record_random(Game *g);
gboolean fogged(Game *g);
Game *game_clone(Game *g);

/* sim.c */
guint64 game_sim_hash(Game *g);
guint64 game_prompt_signature(Game *g);
int roll_plain(Game *g);
void discard_caravan(Game *g, int pi, int type);
int goods_total(const Player *p);
int cap(const Player *p);
void gain_good(Game *g, int pi, int good, int n);
void gain_coins(Game *g, int pi, int n);
void gain_coffee(Game *g, int pi, int n);
void gain_ruby(Game *g, int pi, int loc, const char *how);
/* P_CHOOSE_GOOD: a = with_coffee, b = only_gainable, text = the question;
 * returns the good (or COFFEE), -1 when nothing can be chosen.
 * P_GOODS_CHOICE: n goods of the player's choice, text = the question.
 * P_ROLL_DICE: a = red tile allowed, text = what for; returns the sum, and
 * leaves the dice in roll_d. */
Frame *call_choose_good(Game *g, Frame *f, int next, int pi, const char *why,
                        gboolean with_coffee, gboolean only_gainable);
Frame *call_roll_dice(Game *g, Frame *f, int next, int pi, gboolean red_ok,
                      const char *what);
int has_card(GArray *hand, int type);
void remove_card(GArray *hand, int type);
gboolean draw_caravan(Game *g, int pi);
gboolean draw_guild(Game *g, int pi);
void send_cousin_home(Game *g, int pi);
int exclusive_on_board(Game *g, int pi);
void add_assistant(Game *g, int pi);
void hold_assistant(Game *g, int i, int pi);
int top_assistant(Game *g, int pi);

/* actions.c */
void extend_wheelbarrow(Game *g, int pi);
void goods_desc(char *buf, gsize len, const int c[NGOODS]);
/* P_LOCATION: a = location.  P_TEA_HOUSE: a = red tile allowed, b = income
 * multiplier.  P_TAVERN: a = coffee discount; returns the discount left. */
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
/* P_CARAVAN: a = card.  P_GUILD: a = card; returns TRUE when the player
 * gets a new turn afterwards. */
gboolean caravan_anytime_ok(Game *g, int pi, int type);
gboolean guild_playable(Game *g, int pi, int type);

/* The handlers, by file. */
Res h_game(Game *g, Frame *f);
Res h_turn(Game *g, Frame *f);
Res h_arrive(Game *g, Frame *f);
Res h_assistant_phase(Game *g, Frame *f);
Res h_merchant_phase(Game *g, Frame *f);
Res h_encounters(Game *g, Frame *f);
Res h_encounter(Game *g, Frame *f);
Res h_pay_encounter(Game *g, Frame *f);
Res h_end_window(Game *g, Frame *f);
Res h_choose_good(Game *g, Frame *f);
Res h_goods_choice(Game *g, Frame *f);
Res h_cousin_reward(Game *g, Frame *f);
Res h_return_assistant(Game *g, Frame *f);
Res h_fountain_return(Game *g, Frame *f);
Res h_roll_dice(Game *g, Frame *f);
Res h_location(Game *g, Frame *f);
Res h_wainwright(Game *g, Frame *f);
Res h_warehouse(Game *g, Frame *f);
Res h_caravansery(Game *g, Frame *f);
Res h_black_market(Game *g, Frame *f);
Res h_tea_house(Game *g, Frame *f);
Res h_market(Game *g, Frame *f);
Res h_police(Game *g, Frame *f);
Res h_palace(Game *g, Frame *f);
Res h_mosque(Game *g, Frame *f);
Res h_gemstone(Game *g, Frame *f);
Res h_roasting(Game *g, Frame *f);
Res h_guild_hall(Game *g, Frame *f);
Res h_tavern(Game *g, Frame *f);
Res h_tavern_barrier(Game *g, Frame *f);
Res h_coffee_house(Game *g, Frame *f);
Res h_caravan(Game *g, Frame *f);
Res h_dice_resources(Game *g, Frame *f);
Res h_exchange(Game *g, Frame *f);
Res h_guild(Game *g, Frame *f);
Res h_mosque_card(Game *g, Frame *f);
