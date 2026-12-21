"use strict";

// Browser client for constantinople-server.  Everything the server sends is
// rendered with textContent, never as HTML.

const PLAYER_COLORS = ["var(--p0)", "var(--p1)", "var(--p2)", "var(--p3)", "var(--p4)"];
const GOODS = ["red", "green", "yellow", "blue"];
const ENC_SHORT = { "Governor": "Gov", "Smuggler": "Smug", "Coffee Trader": "Cof" };

const $ = (id) => document.getElementById(id);

function el(tag, attrs = {}, ...children) {
  const e = document.createElement(tag);
  for (const [k, v] of Object.entries(attrs)) {
    if (k === "class") e.className = v;
    else if (k === "style") e.style.cssText = v;
    else if (k.startsWith("on")) e.addEventListener(k.slice(2), v);
    else e.setAttribute(k, v);
  }
  for (const c of children) {
    if (c == null || c === false) continue;
    e.append(c instanceof Node ? c : document.createTextNode(String(c)));
  }
  return e;
}

const app = {
  ws: null,
  gameId: null,
  token: null,
  pendingJoin: null,
  state: null,
  seats: [],
  you: -1,
  prompt: null,
  fullLog: null, // the whole game log, once the game is over
  filterLoc: 0,
  retry: 0,
};

/* ------------------------------------------------------------ screens */

function show(screen) {
  for (const s of ["lobby", "waiting", "game"]) $(s).classList.toggle("hidden", s !== screen);
}

function setConn(on) {
  const c = $("conn");
  c.textContent = on ? "connected" : "offline";
  c.className = "conn " + (on ? "on" : "off");
}

function lobbyError(msg) {
  $("lobby-error").textContent = msg || "";
}

/* ---------------------------------------------------------- websocket */

function connect() {
  if (app.ws) app.ws.close();
  const ws = new WebSocket((location.protocol === "https:" ? "wss" : "ws") + "://" + location.host + "/ws");
  app.ws = ws;
  ws.onopen = () => {
    setConn(true);
    app.retry = 0;
    if (app.pendingJoin) send(app.pendingJoin);
    else if (app.token) send({ type: "join", game: app.gameId, token: app.token });
  };
  ws.onmessage = (ev) => {
    let msg;
    try { msg = JSON.parse(ev.data); } catch { return; }
    handle(msg);
  };
  ws.onclose = () => {
    if (app.ws !== ws) return;
    setConn(false);
    app.ws = null;
    if (app.token) {
      app.retry = Math.min(app.retry + 1, 10);
      setTimeout(() => { if (!app.ws) connect(); }, 500 * app.retry);
    }
  };
}

function send(obj) {
  if (app.ws && app.ws.readyState === WebSocket.OPEN) app.ws.send(JSON.stringify(obj));
}

function handle(msg) {
  switch (msg.type) {
    case "joined":
      app.gameId = msg.game;
      app.fullLog = null;
      app.token = msg.token;
      app.pendingJoin = null;
      localStorage.setItem("cp:" + msg.game, msg.token);
      if (location.hash.slice(1) !== msg.game) history.replaceState(null, "", "#" + msg.game);
      $("game-label").textContent = "Game " + msg.game;
      break;
    case "lobby":
      app.seats = msg.seats;
      renderWaiting(msg);
      show("waiting");
      break;
    case "state":
      app.state = msg.state;
      app.seats = msg.seats;
      app.you = msg.you;
      if (app.state.waiting_for !== app.you) app.prompt = null;
      show("game");
      render();
      break;
    case "log":
      app.fullLog = msg.lines;
      render();
      break;
    case "prompt":
      app.prompt = msg;
      app.filterLoc = 0;
      render();
      break;
    case "error":
      if (app.pendingJoin || !app.state) {
        lobbyError(msg.message);
        if (/token/i.test(msg.message)) {
          localStorage.removeItem("cp:" + app.gameId);
          app.token = null;
          show("lobby");
        }
        app.pendingJoin = null;
      } else {
        console.warn(msg.message);
      }
      break;
  }
}

/* -------------------------------------------------------------- lobby */

$("create-form").addEventListener("submit", async (ev) => {
  ev.preventDefault();
  lobbyError("");
  const f = new FormData(ev.target);
  const body = {
    server_secret: f.get("server_secret"),
    game_secret: f.get("game_secret"),
    players: Number(f.get("players")),
    fountain_center: f.get("fountain_center") === "on",
    gambling_apart: f.get("gambling_apart") === "on",
    shared_assistant: f.get("shared_assistant") === "on",
  };
  let res, data;
  try {
    res = await fetch("/api/games", { method: "POST", body: JSON.stringify(body) });
    data = await res.json();
  } catch (e) {
    lobbyError("Could not reach the server.");
    return;
  }
  if (!res.ok) {
    lobbyError(data.error || "Could not create the game.");
    return;
  }
  localStorage.setItem("cp:name", f.get("name"));
  join(data.game, body.game_secret, f.get("name"));
});

$("join-form").addEventListener("submit", (ev) => {
  ev.preventDefault();
  lobbyError("");
  const f = new FormData(ev.target);
  localStorage.setItem("cp:name", f.get("name"));
  join(f.get("game").trim().toUpperCase(), f.get("secret"), f.get("name"));
});

function join(game, secret, name) {
  app.gameId = game;
  app.pendingJoin = { type: "join", game, secret, name };
  connect();
}

function renderWaiting(msg) {
  $("wait-id").textContent = msg.game;
  $("wait-bot").textContent =
    `constantinople-bot -u ${location.origin} -g ${msg.game} -s <secret> -n <count>`;
  const ul = $("wait-seats");
  ul.replaceChildren();
  for (let i = 0; i < msg.players; i++) {
    const s = msg.seats[i];
    ul.append(el("li", {}, s ? s.name : "(open seat)"));
  }
}

/* --------------------------------------------------------------- game */

function render() {
  const st = app.state;
  if (!st) return;
  renderBoard(st);
  renderPrompt(st);
  renderPlayers(st);
  renderHand(st);
  renderLog(st);
  const mine = app.prompt && app.prompt.seat === app.you;
  document.title = (mine ? "▶ Your move – " : "") + "Constantinople";
}

function promptLocs() {
  const locs = new Map();
  if (!app.prompt) return locs;
  for (const o of app.prompt.options) {
    for (const l of [o.loc, o.loc2]) {
      if (!l) continue;
      if (!locs.has(l)) locs.set(l, []);
      locs.get(l).push(o);
    }
  }
  return locs;
}

function renderBoard(st) {
  const board = $("board");
  board.replaceChildren();
  const cellOf = {};
  st.board.forEach((loc, c) => { cellOf[loc] = c; });
  const choosable = promptLocs();
  const me = st.players[app.you];

  st.board.forEach((loc, cell) => {
    const info = st.locations[loc];
    const tokens = el("div", { class: "tokens" });

    st.players.forEach((p, i) => {
      if (p.merchant === loc)
        tokens.append(el("i", {
          class: "tok merchant",
          style: `background:${PLAYER_COLORS[i]}`,
          title: `${p.name}'s merchant (${p.assistants_held} assistants)`,
        }, p.assistants_held));
    });
    for (const a of st.assistants) {
      if (a.loc === loc)
        tokens.append(el("i", {
          class: "tok assistant" + (a.shared ? " shared" : ""),
          style: `background-color:${PLAYER_COLORS[a.owner]}`,
          title: `${st.players[a.owner].name}'s ${a.shared ? "shared " : ""}assistant`,
        }));
    }
    st.players.forEach((p, i) => {
      if (p.cousin === loc)
        tokens.append(el("i", {
          class: "tok cousin",
          style: `border-color:${PLAYER_COLORS[i]}`,
          title: `${p.name}'s cousin`,
        }));
    });
    for (const e of st.encounters) {
      if (e.loc === loc)
        tokens.append(el("i", { class: "tok enc", title: e.name }, ENC_SHORT[e.name] || e.name));
    }

    const tile = el("div", {
      class: "tile",
      title: `${info.name} (${loc}): ${info.text}`,
    },
      el("span", { class: "num" }, loc),
      el("div", { class: "name" }, info.name),
      el("div", { class: "text" }, info.text),
      info.status ? el("div", { class: "status" }, info.status) : null,
      tokens);

    if (me && me.merchant === loc) tile.classList.add("here");
    if (choosable.has(loc)) {
      tile.classList.add("choosable");
      if (app.filterLoc === loc) tile.classList.add("selected");
      tile.addEventListener("click", () => {
        const opts = choosable.get(loc);
        if (opts.length === 1) choose(opts[0].i);
        else {
          app.filterLoc = loc;
          render();
        }
      });
    }

    for (const b of st.barriers) {
      const other = b.a === loc ? b.b : b.b === loc ? b.a : 0;
      if (!other) continue;
      const d = cellOf[other] - cell;
      const side = d === 1 ? "Right" : d === -1 ? "Left" : d > 0 ? "Bottom" : "Top";
      tile.style["border" + side + "Color"] = PLAYER_COLORS[b.owner];
      tile.title += `\nBarrier (${st.players[b.owner].name}) towards the ${st.locations[other].name}`;
    }
    board.append(tile);
  });
}

function choose(i) {
  if (!app.prompt) return;
  send({ type: "choose", prompt: app.prompt.id, option: i });
  app.prompt = null;
  app.filterLoc = 0;
  render();
}

function renderPrompt(st) {
  const box = $("prompt");
  box.replaceChildren();
  box.classList.remove("mine");

  if (st.ended) {
    const names = st.winners.map((w) => st.players[w].name).join(" and ");
    box.append(el("div", { class: "banner" }, `Game over: ${names} won!`));
    if (app.fullLog)
      box.append(el("button", { class: "option", onclick: saveLog }, "Save game log"));
    return;
  }
  if (st.last_round)
    box.append(el("div", { class: "banner" }, "Last round: someone has 6 rubies."));

  const p = app.prompt;
  if (p && p.seat === app.you) {
    box.classList.add("mine");
    box.append(el("div", { class: "question" }, p.text));
    if (app.filterLoc) {
      box.append(el("div", { class: "filter-note" },
        `Options for the ${st.locations[app.filterLoc].name} `,
        el("button", { onclick: () => { app.filterLoc = 0; render(); } }, "show all")));
    }
    const list = el("div", { class: "options" });
    for (const o of p.options) {
      const b = el("button", { class: "k-" + o.kind, onclick: () => choose(o.i) }, o.label);
      if (app.filterLoc && o.loc !== app.filterLoc && o.loc2 !== app.filterLoc) b.classList.add("dim");
      list.append(b);
    }
    box.append(list);
    return;
  }
  const who = st.waiting_for >= 0 ? st.players[st.waiting_for].name : "…";
  box.append(el("div", { class: "waiting" }, `Waiting for ${who}: ${st.waiting_text}`));
}

function goodChip(name, text) {
  return el("span", { class: "good g-" + name, title: name }, el("i"), text);
}

/* The whole log as a text file: who played and how it ended, then every
 * event. */
function saveLog() {
  const st = app.state;
  const now = new Date();
  const day = now.toISOString().slice(0, 10);
  const lines = [`Constantinople game ${app.gameId}, saved ${now.toLocaleString()}`, ""];
  lines.push("Final standings:");
  st.players.forEach((p, i) => {
    const won = st.winners.includes(i) ? " (winner)" : "";
    lines.push(`  ${p.name}: ${p.rubies} rubies, ${p.coins} coins${won}`);
  });
  lines.push("");
  app.fullLog.forEach((line, i) => {
    if (line.startsWith("--") && i > 0) lines.push("");
    lines.push(line);
  });
  const blob = new Blob([lines.join("\n") + "\n"], { type: "text/plain" });
  const a = el("a", { href: URL.createObjectURL(blob), download: `constantinople-${app.gameId}-${day}.txt` });
  document.body.append(a);
  a.click();
  a.remove();
  setTimeout(() => URL.revokeObjectURL(a.href), 1000);
}

function renderPlayers(st) {
  const box = $("players");
  box.replaceChildren(el("h3", {}, `Players – round ${Math.floor(st.turn / st.players.length) + 1}`));
  st.players.forEach((p, i) => {
    const seat = app.seats[i] || {};
    const res = el("div", { class: "res" },
      el("span", {}, `${p.coins} coins`),
      goodChip("coffee", p.coffee),
      ...GOODS.map((g) => goodChip(g, `${p.goods[g]}/${p.capacity}`)),
      el("span", {}, `${p.assistants_held}/${p.assistants_total} assistants`),
      el("span", {}, `${p.caravan_cards} caravan`),
      el("span", {}, `${p.guild_cards} guild`),
      ...p.tiles.map((t) => el("span", { class: "badge" }, t + " tile")));
    const row = el("div", { class: "player" + (st.current === i && !st.ended ? " current" : "") },
      el("i", { class: "tok merchant", style: `background:${PLAYER_COLORS[i]};width:1.1rem;height:1.1rem` }),
      el("div", { class: "who" },
        (st.winners.includes(i) ? "👑 " : "") + p.name,
        i === app.you ? el("span", { class: "you" }, "you") : null,
        seat.connected === false ? el("span", { class: "off" }, "offline") : null),
      el("span", { class: "rubies", title: "rubies" }, `♦ ${p.rubies}`),
      res);
    box.append(row);
  });
}

function renderHand(st) {
  const box = $("hand");
  box.replaceChildren(el("h3", {}, "Your cards"));
  const hand = st.hand || { caravan: [], guild: [] };
  box.append(el("div", { class: "sub" }, "Caravansery"));
  box.append(hand.caravan.length ? el("ul", {}, ...hand.caravan.map((c) => el("li", {}, c))) : el("div", {}, "–"));
  box.append(el("div", { class: "sub" }, "Guild (play instead of moving)"));
  box.append(hand.guild.length ? el("ul", {}, ...hand.guild.map((c) => el("li", {}, c))) : el("div", {}, "–"));
  box.append(el("div", { class: "sub" },
    `Draw piles: ${st.caravan_deck} caravan, ${st.guild_deck} guild. ` +
    `Face-up discard: ${st.caravan_discard_top || "none"}`));
}

let lastLogSeq = -1;
function renderLog(st) {
  if (st.log_seq === lastLogSeq) return;
  lastLogSeq = st.log_seq;
  const log = $("log");
  log.replaceChildren(...st.log.map((line) =>
    el("li", { class: line.startsWith("--") ? "turn" : / wins with /.test(line) ? "win" : "" }, line)));
  log.scrollTop = log.scrollHeight;
}

/* -------------------------------------------------------------- start */

(function init() {
  const name = localStorage.getItem("cp:name") || "";
  for (const f of ["create-form", "join-form"]) $(f).elements.name.value = name;
  const game = location.hash.slice(1).toUpperCase();
  if (game) {
    $("join-form").elements.game.value = game;
    const token = localStorage.getItem("cp:" + game);
    if (token) {
      app.gameId = game;
      app.token = token;
      $("game-label").textContent = "Game " + game;
      connect();
      return;
    }
  }
  show("lobby");
})();
