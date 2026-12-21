/* constantinople-bot: plays one or more seats of a game over the network. */
#include "bot/strategy.h"
#include "engine/planner.h"

#include <json-glib/json-glib.h>
#include <libsoup/soup.h>
#include <string.h>

typedef struct {
  char *name;
  SoupWebsocketConnection *conn;
  GRand *rng;
  gboolean done;
  guint pending; /* timeout source for a delayed answer */
  Planner *planner;
} Bot;

static char *opt_url = "http://localhost:8080";
static char *opt_game = NULL;
static char *opt_secret = NULL;
static char *opt_server_secret = NULL;
static char *opt_name = "Bot";
static int opt_count = 1;
static int opt_create = 0;
static int opt_delay = 300;
static gboolean opt_tiles = FALSE, opt_fountain = FALSE, opt_apart = FALSE, opt_shared = FALSE;
static int opt_depth = 2, opt_beam = 8, opt_budget = 20000;
static char *opt_weights = NULL;
static Weights weights;

static GMainLoop *loop;
static SoupSession *session;
static Bot *bots;
static int exit_code;

static void
maybe_quit(void)
{
  for (int i = 0; i < opt_count; i++)
    if (!bots[i].done)
      return;
  g_main_loop_quit(loop);
}

static void
finish_bot(Bot *bot)
{
  if (bot->done)
    return;
  bot->done = TRUE;
  if (bot->pending)
    g_source_remove(bot->pending);
  bot->pending = 0;
  if (bot->conn &&
      soup_websocket_connection_get_state(bot->conn) == SOUP_WEBSOCKET_STATE_OPEN)
    soup_websocket_connection_close(bot->conn, SOUP_WEBSOCKET_CLOSE_NORMAL, NULL);
  maybe_quit();
}

typedef struct {
  Bot *bot;
  char *message;
} Answer;

static gboolean
send_answer(gpointer data)
{
  Answer *a = data;
  a->bot->pending = 0;
  if (a->bot->conn)
    soup_websocket_connection_send_text(a->bot->conn, a->message);
  return G_SOURCE_REMOVE;
}

static void
free_answer(gpointer data)
{
  Answer *a = data;
  g_free(a->message);
  g_free(a);
}

static void
answer_prompt(Bot *bot, JsonObject *prompt)
{
  JsonArray *opts = json_object_get_array_member(prompt, "options");
  int n = json_array_get_length(opts);
  if (n == 0)
    return;
  const char **kinds = g_new(const char *, n);
  int *values = g_new(int, n);
  for (int i = 0; i < n; i++) {
    JsonObject *o = json_array_get_object_element(opts, i);
    kinds[i] = json_object_get_string_member_with_default(o, "kind", "");
    values[i] = json_object_get_int_member_with_default(o, "value", 0);
  }
  int choice = -1;
  JsonNode *plan = json_object_get_member(prompt, "plan");
  if (bot->planner && plan && JSON_NODE_HOLDS_OBJECT(plan)) {
    char *text = json_to_string(plan, FALSE);
    GError *err = NULL;
    Game *ctx = game_planning_from_json(text, &err);
    g_free(text);
    if (ctx) {
      choice = planner_decide(bot->planner, ctx, n);
      game_free(ctx);
    } else {
      g_printerr("%s: %s\n", bot->name, err->message);
      g_error_free(err);
    }
  }
  if (choice < 0)
    choice = bot_choose(bot->rng, n, kinds, values);
  JsonObject *chosen = json_array_get_object_element(opts, choice);
  g_print("%s: %s -> %s\n", bot->name,
          json_object_get_string_member_with_default(prompt, "text", ""),
          json_object_get_string_member_with_default(chosen, "label", ""));
  g_free(kinds);
  g_free(values);

  Answer *a = g_new0(Answer, 1);
  a->bot = bot;
  a->message = g_strdup_printf("{\"type\":\"choose\",\"prompt\":%" G_GINT64_FORMAT
                               ",\"option\":%d}",
                               json_object_get_int_member(prompt, "id"), choice);
  if (bot->pending)
    g_source_remove(bot->pending);
  bot->pending = g_timeout_add_full(G_PRIORITY_DEFAULT, MAX(opt_delay, 0),
                                    send_answer, a, free_answer);
}

static void
on_message(SoupWebsocketConnection *conn, gint type, GBytes *message,
           gpointer data)
{
  Bot *bot = data;
  gsize len;
  const char *text = g_bytes_get_data(message, &len);
  JsonParser *parser = json_parser_new();
  if (!json_parser_load_from_data(parser, text, len, NULL) ||
      !JSON_NODE_HOLDS_OBJECT(json_parser_get_root(parser))) {
    g_object_unref(parser);
    return;
  }
  JsonObject *o = json_node_get_object(json_parser_get_root(parser));
  const char *t = json_object_get_string_member_with_default(o, "type", "");
  if (strcmp(t, "prompt") == 0) {
    answer_prompt(bot, o);
  } else if (strcmp(t, "error") == 0) {
    g_printerr("%s: server says: %s\n", bot->name,
               json_object_get_string_member_with_default(o, "message", ""));
  } else if (strcmp(t, "state") == 0) {
    JsonObject *st = json_object_get_object_member(o, "state");
    if (json_object_get_boolean_member_with_default(st, "ended", FALSE)) {
      JsonArray *log = json_object_get_array_member(st, "log");
      guint nlog = json_array_get_length(log);
      if (bot == &bots[0] && nlog > 0)
        g_print("%s\n", json_array_get_string_element(log, nlog - 1));
      finish_bot(bot);
    }
  } else if (strcmp(t, "joined") == 0) {
    g_print("%s joined game %s\n", bot->name,
            json_object_get_string_member_with_default(o, "game", ""));
  }
  g_object_unref(parser);
}

static void
on_closed(SoupWebsocketConnection *conn, gpointer data)
{
  Bot *bot = data;
  if (!bot->done) {
    g_printerr("%s: connection closed\n", bot->name);
    exit_code = 1;
  }
  finish_bot(bot);
}

static char *
ws_url(void)
{
  const char *rest = opt_url;
  const char *scheme = "ws";
  if (g_str_has_prefix(rest, "https://")) {
    scheme = "wss";
    rest += 8;
  } else if (g_str_has_prefix(rest, "http://")) {
    rest += 7;
  }
  char *base = g_strdup(rest);
  gsize l = strlen(base);
  if (l && base[l - 1] == '/')
    base[l - 1] = '\0';
  char *url = g_strdup_printf("%s://%s/ws", scheme, base);
  g_free(base);
  return url;
}

static void
connected(GObject *source, GAsyncResult *res, gpointer data)
{
  Bot *bot = data;
  GError *err = NULL;
  bot->conn = soup_session_websocket_connect_finish(SOUP_SESSION(source), res, &err);
  if (!bot->conn) {
    g_printerr("%s: cannot connect: %s\n", bot->name, err->message);
    g_error_free(err);
    exit_code = 1;
    finish_bot(bot);
    return;
  }
  soup_websocket_connection_set_keepalive_interval(bot->conn, 30);
  g_signal_connect(bot->conn, "message", G_CALLBACK(on_message), bot);
  g_signal_connect(bot->conn, "closed", G_CALLBACK(on_closed), bot);

  JsonBuilder *b = json_builder_new();
  json_builder_begin_object(b);
  json_builder_set_member_name(b, "type");
  json_builder_add_string_value(b, "join");
  json_builder_set_member_name(b, "game");
  json_builder_add_string_value(b, opt_game);
  json_builder_set_member_name(b, "secret");
  json_builder_add_string_value(b, opt_secret);
  json_builder_set_member_name(b, "name");
  json_builder_add_string_value(b, bot->name);
  json_builder_set_member_name(b, "planner");
  json_builder_add_boolean_value(b, bot->planner != NULL);
  json_builder_end_object(b);
  JsonNode *root = json_builder_get_root(b);
  char *s = json_to_string(root, FALSE);
  soup_websocket_connection_send_text(bot->conn, s);
  g_free(s);
  json_node_unref(root);
  g_object_unref(b);
}

static void
start_bots(void)
{
  char *url = ws_url();
  for (int i = 0; i < opt_count; i++) {
    Bot *bot = &bots[i];
    bot->name = opt_count == 1 ? g_strdup(opt_name)
                               : g_strdup_printf("%s %d", opt_name, i + 1);
    bot->rng = g_rand_new();
    if (opt_depth > 0) {
      PlannerConfig cfg = { opt_depth, opt_beam, opt_budget };
      bot->planner = planner_new(&weights, &cfg, g_random_int());
    }
    SoupMessage *msg = soup_message_new("GET", url);
    if (!msg) {
      g_printerr("Bad server URL: %s\n", opt_url);
      exit(1);
    }
    soup_session_websocket_connect_async(session, msg, NULL, NULL,
                                         G_PRIORITY_DEFAULT, NULL, connected,
                                         bot);
    g_object_unref(msg);
  }
  g_free(url);
}

static void
created(GObject *source, GAsyncResult *res, gpointer data)
{
  SoupMessage *msg = data;
  GError *err = NULL;
  GBytes *body = soup_session_send_and_read_finish(SOUP_SESSION(source), res, &err);
  if (!body) {
    g_printerr("Cannot create a game: %s\n", err->message);
    exit(1);
  }
  gsize len;
  const char *text = g_bytes_get_data(body, &len);
  JsonParser *parser = json_parser_new();
  if (!json_parser_load_from_data(parser, text, len, NULL) ||
      !JSON_NODE_HOLDS_OBJECT(json_parser_get_root(parser))) {
    g_printerr("Cannot create a game: unexpected reply\n");
    exit(1);
  }
  JsonObject *o = json_node_get_object(json_parser_get_root(parser));
  if (soup_message_get_status(msg) != 201) {
    g_printerr("Cannot create a game: %s\n",
               json_object_get_string_member_with_default(o, "error", "?"));
    exit(1);
  }
  opt_game = g_strdup(json_object_get_string_member(o, "game"));
  g_print("Created game %s (secret: %s)\n", opt_game, opt_secret);
  g_object_unref(parser);
  g_bytes_unref(body);
  g_object_unref(msg);
  start_bots();
}

static void
create_game(void)
{
  char *base = g_strdup(opt_url);
  gsize l = strlen(base);
  if (l && base[l - 1] == '/')
    base[l - 1] = '\0';
  char *url = g_strconcat(base, "/api/games", NULL);
  g_free(base);
  SoupMessage *msg = soup_message_new("POST", url);
  if (!msg) {
    g_printerr("Bad server URL: %s\n", opt_url);
    exit(1);
  }
  g_free(url);

  JsonBuilder *b = json_builder_new();
  json_builder_begin_object(b);
  json_builder_set_member_name(b, "server_secret");
  json_builder_add_string_value(b, opt_server_secret);
  json_builder_set_member_name(b, "game_secret");
  json_builder_add_string_value(b, opt_secret);
  json_builder_set_member_name(b, "players");
  json_builder_add_int_value(b, opt_create);
  json_builder_set_member_name(b, "fountain_center");
  json_builder_add_boolean_value(b, opt_fountain || opt_tiles);
  json_builder_set_member_name(b, "gambling_apart");
  json_builder_add_boolean_value(b, opt_apart || opt_tiles);
  json_builder_set_member_name(b, "shared_assistant");
  json_builder_add_boolean_value(b, opt_shared);
  json_builder_end_object(b);
  JsonNode *root = json_builder_get_root(b);
  char *s = json_to_string(root, FALSE);
  json_node_unref(root);
  g_object_unref(b);
  GBytes *body = g_bytes_new_take(s, strlen(s));
  soup_message_set_request_body_from_bytes(msg, "application/json", body);
  g_bytes_unref(body);
  soup_session_send_and_read_async(session, msg, G_PRIORITY_DEFAULT, NULL,
                                   created, msg);
}

int
main(int argc, char **argv)
{
  GOptionEntry entries[] = {
    { "url", 'u', 0, G_OPTION_ARG_STRING, &opt_url,
      "Server URL (http://localhost:8080)", "URL" },
    { "game", 'g', 0, G_OPTION_ARG_STRING, &opt_game, "Game id to join", "ID" },
    { "secret", 's', 0, G_OPTION_ARG_STRING, &opt_secret, "Game secret", "SECRET" },
    { "count", 'n', 0, G_OPTION_ARG_INT, &opt_count, "Number of bots (1)", "N" },
    { "name", 0, 0, G_OPTION_ARG_STRING, &opt_name, "Bot name (Bot)", "NAME" },
    { "delay", 'd', 0, G_OPTION_ARG_INT, &opt_delay,
      "Milliseconds to wait before each answer (300)", "MS" },
    { "create", 'c', 0, G_OPTION_ARG_INT, &opt_create,
      "Create a game for this many players first", "PLAYERS" },
    { "server-secret", 'S', 0, G_OPTION_ARG_STRING, &opt_server_secret,
      "Server secret, needed with --create (or $CONSTANTINOPLE_SECRET)", "SECRET" },
    { "fountain-center", 0, 0, G_OPTION_ARG_NONE, &opt_fountain,
      "With --create: the Fountain is not on the border", NULL },
    { "gambling-apart", 0, 0, G_OPTION_ARG_NONE, &opt_apart,
      "With --create: the Tea House and Black Market are not within one move", NULL },
    { "tile-placement", 0, 0, G_OPTION_ARG_NONE, &opt_tiles,
      "With --create: both of the above", NULL },
    { "shared-assistant", 0, 0, G_OPTION_ARG_NONE, &opt_shared,
      "With --create: optional shared assistant rule", NULL },
    { "depth", 0, 0, G_OPTION_ARG_INT, &opt_depth,
      "Look-ahead in own turns; 0 = simple greedy bot (2)", "N" },
    { "beam", 0, 0, G_OPTION_ARG_INT, &opt_beam,
      "Lines kept per option while searching; 0 = all (8)", "N" },
    { "budget", 0, 0, G_OPTION_ARG_INT, &opt_budget,
      "Maximum simulations per decision; 0 = no limit (20000)", "N" },
    { "weights", 'w', 0, G_OPTION_ARG_FILENAME, &opt_weights,
      "Preference weights file (see constantinople-lab evolve)", "FILE" },
    { NULL },
  };
  GOptionContext *ctx = g_option_context_new("- Constantinople bot player");
  g_option_context_add_main_entries(ctx, entries, NULL);
  GError *err = NULL;
  if (!g_option_context_parse(ctx, &argc, &argv, &err)) {
    g_printerr("%s\n", err->message);
    return 1;
  }
  g_option_context_free(ctx);

  if (!opt_server_secret && g_getenv("CONSTANTINOPLE_SECRET"))
    opt_server_secret = g_strdup(g_getenv("CONSTANTINOPLE_SECRET"));
  if (!opt_secret || (!opt_game && !opt_create)) {
    g_printerr("Give --secret and either --game or --create.\n");
    return 1;
  }
  if (opt_create && !opt_server_secret) {
    g_printerr("--create needs --server-secret.\n");
    return 1;
  }
  if (opt_count < 1 || opt_count > 5) {
    g_printerr("--count must be 1-5.\n");
    return 1;
  }

  weights_default(&weights);
  if (opt_weights && !weights_load(&weights, opt_weights, &err)) {
    g_printerr("%s\n", err->message);
    return 1;
  }

  session = soup_session_new();
  bots = g_new0(Bot, opt_count);
  loop = g_main_loop_new(NULL, FALSE);
  if (opt_create)
    create_game();
  else
    start_bots();
  g_main_loop_run(loop);
  return exit_code;
}
