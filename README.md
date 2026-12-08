# Constantinopel

A server for the board game described in [rules.md](rules.md), written in C
with GLib, libsoup 3 and json-glib (see [tech.md](tech.md)). Players connect
from a browser or as bots.

## Build

```sh
meson setup build
ninja -C build
meson test -C build      # plays 600 complete bot games, checking invariants
```

Needs glib ≥ 2.74, libsoup-3.0 and json-glib-1.0.

## Run

```sh
./build/constantinopel-server --secret SERVER_SECRET [--port 8080] [--local]
```

The secret can also come from `$CONSTANTINOPEL_SECRET`. Without one the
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
./build/constantinopel-bot -u http://localhost:8080 -g GAMEID -s GAMESECRET -n 2

# create a 3-player game and fill it with bots (fast)
./build/constantinopel-bot -c 3 -n 3 -S SERVER_SECRET -s anything -d 0
```

The bot is greedy with some noise. It buys rubies when it can, but it moves
almost at random, so bot-only games are long.

## Layout

| Path | What |
| --- | --- |
| `src/engine/` | The rules: `game.c` (setup, turns, movement, assistants, encounters, dice), `actions.c` (the 20 locations), `cards.c` (Caravansery and Guild cards), `state.c` (JSON snapshots) |
| `src/server/main.c` | HTTP API, WebSocket protocol, one thread per game |
| `src/bot/` | Bot strategy (shared with the tests) and the bot client |
| `web/` | Browser client, embedded in the server binary as a GResource |
| `tests/test-engine.c` | Plays many complete games in-process |

### How the engine asks for decisions

Each decision is a **prompt**: a question with a list of legal options. A
client answers with an option index. The engine runs each game in its own
thread and blocks until the answer arrives. Validation is therefore
trivial: any index in range is a legal move. Bots and the GUI need no rules
knowledge. Larger choices are split into small steps, for example the Exchange
card is "give one item / done", repeated.

## Protocol

HTTP:

- `POST /api/games` with `{"server_secret", "game_secret", "players": 2-5, "tile_placement": bool, "shared_assistant": bool}` returns `201 {"game": "ID"}`.
- `GET /api/games` lists the games.

WebSocket `/ws` (JSON text messages):

| Direction | Message |
| --- | --- |
| → | `{"type":"join","game":ID,"secret":S,"name":N}`: take a seat |
| → | `{"type":"join","game":ID,"token":T}`: reconnect to your seat |
| ← | `{"type":"joined","game":ID,"token":T}` |
| ← | `{"type":"lobby","game":ID,"players":n,"seats":[{name,connected}]}` |
| ← | `{"type":"state","game":ID,"you":seat,"seats":[…],"state":{…}}`: the board as you may see it (your own hand only) |
| ← | `{"type":"prompt","id":P,"seat":s,"text":…,"options":[{i,kind,label,value,loc?,loc2?}]}`: only to the player who must decide |
| → | `{"type":"choose","prompt":P,"option":i}` |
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

- **Normal moves:** 1-2 orthogonal steps, never through another player's
  barrier.
- **Movement cards:** the 3-4 step card follows simple paths that also respect
  barriers. The corner card ignores barriers. The movement tile allows any
  distance in a straight line, stopping at barriers.
- **Being blocked in:** a merchant boxed in by barriers may stay where it is.
- **Barriers:** they are permanent, and each edge can hold only one. The
  Tavern's own action cannot be chosen through its barrier.

**Locations and cards**

- **Market rotation:** a market's sequence changes only when something was
  sold.
- **Roasting Plant:** up to 3 conversions, and the same kind may repeat.
- **Mosque requirement:** in a 2-player game the second tile of a colour
  needs 4 goods, as written.
- **Prices that rise:** the Tavern ruby raises the price of the location you
  take it from. So do the Guild cards for the Palace, Gemstone Dealer and
  Coffee House.
- **Guild cards:**
  - They are offered only when they would do something (for example, the
    goods for "red + green + yellow → 15 coins" are in hand).
  - The "any location" card sends your cousin home without a reward.
  - The Guild deck is reshuffled from its discard pile when empty, like the
    Caravansery deck.
- **Shared assistant (optional rule):** any merchant may pick up another
  player's shared assistant instead of leaving one. The Fountain and the yellow
  tile only return your exclusive assistants.

**End of game**

- **Tie:** if players are equal on rubies and coins, they share the win.
