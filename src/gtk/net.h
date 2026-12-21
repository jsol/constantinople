/* The connection to constantinople-server: HTTP for creating games and a
 * WebSocket for playing.  Reconnects by itself once it has a seat token. */
#pragma once

#include <json-glib/json-glib.h>

G_BEGIN_DECLS

typedef struct CpNet CpNet;

typedef struct {
  /* A message from the server (an object with "type"). */
  void (*message)(JsonObject *msg, gpointer data);
  /* Connection state changed; error is set when connecting failed. */
  void (*status)(gboolean connected, const char *error, gpointer data);
} CpNetCallbacks;

CpNet *cp_net_new(const CpNetCallbacks *cb, gpointer data);
void cp_net_free(CpNet *net);

/* Join a game: with a token (rejoin) or with secret + name. */
void cp_net_join(CpNet *net, const char *url, const char *game,
                 const char *token, const char *secret, const char *name);
void cp_net_disconnect(CpNet *net);
void cp_net_choose(CpNet *net, gint64 prompt, int option);
/* Takes back your last choice this turn (when the prompt has "can_undo"). */
void cp_net_undo(CpNet *net, gint64 prompt);
/* The token from the last "joined" message, if any. */
void cp_net_set_token(CpNet *net, const char *token);

typedef void (*CpNetCreated)(const char *game, const char *error, gpointer data);
void cp_net_create_game(CpNet *net, const char *url, const char *server_secret,
                        const char *game_secret, int players,
                        gboolean fountain_center, gboolean gambling_apart,
                        gboolean shared_assistant,
                        CpNetCreated done, gpointer data);

G_END_DECLS
