# Constantinople

A server for the board game described in [rules.md](rules.md), written in C
with GLib, libsoup 3 and json-glib (see [tech.md](tech.md)). Players connect
from a browser, from the GTK desktop client, or as bots.

## Build

```sh
meson setup build
ninja -C build
meson test -C build      # plays 600 complete bot games, checking invariants
```

Needs glib ≥ 2.74, libsoup-3.0 and json-glib-1.0. The desktop client also
needs GTK ≥ 4.14 and libadwaita ≥ 1.6; it is built when they are found
(`-Dgtk=enabled` makes them required, `-Dgtk=disabled` skips the client).

## Run

```sh
./build/constantinople-server --secret SERVER_SECRET [--port 8080] [--local]
```

The secret can also come from `$CONSTANTINOPLE_SECRET`. Without one the
server makes one up and prints it.

Open `http://host:8080/`. To create a game you need the server secret, and you
choose a game secret. Other players then join with the game id and the game
secret. The game starts when every seat is taken. Seats are shuffled at the
start because the seat decides the starting coins. A browser that reloads, or
opens `http://host:8080/#GAMEID`, rejoins its seat automatically (the seat
token is kept in localStorage).

Bots:

```sh
# join an existing game with two bots
./build/constantinople-bot -u http://localhost:8080 -g GAMEID -s GAMESECRET -n 2

# create a 3-player game and fill it with bots (fast)
./build/constantinople-bot -c 3 -n 3 -S SERVER_SECRET -s anything -d 0
```

Desktop client (GTK 4 / libadwaita):

```sh
./build/constantinople-gtk                       # connect page: join or create
./build/constantinople-gtk -u http://host:8080 -g GAMEID -s GAMESECRET -n Name
./build/constantinople-gtk -g GAMEID             # rejoin a game you have a seat in
./build/constantinople-gtk --assets ~/my-tiles   # your own tile images, this session
```

In the lobby the game id and secret have copy buttons (the id is also under
the main menu during the game), and **Add Bot** fills an open seat with a
`constantinople-bot` started on your machine (Easy = greedy, Medium = depth
1, Hard = depth 2). It looks for the bot next to the client binary, then on
`PATH`. Bots leave by themselves when the game ends.

Click a highlighted tile to choose the option for that location; if a
location has several options, the sidebar lists just those. **Undo** (or
Ctrl+Z) takes back your last choice in your turn, one step at a time, until
something new has come to light: a die roll, a card drawn, a new market
sequence, or another player's decision. Other players see the board go back
too. When the game is over, **Save Log…** (in the game-over banner, the main
menu, or Ctrl+S) saves the whole game as a text file: the final standings,
then every event, turn by turn. The browser client has a **Save game log**
button for the same. The client keeps
your server address, name, seat tokens, game secrets and art settings in
`~/.config/constantinople/client.ini` (readable only by you), and notifies you when it is your move
while the window is in the background.

The tile art is built in: original illustrations made by
`art/generate.py` (`art/locations/NN.svg`). To use your own images, choose a
folder under Preferences → Board Art, or pass `--assets DIR`. Name the files
after the location number: `7.png`, `07.jpg`, `07-fountain.svg`, … (png,
jpg, webp or svg). Locations without a file keep the built-in art. Only use
images you have the rights to.

By default the bot plans ahead (see [Planning bots](#planning-bots)):
`--depth N` sets how many of its own turns it looks ahead, `--beam B` how
widely it searches, and `--weights FILE` its preference table. `--depth 0`
gives the old greedy bot, which moves almost at random.

## Layout

| Path | What |
| --- | --- |
| `src/engine/` | The rules: `game.c` (setup, turns, movement, assistants, encounters, dice), `actions.c` (the 20 locations), `cards.c` (Caravansery and Guild cards), `state.c` (JSON snapshots) |
| `src/server/main.c` | HTTP API and WebSocket protocol, all on one main loop |
| `src/engine/sim.c`, `planner.c` | Planning contexts, preference weights and the look-ahead search |
| `src/bot/` | Greedy fallback strategy and the bot client |
| `src/lab/main.c` | `constantinople-lab`: bot matches and weight evolution |
| `web/` | Browser client, embedded in the server binary as a GResource |
| `src/gtk/` | `constantinople-gtk`: `net.c` (HTTP and WebSocket), `board.c` (the board widget), `art.c` (built-in or custom tile art), `main.c` (pages, sidebar, preferences) |
| `art/` | Built-in tile illustrations and the script that generates them |
| `tests/test-engine.c` | Plays many complete games in-process; `tests/data/golden.txt` holds reference games |

### How the engine asks for decisions

Each decision is a **prompt**: a question with a list of legal options. A
client answers with an option index. Validation is therefore trivial: any
index in range is a legal move. Bots and the GUI need no rules knowledge.
Larger choices are split into small steps, for example the Exchange card is
"give one item / done", repeated.

The engine is driven by decisions. `game_new()` sets up a game and runs the
rules up to the first prompt. `game_choose(game, i)` answers it and runs on
to the next prompt or the end of the game. Prompts with a single option are
never asked.

- **Everything is data.** The rules run as procedures (a turn, a location's
  action, a card, a dice roll) on an explicit stack of frames inside the
  `Game`, not on the C stack. A handler is called with its frame. It moves
  to another step, calls a procedure, asks (builds a prompt and waits for
  the answer), or finishes with a result for its caller. Building a prompt
  never changes anything, so the pending prompt can always be built again
  from the state. A game can therefore be copied, serialized and restored at
  any decision.
- **Decisions.** Every decision is recorded as `{seat, option}`
  (`game_decisions()`). The seed plus the decisions are the whole game:
  `game_replay()` resolves them again and reaches the same position.
- **Undo** puts the game back as it was when the turn began and resolves the
  turn's choices again, all but the last. The random generator is part of
  that snapshot, so the dice and cards come out the same. Choices made
  before a die roll, a card draw, a market sequence change or another seat's
  decision are locked (`game_can_undo()`).
- **The server** calls `game_choose()`/`game_undo()` when an answer arrives
  and broadcasts the new state, all on its main loop. Tests and the lab use
  `game_run()`, which asks a callback at every decision.

## Planning bots

The planner looks ahead over the bot's **own** coming turns (the depth; 1
means the rest of the current turn). Opponents are frozen while it plans. It
scores the position at the end of every line with a **preference table**:
one weight per ruby, coin, coffee, good, wheelbarrow extension, tile,
assistant with the merchant, cousin at home, and each Caravansery and Guild
card type. It then makes the decision that starts the best line.

- **Randomness is not simulated.** Past the decision being made, a Tea House
  visit, a Black Market roll, the Guild card's blue roll and the dice card
  are counted as events with their own weights. Drawn cards are unknown cards
  (`caravan_unknown`, `guild_unknown`), and moved encounters leave the board.
  The weights can then settle on what those outcomes are worth on average.
  Dice prompts that happen for real (announcing a Tea House number, using
  the red tile or die card) are decided from the expected value instead.
  The bot's opponents are frozen, too: only its own turns are played.
- **No cheating.** The planner sees the game as the bot would: opponents'
  hands, the draw piles and the face-down Guild discards are unknown cards.
- **How it simulates.** A *planning context* is a copy of the game at the
  decision being made, as the bot may know it. Every simulation copies the
  context and follows one line of choices with `game_choose()`, through as
  many of its own turns as the depth asks for.
- **Search.** The search is a beam search. After every decision step it
  keeps the `beam` best lines per option of the decision being made, so each
  option is followed to the horizon. Lines reaching the same position are
  merged. `budget` caps the number of simulations per decision. Within a
  turn the bot follows its plan until something unexpected happens (a new
  random result, or a prompt the plan did not foresee), and then replans.
- **Network bots.** They ask the server for planning contexts by joining with
  `"planner": true`. Their prompts then carry a `"plan"` object: the
  position, including the procedure stack, from which the bot rebuilds the
  prompt (format version 2).

### Experiments

```sh
# who wins: greedy vs. look-ahead 1-3 (seats rotate; runs on all cores)
./build/constantinople-lab match -g 200 -p 4 greedy \
    plan:depth=1,beam=8 plan:depth=2,beam=8 plan:depth=3,beam=32

# evolve the preference table, then pit it against the defaults
./build/constantinople-lab evolve -P 32 -G 50 -r 12 -d 2 -b 4 -o best.weights
./build/constantinople-lab match -g 400 plan:depth=2,beam=4,name=default \
    plan:depth=2,beam=4,weights=best.weights,name=evolved
```

A plan spec can add `script=wheel`: the hand-coded wheelbarrow strategy in
`src/bot/wheelbarrow.c`. It extends the wheelbarrow, fills it at the
warehouses, and takes mosque tiles (pairs first), selling at the markets when
it needs coins. It only steers the moves and makes the purchases; the planner
underneath decides everything else. `script=mosque` is the same without the
extensions. `script=pair` goes only for the Small Mosque pair, and only on
boards where the Fabric and Spice Warehouses and the Small Mosque are one
move apart; otherwise it leaves every decision to the planner. `script=chain`
continues after the pair towards the Great Mosque's blue tile: the Black
Market (better rolls with the red tile), the Tea House when short of coins,
blue goods bought with the green tile and taken from the Smuggler.
`script=chainall` does the same on every board. These scripts exist only in the lab, not in the network bot.

`match` reports the win rate against the fair share, rubies, milliseconds and
simulations per decision. In `evolve`, each generation every individual plays
`-r` games against others from the population. Fitness is the win share, with
rubies as a tie-breaker. The best quarter survives, and the rest are mutated
crossovers of the better half. The best weights are saved after every
generation. Weights files are plain key files (`[weights]`, `ruby=40`, …);
missing keys keep their defaults. The planner does not simulate dice: a Tea House visit or a Black
Market roll counts as an event valued by `tea_house` or `black_market`, or
by `tea_house_red` or `black_market_red` when the player holds the red tile.
The red tile improves those rolls (Tea House 4.9 → 7.1 coins on average,
Black Market 0.94 → 1.63 blue goods).

Because the population only plays itself, its fitness is relative. `evolve
--check N` adds an absolute yardstick: after each generation the best plays
N games in one seat against the starting weights in all the others (fresh
seeds each time). `-o` then keeps the weights that did best in that check.
`constantinople-lab weights FILE...` lists every weight next to its default.
`--baseline FILE` plays the check games against other weights. `--fix
extension=25` (repeatable) holds a weight constant, to ask what the best
strategy looks like when a bot is committed to something. Scores are only
compared, so scaling every weight together changes nothing. `evolve`
therefore keeps the weights in coins (coin = 1); otherwise a fixed weight
could be scaled away.

#### Routes and statistics

`match` and `evolve` take `--routes FILE`, which appends one JSON line per
game: the board, the players, and every turn as `[seat, round, location,
guild card, [actions], [ruby sources], coins, rubies, tiles]`. The engine records
these turns for real games only (`game_history()`), not in planning
simulations.

```sh
./build/constantinople-lab match -g 400 --routes runs/d1.jsonl plan:depth=1,beam=8
./build/constantinople-lab stats runs/d1.jsonl              # the report
./build/constantinople-lab stats --show 5 runs/d1.jsonl     # plus 5 winning routes
./build/constantinople-lab stats --bot evolved --skip 2000 runs/*.jsonl
```

`stats` compares the winners with the other players:
- game length, and the win rate by seat;
- where the rubies come from: the win rate of players who used each source,
  or for whom it was the main source;
- the pace (the mean round of each ruby);
- visits per location and how often the action was carried out;
- Guild cards played;
- tiles: who got which, when, whether they were the first to take it, and the
  win rate of each Great Mosque combination (only for routes recorded since the
  tile field was added);
- first moves;
- the most common winning ruby mixes.

`--bot` restricts it to players whose bot name contains the text, and `--skip`
drops the first games, for example the early generations of an evolution.

## Protocol

HTTP:

- `POST /api/games` with `{"server_secret", "game_secret", "players": 2-5, "fountain_center": bool, "gambling_apart": bool, "shared_assistant": bool}` returns `201 {"game": "ID"}`.
- `GET /api/games` lists the games.

WebSocket `/ws` (JSON text messages):

| Direction | Message |
| --- | --- |
| → | `{"type":"join","game":ID,"secret":S,"name":N}`: take a seat (`"planner":true` adds a planning context to every prompt) |
| → | `{"type":"join","game":ID,"token":T}`: reconnect to your seat |
| ← | `{"type":"joined","game":ID,"token":T}` |
| ← | `{"type":"lobby","game":ID,"players":n,"seats":[{name,connected}]}` |
| ← | `{"type":"state","game":ID,"you":seat,"seats":[…],"state":{…}}`: the board as you may see it (your own hand only) |
| ← | `{"type":"prompt","id":P,"seat":s,"text":…,"can_undo":b,"options":[{i,kind,label,value,loc?,loc2?}]}`: only to the player who must decide |
| → | `{"type":"choose","prompt":P,"option":i}` |
| → | `{"type":"undo","prompt":P}`: take back your last choice this turn, when the prompt has `"can_undo":true`; the prompt you made it at comes again |
| ← | `{"type":"log","game":ID,"lines":[…]}`: the whole game log, sent once the game is over (the state only carries the latest lines) |
| ← | `{"type":"error","message":…}` |

`kind` is a category (`move`, `ruby`, `sell`, `skip`, `end_turn`, …), `loc`
is the location an option refers to (the GUI makes those tiles clickable),
and `value` is a rough worth for bots.

Nothing is persisted. Idle games are dropped: lobbies after 15 minutes with
nobody connected, running games after an hour, finished games after 10
minutes.

## Rule interpretations

Where rules.md was ambiguous I chose the following. Each one is easy to change
in the engine.

**Turn structure**

- **Arriving at a location:** you collect your own assistant if one is there.
  Otherwise you leave one, or end the turn. With no assistant to leave, you
  get no action (except at the Fountain, which needs no assistant and no
  payment to other merchants).
- **Other merchants:** next you pay the other merchants (2 coins each) or end
  the turn. Then you do the action, which you may skip, and then the
  encounters.
- **Encounters:** they happen whenever you met the location's requirements,
  even if you skipped the action itself. Cousins of other players are always
  sent back, each with a reward. Governor, Smuggler and Coffee Trader are
  optional.
- **"Jail":** taken to mean the Police Station (12).
- **Encounter placement:** with 2d6 it is always one of locations 2-12.
- **Card timing:** "Any time" Caravansery cards are offered before you move,
  after you arrive (before the action), and at the end of the turn.
  Movement cards are offered as move options, the die card at every dice roll,
  and the "sell any goods" card at the market.
- **"Sell any goods" card:** it applies to the **Small** Market (10). The card
  text says "(11)" but names the Small Market.
- **Redo cards:** "do location X again" is playable once X's action was done
  this turn, by any means. The last card ("after location 20 … do location 2
  again") is read as Coffee House **20** again.
- **Who acts without an assistant:** actions done by the cousin (Police
  Station), through a Tavern barrier, or by the "any location" Guild card need
  no assistant. They also pay no merchants and trigger no encounters.

**Movement and barriers**

- **Normal moves:** 1-2 orthogonal steps, never through the barrier unless
  you placed it last.
- **Movement cards:** the 3-4 step card follows simple paths that also respect
  the barrier. The corner card ignores it. The movement tile allows any
  distance in a straight line, stopping at the barrier.
- **The barrier:** there is only one. Placing it moves it, and only the
  player who placed it last may pass through it. It may be put back on the
  edge where it already is, which makes it the placer's. The Tavern's own
  action cannot be chosen through the barrier.

**Locations and cards**

- **Market rotation:** a market's sequence changes only when something was
  sold.
- **Roasting Plant:** up to 3 conversions, and the same kind may repeat.
- **Mosque requirement:** in a 2-player game the second tile of a colour
  needs 4 goods, as written.
- **Prices that rise:** the Tavern ruby raises the price of the location you
  take it from. So do the Guild cards for the Palace, Gemstone Dealer and
  Coffee House.
- **Rubies that run out:** the Sultan's Palace, the Gemstone Dealer and the
  Coffee House have no rubies left once their last price has been paid (the
  sixth Palace price, 23 coins, 10 coffee). After that, neither the
  location, the Tavern, nor a card can take a ruby from them, and the board
  shows "No rubies left".
- **Guild cards:**
  - They are offered only when they would do something (for example, the
    goods for "red + green + yellow → 15 coins" are in hand).
  - The "any location" card sends your cousin home without a reward.
  - The Guild deck is reshuffled from its discard pile when empty, like the
    Caravansery deck.
- **Shared assistant (optional rule):** any merchant may pick up another
  player's shared assistant instead of leaving one. The Fountain and the yellow
  tile only return your exclusive assistants.
- **Assistants are a stack:** the assistant that came to your merchant last
  is the one you leave next, so you cannot choose when to use a shared
  assistant you carry. The button says when the one on top is shared.

**End of game**

- **Tie:** most rubies wins; then most coins, then most goods (coffee does not
  count), then most Caravansery cards left. Players equal on all four share
  the win. Guild cards do not count.
