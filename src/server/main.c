/* constantinopel-server: hosts games over HTTP + WebSocket.
 *
 * HTTP
 *   POST /api/games  {"server_secret", "game_secret", "players": 2-5,
 *                     "tile_placement": bool, "shared_assistant": bool}
 *                    -> 201 {"game": "<id>"}
 *   GET  /api/games  -> [{"id", "players", "joined", "started", "ended"}]
 *   GET  /           the browser client (embedded resources)
 *
 * WebSocket /ws, JSON text messages
 *   -> {"type":"join", "game", "secret", "name"}   take a free seat
 *      (add "planner": true to get a planning context, "plan", with every
 *      prompt; see engine/planner.h)
 *   -> {"type":"join", "game", "token"}            reconnect to your seat
 *   <- {"type":"joined", "game", "token"}
 *   <- {"type":"lobby", "game", "players", "seats":[{name, connected}]}
 *   <- {"type":"state", "game", "you", "seats", "state": {...}}
 *   <- {"type":"prompt", "id", "seat", "text", "can_undo", "options":[{i, kind,
 *                                                     label, value, loc?}]}
 *   -> {"type":"choose", "prompt": id, "option": i}
 *   -> {"type":"undo", "prompt": id}   take back your last choice this turn
 *      (when the prompt says "can_undo"); the earlier prompt comes again
 *   <- {"type":"error", "message"}
 *
 * Every game runs the rules engine in its own thread.  The engine blocks in
 * io_choose() until the main thread hands it an answer through a queue. */
#include "engine/game.h"
#include "engine/planner.h"

#include <json-glib/json-glib.h>
#include <libsoup/soup.h>
#include <stdlib.h>
#include <string.h>

#define IDLE_LOBBY_US ((gint64) 15 * 60 * G_USEC_PER_SEC)
#define IDLE_GAME_US ((gint64) 60 * 60 * G_USEC_PER_SEC)
#define IDLE_ENDED_US ((gint64) 10 * 60 * G_USEC_PER_SEC)

typedef struct {
  char *name;
  char *token;
  SoupWebsocketConnection *conn;
  gboolean planner; /* wants planning contexts with its prompts */
} Seat;

typedef struct {
  int prompt_id;
  int option;
  gboolean abort;
} Reply;

typedef struct {
  gatomicrefcount ref;
  char *id;
  char *secret;
  int nplayers;
  GameOptions opts;

  /* Main thread only. */
  Seat seats[GAME_MAX_PLAYERS];
  int njoined;
  gboolean started;
  gint64 last_seen; /* last time anyone was connected */
  GThread *thread;
  Game *game;
  GAsyncQueue *replies;

  /* Written by the game thread, read by the main thread. */
  GMutex lock;
  char *state[GAME_MAX_PLAYERS];
  char *prompt;
  int prompt_seat;
  int prompt_id;
  int answered_id;
  gboolean prompt_can_undo;
  gboolean ended;
  gboolean wants_plan[GAME_MAX_PLAYERS];
} ServerGame;

static GHashTable *games;
static char *server_secret;

/* ------------------------------------------------------------------ */

static ServerGame *
sg_ref(ServerGame *sg)
{
  g_atomic_ref_count_inc(&sg->ref);
  return sg;
}

static void
sg_unref(gpointer data)
{
  ServerGame *sg = data;
  if (!g_atomic_ref_count_dec(&sg->ref))
    return;
  for (int i = 0; i < GAME_MAX_PLAYERS; i++) {
    g_free(sg->seats[i].name);
    g_free(sg->seats[i].token);
    g_clear_object(&sg->seats[i].conn);
    g_free(sg->state[i]);
  }
  g_free(sg->prompt);
  game_free(sg->game);
  if (sg->replies)
    g_async_queue_unref(sg->replies);
  g_mutex_clear(&sg->lock);
  g_free(sg->id);
  g_free(sg->secret);
  g_free(sg);
}

static gboolean
secret_equal(const char *a, const char *b)
{
  if (!a || !b)
    return FALSE;
  /* Compare digests so the time taken does not depend on the contents. */
  guint8 da[32], db[32];
  gsize la = sizeof da, lb = sizeof db;
  GChecksum *c = g_checksum_new(G_CHECKSUM_SHA256);
  g_checksum_update(c, (const guchar *) a, -1);
  g_checksum_get_digest(c, da, &la);
  g_checksum_reset(c);
  g_checksum_update(c, (const guchar *) b, -1);
  g_checksum_get_digest(c, db, &lb);
  g_checksum_free(c);
  guint8 diff = 0;
  for (gsize i = 0; i < sizeof da; i++)
    diff |= da[i] ^ db[i];
  return diff == 0;
}

static char *
new_game_id(void)
{
  static const char alphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
  for (;;) {
    char id[7];
    for (int i = 0; i < 6; i++)
      id[i] = alphabet[g_random_int_range(0, sizeof alphabet - 1)];
    id[6] = '\0';
    if (!g_hash_table_contains(games, id))
      return g_strdup(id);
  }
}

static char *
node_to_string(JsonNode *node)
{
  char *s = json_to_string(node, FALSE);
  json_node_unref(node);
  return s;
}

static void
send_json(SoupWebsocketConnection *conn, const char *s)
{
  if (conn &&
      soup_websocket_connection_get_state(conn) == SOUP_WEBSOCKET_STATE_OPEN)
    soup_websocket_connection_send_text(conn, s);
}

static void
send_error(SoupWebsocketConnection *conn, const char *message)
{
  JsonBuilder *b = json_builder_new();
  json_builder_begin_object(b);
  json_builder_set_member_name(b, "type");
  json_builder_add_string_value(b, "error");
  json_builder_set_member_name(b, "message");
  json_builder_add_string_value(b, message);
  json_builder_end_object(b);
  char *s = node_to_string(json_builder_get_root(b));
  g_object_unref(b);
  send_json(conn, s);
  g_free(s);
}

static void
add_seats(JsonBuilder *b, ServerGame *sg)
{
  json_builder_set_member_name(b, "seats");
  json_builder_begin_array(b);
  for (int i = 0; i < sg->njoined; i++) {
    json_builder_begin_object(b);
    json_builder_set_member_name(b, "name");
    json_builder_add_string_value(b, sg->seats[i].name);
    json_builder_set_member_name(b, "connected");
    json_builder_add_boolean_value(b, sg->seats[i].conn != NULL);
    json_builder_end_object(b);
  }
  json_builder_end_array(b);
}

/* Sends every connected player what they should see right now. */
static void
broadcast(ServerGame *sg)
{
  if (!sg->started) {
    JsonBuilder *b = json_builder_new();
    json_builder_begin_object(b);
    json_builder_set_member_name(b, "type");
    json_builder_add_string_value(b, "lobby");
    json_builder_set_member_name(b, "game");
    json_builder_add_string_value(b, sg->id);
    json_builder_set_member_name(b, "players");
    json_builder_add_int_value(b, sg->nplayers);
    add_seats(b, sg);
    json_builder_end_object(b);
    char *s = node_to_string(json_builder_get_root(b));
    g_object_unref(b);
    for (int i = 0; i < sg->njoined; i++)
      send_json(sg->seats[i].conn, s);
    g_free(s);
    return;
  }

  g_mutex_lock(&sg->lock);
  for (int i = 0; i < sg->njoined; i++) {
    if (!sg->seats[i].conn || !sg->state[i])
      continue;
    JsonBuilder *b = json_builder_new();
    json_builder_begin_object(b);
    json_builder_set_member_name(b, "type");
    json_builder_add_string_value(b, "state");
    json_builder_set_member_name(b, "game");
    json_builder_add_string_value(b, sg->id);
    json_builder_set_member_name(b, "you");
    json_builder_add_int_value(b, i);
    add_seats(b, sg);
    json_builder_set_member_name(b, "state");
    json_builder_add_value(b, json_from_string(sg->state[i], NULL));
    json_builder_end_object(b);
    char *s = node_to_string(json_builder_get_root(b));
    g_object_unref(b);
    send_json(sg->seats[i].conn, s);
    g_free(s);
    if (sg->prompt && sg->prompt_seat == i && sg->answered_id != sg->prompt_id)
      send_json(sg->seats[i].conn, sg->prompt);
  }
  g_mutex_unlock(&sg->lock);
}

static gboolean
broadcast_idle(gpointer data)
{
  broadcast(data);
  return G_SOURCE_REMOVE;
}

/* ------------------------------------------------------------------ */
/* The game thread                                                      */

static void
snapshot(ServerGame *sg, Game *game, gboolean with_prompt)
{
  char *states[GAME_MAX_PLAYERS] = { 0 };
  for (int i = 0; i < sg->nplayers; i++)
    states[i] = game_state_json(game, i);
  char *prompt = with_prompt ? game_prompt_json(game) : NULL;
  if (prompt) {
    int seat = game_prompt_seat(game);
    g_mutex_lock(&sg->lock);
    gboolean plan = seat >= 0 && sg->wants_plan[seat];
    g_mutex_unlock(&sg->lock);
    char *ctx = plan ? game_planning_json(game) : NULL;
    if (ctx) {
      /* Add "plan": {...} to the prompt object. */
      gsize len = strlen(prompt);
      g_assert(len > 1 && prompt[len - 1] == '}');
      prompt[len - 1] = '\0';
      char *with = g_strconcat(prompt, ",\"plan\":", ctx, "}", NULL);
      g_free(prompt);
      g_free(ctx);
      prompt = with;
    }
  }

  g_mutex_lock(&sg->lock);
  for (int i = 0; i < sg->nplayers; i++) {
    g_free(sg->state[i]);
    sg->state[i] = states[i];
  }
  g_free(sg->prompt);
  sg->prompt = prompt;
  sg->prompt_seat = with_prompt ? game_prompt_seat(game) : -1;
  sg->prompt_id = with_prompt ? game_prompt_id(game) : -1;
  sg->prompt_can_undo = with_prompt && game_can_undo(game);
  sg->ended = game_is_over(game);
  g_mutex_unlock(&sg->lock);

  g_idle_add_full(G_PRIORITY_DEFAULT, broadcast_idle, sg_ref(sg), sg_unref);
}

static int
io_choose(Game *game, int seat, gpointer data)
{
  ServerGame *sg = data;
  int id = game_prompt_id(game), n = game_prompt_n(game);
  snapshot(sg, game, TRUE);
  for (;;) {
    Reply *r = g_async_queue_pop(sg->replies);
    if (r->abort) {
      g_free(r);
      g_thread_exit(NULL);
    }
    int option = r->option;
    gboolean ok = r->prompt_id == id &&
                  ((option >= 0 && option < n) ||
                   (option == GAME_CHOICE_UNDO && game_can_undo(game)));
    g_free(r);
    if (ok)
      return option;
  }
}

static void
io_finished(Game *game, gpointer data)
{
  snapshot(data, game, FALSE);
}

static const GameIO server_io = { .choose = io_choose, .finished = io_finished };

static gpointer
game_thread(gpointer data)
{
  ServerGame *sg = data;
  game_run(sg->game);
  return NULL;
}

static void
start_game(ServerGame *sg)
{
  /* Random seating: the seat decides the starting coins. */
  for (int i = sg->nplayers - 1; i > 0; i--) {
    int j = g_random_int_range(0, i + 1);
    Seat t = sg->seats[i];
    sg->seats[i] = sg->seats[j];
    sg->seats[j] = t;
  }
  const char *names[GAME_MAX_PLAYERS];
  for (int i = 0; i < sg->nplayers; i++)
    names[i] = sg->seats[i].name;
  for (int i = 0; i < sg->nplayers; i++)
    sg->wants_plan[i] = sg->seats[i].planner;
  sg->replies = g_async_queue_new_full(g_free);
  sg->game = game_new(sg->nplayers, names, &sg->opts, g_random_int(),
                      &server_io, sg);
  sg->started = TRUE;
  char *tname = g_strdup_printf("game-%s", sg->id);
  sg->thread = g_thread_new(tname, game_thread, sg);
  g_free(tname);
  g_message("game %s started", sg->id);
}

static void
stop_game(ServerGame *sg)
{
  if (sg->thread) {
    Reply *r = g_new0(Reply, 1);
    r->abort = TRUE;
    g_async_queue_push(sg->replies, r);
    g_thread_join(sg->thread);
    sg->thread = NULL;
  }
  for (int i = 0; i < sg->njoined; i++)
    if (sg->seats[i].conn)
      soup_websocket_connection_close(sg->seats[i].conn,
                                      SOUP_WEBSOCKET_CLOSE_GOING_AWAY, NULL);
}

/* ------------------------------------------------------------------ */
/* WebSocket                                                            */

static int
seat_of(ServerGame *sg, SoupWebsocketConnection *conn)
{
  for (int i = 0; i < sg->njoined; i++)
    if (sg->seats[i].conn == conn)
      return i;
  return -1;
}

static void
attach(ServerGame *sg, int seat, SoupWebsocketConnection *conn)
{
  Seat *s = &sg->seats[seat];
  if (s->conn && s->conn != conn) {
    SoupWebsocketConnection *old = s->conn;
    s->conn = NULL;
    g_object_set_data(G_OBJECT(old), "game", NULL);
    soup_websocket_connection_close(old, SOUP_WEBSOCKET_CLOSE_NORMAL,
                                    "connected elsewhere");
    g_object_unref(old);
  }
  s->conn = g_object_ref(conn);
  g_object_set_data_full(G_OBJECT(conn), "game", sg_ref(sg), sg_unref);
  sg->last_seen = g_get_monotonic_time();

  JsonBuilder *b = json_builder_new();
  json_builder_begin_object(b);
  json_builder_set_member_name(b, "type");
  json_builder_add_string_value(b, "joined");
  json_builder_set_member_name(b, "game");
  json_builder_add_string_value(b, sg->id);
  json_builder_set_member_name(b, "token");
  json_builder_add_string_value(b, s->token);
  json_builder_end_object(b);
  char *msg = node_to_string(json_builder_get_root(b));
  g_object_unref(b);
  send_json(conn, msg);
  g_free(msg);
}

static void
handle_join(SoupWebsocketConnection *conn, JsonObject *o)
{
  const char *id = json_object_get_string_member_with_default(o, "game", "");
  char *upper = g_ascii_strup(id, -1);
  ServerGame *sg = g_hash_table_lookup(games, upper);
  g_free(upper);
  if (!sg) {
    send_error(conn, "No such game.");
    return;
  }
  if (g_object_get_data(G_OBJECT(conn), "game")) {
    send_error(conn, "This connection has already joined a game.");
    return;
  }

  const char *token = json_object_get_string_member_with_default(o, "token", NULL);
  if (token) {
    for (int i = 0; i < sg->njoined; i++) {
      if (secret_equal(token, sg->seats[i].token)) {
        sg->seats[i].planner =
          json_object_get_boolean_member_with_default(o, "planner", FALSE);
        g_mutex_lock(&sg->lock);
        sg->wants_plan[i] = sg->seats[i].planner;
        g_mutex_unlock(&sg->lock);
        attach(sg, i, conn);
        broadcast(sg);
        return;
      }
    }
    if (!json_object_has_member(o, "secret")) {
      send_error(conn, "Unknown player token.");
      return;
    }
  }

  const char *secret = json_object_get_string_member_with_default(o, "secret", "");
  if (!secret_equal(secret, sg->secret)) {
    send_error(conn, "Wrong game secret.");
    return;
  }
  if (sg->started || sg->njoined >= sg->nplayers) {
    send_error(conn, "The game is full.");
    return;
  }
  const char *name = json_object_get_string_member_with_default(o, "name", "");
  char *clean = g_utf8_make_valid(name, -1);
  g_strstrip(clean);
  if (g_utf8_strlen(clean, -1) > 24)
    *g_utf8_offset_to_pointer(clean, 24) = '\0';
  if (!*clean) {
    g_free(clean);
    clean = g_strdup_printf("Player %d", sg->njoined + 1);
  }
  Seat *s = &sg->seats[sg->njoined++];
  s->name = clean;
  s->token = g_uuid_string_random();
  s->planner = json_object_get_boolean_member_with_default(o, "planner", FALSE);
  attach(sg, sg->njoined - 1, conn);
  g_message("game %s: %s joined (%d/%d)", sg->id, s->name, sg->njoined,
            sg->nplayers);
  if (sg->njoined == sg->nplayers)
    start_game(sg); /* the first prompt broadcasts the state */
  else
    broadcast(sg);
}

static void
handle_choose(SoupWebsocketConnection *conn, JsonObject *o)
{
  ServerGame *sg = g_object_get_data(G_OBJECT(conn), "game");
  int seat = sg ? seat_of(sg, conn) : -1;
  if (seat < 0 || !sg->started) {
    send_error(conn, "You are not playing a running game.");
    return;
  }
  int id = json_object_get_int_member_with_default(o, "prompt", -1);
  gboolean undo = strcmp(json_object_get_string_member_with_default(o, "type", ""), "undo") == 0;
  int option = undo ? GAME_CHOICE_UNDO
                    : json_object_get_int_member_with_default(o, "option", -1);
  if (!undo && option < 0)
    option = -1; /* never mistaken for an undo */
  g_mutex_lock(&sg->lock);
  gboolean ok = sg->prompt && sg->prompt_seat == seat && sg->prompt_id == id &&
                sg->answered_id != id && (!undo || sg->prompt_can_undo);
  if (ok)
    sg->answered_id = id;
  g_mutex_unlock(&sg->lock);
  if (!ok) {
    send_error(conn, "That decision is not yours to make right now.");
    return;
  }
  Reply *r = g_new0(Reply, 1);
  r->prompt_id = id;
  r->option = option;
  g_async_queue_push(sg->replies, r);
}

static void
on_message(SoupWebsocketConnection *conn, gint type, GBytes *message,
           gpointer data)
{
  if (type != SOUP_WEBSOCKET_DATA_TEXT)
    return;
  gsize len;
  const char *text = g_bytes_get_data(message, &len);
  JsonParser *parser = json_parser_new();
  if (!json_parser_load_from_data(parser, text, len, NULL) ||
      !JSON_NODE_HOLDS_OBJECT(json_parser_get_root(parser))) {
    send_error(conn, "Messages must be JSON objects.");
    g_object_unref(parser);
    return;
  }
  JsonObject *o = json_node_get_object(json_parser_get_root(parser));
  const char *t = json_object_get_string_member_with_default(o, "type", "");
  if (strcmp(t, "join") == 0)
    handle_join(conn, o);
  else if (strcmp(t, "choose") == 0 || strcmp(t, "undo") == 0)
    handle_choose(conn, o);
  else
    send_error(conn, "Unknown message type.");
  g_object_unref(parser);
}

static void
on_closed(SoupWebsocketConnection *conn, gpointer data)
{
  ServerGame *sg = g_object_get_data(G_OBJECT(conn), "game");
  if (sg) {
    int seat = seat_of(sg, conn);
    if (seat >= 0) {
      sg->last_seen = g_get_monotonic_time();
      if (!sg->started) {
        /* Leaving the lobby frees the seat. */
        g_message("game %s: %s left the lobby", sg->id, sg->seats[seat].name);
        g_free(sg->seats[seat].name);
        g_free(sg->seats[seat].token);
        g_object_unref(sg->seats[seat].conn);
        memmove(&sg->seats[seat], &sg->seats[seat + 1],
                sizeof(Seat) * (sg->njoined - seat - 1));
        sg->njoined--;
        memset(&sg->seats[sg->njoined], 0, sizeof(Seat));
      } else {
        g_clear_object(&sg->seats[seat].conn);
      }
      broadcast(sg);
    }
    g_object_set_data(G_OBJECT(conn), "game", NULL);
  }
  g_object_unref(conn);
}

static void
websocket_cb(SoupServer *server, SoupServerMessage *msg, const char *path,
             SoupWebsocketConnection *conn, gpointer data)
{
  g_object_ref(conn);
  soup_websocket_connection_set_keepalive_interval(conn, 30);
  g_signal_connect(conn, "message", G_CALLBACK(on_message), NULL);
  g_signal_connect(conn, "closed", G_CALLBACK(on_closed), NULL);
}

/* ------------------------------------------------------------------ */
/* HTTP                                                                 */

static void
respond_json(SoupServerMessage *msg, guint status, JsonNode *node)
{
  char *s = node_to_string(node);
  soup_server_message_set_status(msg, status, NULL);
  soup_server_message_set_response(msg, "application/json", SOUP_MEMORY_TAKE,
                                   s, strlen(s));
}

static void
respond_error(SoupServerMessage *msg, guint status, const char *message)
{
  JsonBuilder *b = json_builder_new();
  json_builder_begin_object(b);
  json_builder_set_member_name(b, "error");
  json_builder_add_string_value(b, message);
  json_builder_end_object(b);
  respond_json(msg, status, json_builder_get_root(b));
  g_object_unref(b);
}

static void
create_game(SoupServerMessage *msg)
{
  SoupMessageBody *body = soup_server_message_get_request_body(msg);
  GBytes *bytes = soup_message_body_flatten(body);
  gsize len;
  const char *data = g_bytes_get_data(bytes, &len);
  JsonParser *parser = json_parser_new();
  gboolean parsed = json_parser_load_from_data(parser, data, len, NULL) &&
                    JSON_NODE_HOLDS_OBJECT(json_parser_get_root(parser));
  g_bytes_unref(bytes);
  if (!parsed) {
    respond_error(msg, 400, "Expected a JSON object.");
    g_object_unref(parser);
    return;
  }
  JsonObject *o = json_node_get_object(json_parser_get_root(parser));
  const char *ss = json_object_get_string_member_with_default(o, "server_secret", "");
  const char *gs = json_object_get_string_member_with_default(o, "game_secret", "");
  int n = json_object_get_int_member_with_default(o, "players", 0);
  if (!secret_equal(ss, server_secret)) {
    respond_error(msg, 403, "Wrong server secret.");
  } else if (!*gs) {
    respond_error(msg, 400, "A game secret is required.");
  } else if (n < GAME_MIN_PLAYERS || n > GAME_MAX_PLAYERS) {
    respond_error(msg, 400, "A game has 2-5 players.");
  } else {
    ServerGame *sg = g_new0(ServerGame, 1);
    g_atomic_ref_count_init(&sg->ref);
    g_mutex_init(&sg->lock);
    sg->id = new_game_id();
    sg->secret = g_strdup(gs);
    sg->nplayers = n;
    sg->opts.tile_placement =
      json_object_get_boolean_member_with_default(o, "tile_placement", FALSE);
    sg->opts.shared_assistant =
      json_object_get_boolean_member_with_default(o, "shared_assistant", FALSE);
    sg->prompt_seat = -1;
    sg->prompt_id = sg->answered_id = -1;
    sg->last_seen = g_get_monotonic_time();
    g_hash_table_insert(games, sg->id, sg);
    g_message("game %s created for %d players", sg->id, n);

    JsonBuilder *b = json_builder_new();
    json_builder_begin_object(b);
    json_builder_set_member_name(b, "game");
    json_builder_add_string_value(b, sg->id);
    json_builder_end_object(b);
    respond_json(msg, 201, json_builder_get_root(b));
    g_object_unref(b);
  }
  g_object_unref(parser);
}

static void
list_games(SoupServerMessage *msg)
{
  JsonBuilder *b = json_builder_new();
  json_builder_begin_array(b);
  GHashTableIter it;
  gpointer key, value;
  g_hash_table_iter_init(&it, games);
  while (g_hash_table_iter_next(&it, &key, &value)) {
    ServerGame *sg = value;
    g_mutex_lock(&sg->lock);
    gboolean ended = sg->ended;
    g_mutex_unlock(&sg->lock);
    json_builder_begin_object(b);
    json_builder_set_member_name(b, "id");
    json_builder_add_string_value(b, sg->id);
    json_builder_set_member_name(b, "players");
    json_builder_add_int_value(b, sg->nplayers);
    json_builder_set_member_name(b, "joined");
    json_builder_add_int_value(b, sg->njoined);
    json_builder_set_member_name(b, "started");
    json_builder_add_boolean_value(b, sg->started);
    json_builder_set_member_name(b, "ended");
    json_builder_add_boolean_value(b, ended);
    json_builder_end_object(b);
  }
  json_builder_end_array(b);
  respond_json(msg, 200, json_builder_get_root(b));
  g_object_unref(b);
}

static void
api_cb(SoupServer *server, SoupServerMessage *msg, const char *path,
       GHashTable *query, gpointer data)
{
  const char *method = soup_server_message_get_method(msg);
  if (strcmp(path, "/api/games") != 0)
    respond_error(msg, 404, "Not found.");
  else if (strcmp(method, "POST") == 0)
    create_game(msg);
  else if (strcmp(method, "GET") == 0)
    list_games(msg);
  else
    respond_error(msg, 405, "Method not allowed.");
}

static void
static_cb(SoupServer *server, SoupServerMessage *msg, const char *path,
          GHashTable *query, gpointer data)
{
  static const struct {
    const char *path, *resource, *type;
  } files[] = {
    { "/", "index.html", "text/html; charset=utf-8" },
    { "/index.html", "index.html", "text/html; charset=utf-8" },
    { "/app.js", "app.js", "text/javascript; charset=utf-8" },
    { "/style.css", "style.css", "text/css; charset=utf-8" },
  };
  const char *method = soup_server_message_get_method(msg);
  if (strcmp(method, "GET") != 0 && strcmp(method, "HEAD") != 0) {
    soup_server_message_set_status(msg, 405, NULL);
    return;
  }
  for (gsize i = 0; i < G_N_ELEMENTS(files); i++) {
    if (strcmp(path, files[i].path) != 0)
      continue;
    char *rpath = g_strconcat("/constantinopel/web/", files[i].resource, NULL);
    GBytes *bytes = g_resources_lookup_data(rpath, 0, NULL);
    g_free(rpath);
    if (!bytes)
      break;
    gsize len;
    const char *d = g_bytes_get_data(bytes, &len);
    soup_server_message_set_status(msg, 200, NULL);
    soup_server_message_set_response(msg, files[i].type, SOUP_MEMORY_COPY, d, len);
    soup_message_headers_replace(soup_server_message_get_response_headers(msg),
                                 "Cache-Control", "no-cache");
    g_bytes_unref(bytes);
    return;
  }
  soup_server_message_set_status(msg, 404, NULL);
  soup_server_message_set_response(msg, "text/plain", SOUP_MEMORY_STATIC,
                                   "Not found\n", 10);
}

/* ------------------------------------------------------------------ */

static gboolean
reap(gpointer data)
{
  gint64 now = g_get_monotonic_time();
  GHashTableIter it;
  gpointer key, value;
  g_hash_table_iter_init(&it, games);
  while (g_hash_table_iter_next(&it, &key, &value)) {
    ServerGame *sg = value;
    gboolean anyone = FALSE;
    for (int i = 0; i < sg->njoined; i++)
      if (sg->seats[i].conn)
        anyone = TRUE;
    if (anyone) {
      sg->last_seen = now;
      continue;
    }
    g_mutex_lock(&sg->lock);
    gboolean ended = sg->ended;
    g_mutex_unlock(&sg->lock);
    gint64 limit = !sg->started ? IDLE_LOBBY_US
                   : ended      ? IDLE_ENDED_US
                                : IDLE_GAME_US;
    if (now - sg->last_seen < limit)
      continue;
    g_message("game %s removed (idle)", sg->id);
    stop_game(sg);
    g_hash_table_iter_remove(&it);
  }
  return G_SOURCE_CONTINUE;
}

int
main(int argc, char **argv)
{
  int port = 8080;
  gboolean local = FALSE;
  char *secret = NULL;
  GOptionEntry entries[] = {
    { "port", 'p', 0, G_OPTION_ARG_INT, &port, "Port to listen on (8080)", "PORT" },
    { "local", 'l', 0, G_OPTION_ARG_NONE, &local, "Listen on loopback only", NULL },
    { "secret", 's', 0, G_OPTION_ARG_STRING, &secret,
      "Secret needed to create games (or $CONSTANTINOPEL_SECRET)", "SECRET" },
    { NULL },
  };
  GOptionContext *ctx = g_option_context_new("- Constantinopel game server");
  g_option_context_add_main_entries(ctx, entries, NULL);
  GError *err = NULL;
  if (!g_option_context_parse(ctx, &argc, &argv, &err)) {
    g_printerr("%s\n", err->message);
    return 1;
  }
  g_option_context_free(ctx);

  if (!secret && g_getenv("CONSTANTINOPEL_SECRET"))
    secret = g_strdup(g_getenv("CONSTANTINOPEL_SECRET"));
  if (!secret || !*secret) {
    g_free(secret);
    secret = g_uuid_string_random();
    g_print("No server secret given; using %s\n", secret);
  }
  server_secret = secret;

  games = g_hash_table_new_full(g_str_hash, g_str_equal, NULL, sg_unref);

  SoupServer *server = soup_server_new("server-header", "constantinopel", NULL);
  soup_server_add_handler(server, "/api", api_cb, NULL, NULL);
  soup_server_add_websocket_handler(server, "/ws", NULL, NULL, websocket_cb,
                                    NULL, NULL);
  soup_server_add_handler(server, NULL, static_cb, NULL, NULL);

  gboolean ok = local
                  ? soup_server_listen_local(server, port, 0, &err)
                  : soup_server_listen_all(server, port, 0, &err);
  if (!ok) {
    g_printerr("Cannot listen on port %d: %s\n", port, err->message);
    return 1;
  }
  g_print("Listening on http://%s:%d/\n", local ? "localhost" : "0.0.0.0", port);

  g_timeout_add_seconds(60, reap, NULL);
  GMainLoop *loop = g_main_loop_new(NULL, FALSE);
  g_main_loop_run(loop);
  return 0;
}
