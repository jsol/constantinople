#include "gtk/net.h"

#include <libsoup/soup.h>
#include <string.h>

struct CpNet {
  CpNetCallbacks cb;
  gpointer data;
  SoupSession *session;
  SoupWebsocketConnection *conn;
  GCancellable *cancel;
  char *url, *game, *token, *secret, *name;
  guint retry_source;
  int retries;
  gboolean wanted; /* should be connected */
};

static void connect_now(CpNet *net);

static char *
trim_url(const char *url)
{
  char *base = g_strstrip(g_strdup(url));
  gsize l = strlen(base);
  while (l && base[l - 1] == '/')
    base[--l] = '\0';
  if (!strstr(base, "://")) {
    char *with = g_strconcat("http://", base, NULL);
    g_free(base);
    base = with;
  }
  return base;
}

static char *
ws_url(const char *url)
{
  char *base = trim_url(url);
  char *ws;
  if (g_str_has_prefix(base, "https://"))
    ws = g_strconcat("wss://", base + 8, "/ws", NULL);
  else if (g_str_has_prefix(base, "http://"))
    ws = g_strconcat("ws://", base + 7, "/ws", NULL);
  else
    ws = g_strconcat(base, "/ws", NULL);
  g_free(base);
  return ws;
}

CpNet *
cp_net_new(const CpNetCallbacks *cb, gpointer data)
{
  CpNet *net = g_new0(CpNet, 1);
  net->cb = *cb;
  net->data = data;
  net->session = soup_session_new();
  return net;
}

static void
drop_connection(CpNet *net)
{
  if (net->cancel) {
    g_cancellable_cancel(net->cancel);
    g_clear_object(&net->cancel);
  }
  if (net->conn) {
    g_signal_handlers_disconnect_by_data(net->conn, net);
    if (soup_websocket_connection_get_state(net->conn) == SOUP_WEBSOCKET_STATE_OPEN)
      soup_websocket_connection_close(net->conn, SOUP_WEBSOCKET_CLOSE_NORMAL, NULL);
    g_clear_object(&net->conn);
  }
  if (net->retry_source) {
    g_source_remove(net->retry_source);
    net->retry_source = 0;
  }
}

void
cp_net_free(CpNet *net)
{
  if (!net)
    return;
  net->wanted = FALSE;
  drop_connection(net);
  g_object_unref(net->session);
  g_free(net->url);
  g_free(net->game);
  g_free(net->token);
  g_free(net->secret);
  g_free(net->name);
  g_free(net);
}

static void
send_json(CpNet *net, JsonBuilder *b)
{
  JsonNode *root = json_builder_get_root(b);
  char *s = json_to_string(root, FALSE);
  if (net->conn &&
      soup_websocket_connection_get_state(net->conn) == SOUP_WEBSOCKET_STATE_OPEN)
    soup_websocket_connection_send_text(net->conn, s);
  g_free(s);
  json_node_unref(root);
  g_object_unref(b);
}

static void
send_join(CpNet *net)
{
  JsonBuilder *b = json_builder_new();
  json_builder_begin_object(b);
  json_builder_set_member_name(b, "type");
  json_builder_add_string_value(b, "join");
  json_builder_set_member_name(b, "game");
  json_builder_add_string_value(b, net->game);
  if (net->token) {
    json_builder_set_member_name(b, "token");
    json_builder_add_string_value(b, net->token);
  }
  if (net->secret) {
    json_builder_set_member_name(b, "secret");
    json_builder_add_string_value(b, net->secret);
    json_builder_set_member_name(b, "name");
    json_builder_add_string_value(b, net->name ? net->name : "");
  }
  json_builder_end_object(b);
  send_json(net, b);
}

static gboolean
retry_cb(gpointer data)
{
  CpNet *net = data;
  net->retry_source = 0;
  connect_now(net);
  return G_SOURCE_REMOVE;
}

static void
schedule_retry(CpNet *net)
{
  if (!net->wanted || !net->token || net->retry_source)
    return;
  net->retries = MIN(net->retries + 1, 10);
  net->retry_source = g_timeout_add(500 * net->retries, retry_cb, net);
}

static void
on_message(SoupWebsocketConnection *conn, gint type, GBytes *message, gpointer data)
{
  CpNet *net = data;
  if (type != SOUP_WEBSOCKET_DATA_TEXT)
    return;
  gsize len;
  const char *text = g_bytes_get_data(message, &len);
  JsonParser *parser = json_parser_new();
  if (json_parser_load_from_data(parser, text, len, NULL) &&
      JSON_NODE_HOLDS_OBJECT(json_parser_get_root(parser))) {
    JsonObject *o = json_node_get_object(json_parser_get_root(parser));
    const char *t = json_object_get_string_member_with_default(o, "type", "");
    if (strcmp(t, "joined") == 0) {
      /* From now on reconnect with the token, never the secret again. */
      cp_net_set_token(net, json_object_get_string_member_with_default(o, "token", NULL));
      g_clear_pointer(&net->secret, g_free);
    }
    net->cb.message(o, net->data);
  }
  g_object_unref(parser);
}

static void
on_closed(SoupWebsocketConnection *conn, gpointer data)
{
  CpNet *net = data;
  g_signal_handlers_disconnect_by_data(conn, net);
  g_clear_object(&net->conn);
  net->cb.status(FALSE, NULL, net->data);
  schedule_retry(net);
}

static void
connected(GObject *source, GAsyncResult *res, gpointer data)
{
  CpNet *net = data;
  GError *err = NULL;
  SoupWebsocketConnection *conn =
    soup_session_websocket_connect_finish(SOUP_SESSION(source), res, &err);
  if (!conn) {
    if (!g_error_matches(err, G_IO_ERROR, G_IO_ERROR_CANCELLED)) {
      net->cb.status(FALSE, err->message, net->data);
      schedule_retry(net);
    }
    g_error_free(err);
    return;
  }
  g_clear_object(&net->cancel);
  net->conn = conn;
  net->retries = 0;
  soup_websocket_connection_set_keepalive_interval(conn, 30);
  g_signal_connect(conn, "message", G_CALLBACK(on_message), net);
  g_signal_connect(conn, "closed", G_CALLBACK(on_closed), net);
  net->cb.status(TRUE, NULL, net->data);
  send_join(net);
}

static void
connect_now(CpNet *net)
{
  drop_connection(net);
  char *url = ws_url(net->url);
  SoupMessage *msg = soup_message_new("GET", url);
  g_free(url);
  if (!msg) {
    net->cb.status(FALSE, "That is not a valid server address.", net->data);
    return;
  }
  net->cancel = g_cancellable_new();
  soup_session_websocket_connect_async(net->session, msg, NULL, NULL,
                                       G_PRIORITY_DEFAULT, net->cancel,
                                       connected, net);
  g_object_unref(msg);
}

void
cp_net_join(CpNet *net, const char *url, const char *game, const char *token,
            const char *secret, const char *name)
{
  g_free(net->url);
  net->url = g_strdup(url);
  g_free(net->game);
  net->game = g_ascii_strup(game, -1);
  g_free(net->token);
  net->token = g_strdup(token);
  g_free(net->secret);
  net->secret = g_strdup(secret);
  g_free(net->name);
  net->name = g_strdup(name);
  net->wanted = TRUE;
  net->retries = 0;
  connect_now(net);
}

void
cp_net_set_token(CpNet *net, const char *token)
{
  g_free(net->token);
  net->token = g_strdup(token);
}

void
cp_net_disconnect(CpNet *net)
{
  net->wanted = FALSE;
  g_clear_pointer(&net->token, g_free);
  drop_connection(net);
}

void
cp_net_choose(CpNet *net, gint64 prompt, int option)
{
  JsonBuilder *b = json_builder_new();
  json_builder_begin_object(b);
  json_builder_set_member_name(b, "type");
  json_builder_add_string_value(b, "choose");
  json_builder_set_member_name(b, "prompt");
  json_builder_add_int_value(b, prompt);
  json_builder_set_member_name(b, "option");
  json_builder_add_int_value(b, option);
  json_builder_end_object(b);
  send_json(net, b);
}

void
cp_net_undo(CpNet *net, gint64 prompt)
{
  JsonBuilder *b = json_builder_new();
  json_builder_begin_object(b);
  json_builder_set_member_name(b, "type");
  json_builder_add_string_value(b, "undo");
  json_builder_set_member_name(b, "prompt");
  json_builder_add_int_value(b, prompt);
  json_builder_end_object(b);
  send_json(net, b);
}

typedef struct {
  CpNetCreated done;
  gpointer data;
  SoupMessage *msg;
} Create;

static void
created(GObject *source, GAsyncResult *res, gpointer data)
{
  Create *c = data;
  GError *err = NULL;
  GBytes *body = soup_session_send_and_read_finish(SOUP_SESSION(source), res, &err);
  if (!body) {
    c->done(NULL, err->message, c->data);
    g_error_free(err);
  } else {
    gsize len;
    const char *text = g_bytes_get_data(body, &len);
    JsonParser *p = json_parser_new();
    if (json_parser_load_from_data(p, text, len, NULL) &&
        JSON_NODE_HOLDS_OBJECT(json_parser_get_root(p))) {
      JsonObject *o = json_node_get_object(json_parser_get_root(p));
      if (soup_message_get_status(c->msg) == 201)
        c->done(json_object_get_string_member_with_default(o, "game", ""), NULL, c->data);
      else
        c->done(NULL, json_object_get_string_member_with_default(o, "error", "The server refused."),
                c->data);
    } else {
      c->done(NULL, "Unexpected reply from the server.", c->data);
    }
    g_object_unref(p);
    g_bytes_unref(body);
  }
  g_object_unref(c->msg);
  g_free(c);
}

void
cp_net_create_game(CpNet *net, const char *url, const char *server_secret,
                   const char *game_secret, int players, gboolean fountain_center,
                   gboolean gambling_apart, gboolean shared_assistant, CpNetCreated done,
                   gpointer data)
{
  char *base = trim_url(url);
  char *api = g_strconcat(base, "/api/games", NULL);
  g_free(base);
  SoupMessage *msg = soup_message_new("POST", api);
  g_free(api);
  if (!msg) {
    done(NULL, "That is not a valid server address.", data);
    return;
  }
  JsonBuilder *b = json_builder_new();
  json_builder_begin_object(b);
  json_builder_set_member_name(b, "server_secret");
  json_builder_add_string_value(b, server_secret);
  json_builder_set_member_name(b, "game_secret");
  json_builder_add_string_value(b, game_secret);
  json_builder_set_member_name(b, "players");
  json_builder_add_int_value(b, players);
  json_builder_set_member_name(b, "fountain_center");
  json_builder_add_boolean_value(b, fountain_center);
  json_builder_set_member_name(b, "gambling_apart");
  json_builder_add_boolean_value(b, gambling_apart);
  json_builder_set_member_name(b, "shared_assistant");
  json_builder_add_boolean_value(b, shared_assistant);
  json_builder_end_object(b);
  JsonNode *root = json_builder_get_root(b);
  char *s = json_to_string(root, FALSE);
  json_node_unref(root);
  g_object_unref(b);
  GBytes *bytes = g_bytes_new_take(s, strlen(s));
  soup_message_set_request_body_from_bytes(msg, "application/json", bytes);
  g_bytes_unref(bytes);
  Create *c = g_new0(Create, 1);
  c->done = done;
  c->data = data;
  c->msg = msg;
  soup_session_send_and_read_async(net->session, msg, G_PRIORITY_DEFAULT, NULL,
                                   created, c);
}
