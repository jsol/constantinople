/* constantinople-gtk: a GTK4 / libadwaita client for constantinople-server. */
#include "gtk/art.h"
#include "gtk/board.h"
#include "gtk/net.h"

#include <adwaita.h>
#include <string.h>

#define APP_ID "io.github.jsol.Constantinople"

typedef struct {
  AdwApplication *app;
  GtkWindow *win;
  AdwToastOverlay *toasts;
  AdwWindowTitle *title;
  AdwViewStack *stack;
  GtkWidget *sidebar_button;

  /* Connect page. */
  GtkEditable *url_row, *name_row, *game_row, *secret_row;
  GtkEditable *server_secret_row, *new_secret_row;
  AdwSpinRow *players_row;
  AdwSwitchRow *fountain_row, *apart_row, *shared_row;

  /* Lobby page. */
  AdwStatusPage *lobby_status;
  GtkListBox *lobby_list;
  AdwActionRow *invite_id_row, *invite_secret_row;
  GtkWidget *add_bot_row;
  AdwComboRow *bot_strength_row;
  char *bot_path; /* constantinople-bot, or NULL */
  int bots_started;

  /* Game page. */
  AdwOverlaySplitView *split;
  CpBoard *board;
  AdwBanner *banner;
  GtkLabel *prompt_label;
  GtkWidget *undo_button;
  GtkWidget *waiting_box;
  GtkLabel *waiting_label;
  GtkWidget *filter_bar;
  GtkLabel *filter_label;
  GtkListBox *options;
  GtkListBox *players_list;
  GtkListBox *hand_list;
  GtkLabel *decks_label;
  GtkBox *log_box;
  GtkScrolledWindow *log_scroll;

  /* Session. */
  CpNet *net;
  CpArt *art;
  GKeyFile *config;
  char *config_path;
  char *assets_override; /* from the command line, not saved */
  char *game_id;
  char *game_url;
  char *game_secret;     /* NULL when rejoined by token and never known */
  char *rejoin_game;     /* from the command line */
  char *url_override;
  char *join_secret;     /* from the command line */
  char *name_override;
  JsonObject *state;
  JsonArray *seats;
  int you;
  JsonObject *prompt;
  JsonArray *full_log; /* the whole game log, once the game is over */
  int filter_loc;
  gint64 log_seq;
  gboolean in_game;
} App;

/* ------------------------------------------------------------------ */
/* Configuration                                                        */

static void
config_save(App *a)
{
  GError *err = NULL;
  char *dir = g_path_get_dirname(a->config_path);
  g_mkdir_with_parents(dir, 0700);
  g_free(dir);
  /* Seat tokens and game secrets: readable by the user only. */
  gsize len;
  char *data = g_key_file_to_data(a->config, &len, NULL);
  gboolean ok = g_file_set_contents_full(a->config_path, data, len,
                                         G_FILE_SET_CONTENTS_CONSISTENT, 0600, &err);
  g_free(data);
  if (!ok) {
    g_warning("Cannot save %s: %s", a->config_path, err->message);
    g_error_free(err);
  }
}

static char *
config_get(App *a, const char *key, const char *fallback)
{
  char *v = g_key_file_get_string(a->config, "client", key, NULL);
  return v ? v : g_strdup(fallback);
}

static gboolean
config_bool(App *a, const char *key)
{
  return g_key_file_get_boolean(a->config, "client", key, NULL);
}

/* ------------------------------------------------------------------ */
/* Small helpers                                                        */

static void
toast(App *a, const char *text)
{
  adw_toast_overlay_add_toast(a->toasts, adw_toast_new(text));
}

static const char *
str(JsonObject *o, const char *name)
{
  return o ? json_object_get_string_member_with_default(o, name, "") : "";
}

static gint64
num(JsonObject *o, const char *name)
{
  return o ? json_object_get_int_member_with_default(o, name, 0) : 0;
}

static GtkWidget *
player_dot(int seat)
{
  GtkWidget *dot = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
  gtk_widget_add_css_class(dot, "player-dot");
  char cls[8];
  g_snprintf(cls, sizeof cls, "p%d", seat % 5);
  gtk_widget_add_css_class(dot, cls);
  gtk_widget_set_valign(dot, GTK_ALIGN_CENTER);
  return dot;
}

static void
reload_art(App *a)
{
  char *dir = a->assets_override ? g_strdup(a->assets_override)
              : config_bool(a, "custom_art") ? config_get(a, "assets_dir", NULL)
                                             : NULL;
  CpArt *old = a->art;
  a->art = cp_art_new(dir);
  cp_board_set_art(a->board, a->art);
  cp_art_free(old);
  if (dir) {
    int n = cp_art_custom_count(a->art);
    char *msg = n ? g_strdup_printf(n == 1 ? "%d custom tile image loaded"
                                           : "%d custom tile images loaded", n)
                  : g_strdup("No tile images found in the folder; using the built-in art");
    toast(a, msg);
    g_free(msg);
  }
  g_free(dir);
}

/* ------------------------------------------------------------------ */
/* Updating the game page                                               */

static guint32
prompt_locations(App *a)
{
  guint32 mask = 0;
  if (!a->prompt)
    return 0;
  JsonArray *opts = json_object_get_array_member(a->prompt, "options");
  for (guint i = 0; opts && i < json_array_get_length(opts); i++) {
    JsonObject *o = json_array_get_object_element(opts, i);
    int l1 = num(o, "loc"), l2 = num(o, "loc2");
    if (l1 > 0 && l1 <= 20)
      mask |= 1u << l1;
    if (l2 > 0 && l2 <= 20)
      mask |= 1u << l2;
  }
  return mask;
}

static void
choose(App *a, int option)
{
  if (!a->prompt)
    return;
  cp_net_choose(a->net, num(a->prompt, "id"), option);
  g_clear_pointer(&a->prompt, json_object_unref);
  a->filter_loc = 0;
  g_application_withdraw_notification(G_APPLICATION(a->app), "turn");
}

static void update_prompt(App *a);

static gboolean
can_undo(App *a)
{
  return a->prompt && num(a->prompt, "seat") == a->you &&
         json_object_get_boolean_member_with_default(a->prompt, "can_undo", FALSE);
}

static void
undo(App *a)
{
  if (!can_undo(a))
    return;
  cp_net_undo(a->net, num(a->prompt, "id"));
  g_clear_pointer(&a->prompt, json_object_unref);
  a->filter_loc = 0;
  update_prompt(a);
}

static void
on_undo_clicked(GtkButton *b, gpointer data)
{
  undo(data);
}

static void
undo_action(GSimpleAction *action, GVariant *param, gpointer data)
{
  undo(data);
}

static void
on_option_activated(AdwActionRow *row, gpointer data)
{
  App *a = data;
  choose(a, GPOINTER_TO_INT(g_object_get_data(G_OBJECT(row), "option")));
  update_prompt(a);
}

static void
on_show_all(GtkButton *b, gpointer data)
{
  App *a = data;
  a->filter_loc = 0;
  update_prompt(a);
}

static void
on_location_activated(CpBoard *board, int loc, gpointer data)
{
  App *a = data;
  if (!a->prompt)
    return;
  JsonArray *opts = json_object_get_array_member(a->prompt, "options");
  int only = -1, count = 0;
  for (guint i = 0; i < json_array_get_length(opts); i++) {
    JsonObject *o = json_array_get_object_element(opts, i);
    if (num(o, "loc") == loc || num(o, "loc2") == loc) {
      only = num(o, "i");
      count++;
    }
  }
  if (count == 1) {
    choose(a, only);
  } else if (count > 1) {
    a->filter_loc = loc;
  }
  update_prompt(a);
}

static const char *
loc_name(App *a, int loc)
{
  JsonArray *locs = a->state ? json_object_get_array_member(a->state, "locations") : NULL;
  if (!locs || loc < 0 || loc >= (int) json_array_get_length(locs))
    return "";
  return str(json_array_get_object_element(locs, loc), "name");
}

static const char *
player_name(App *a, int seat)
{
  JsonArray *players = a->state ? json_object_get_array_member(a->state, "players") : NULL;
  if (!players || seat < 0 || seat >= (int) json_array_get_length(players))
    return "…";
  return str(json_array_get_object_element(players, seat), "name");
}

static void
update_prompt(App *a)
{
  gtk_list_box_remove_all(a->options);
  gboolean ended = a->state && json_object_get_boolean_member_with_default(a->state, "ended", FALSE);
  gboolean mine = a->prompt && num(a->prompt, "seat") == a->you;

  gtk_widget_set_visible(GTK_WIDGET(a->options), mine);
  gtk_widget_set_visible(GTK_WIDGET(a->prompt_label), mine);
  gtk_widget_set_visible(a->undo_button, can_undo(a));
  GAction *undo_act = g_action_map_lookup_action(G_ACTION_MAP(a->app), "undo");
  if (undo_act)
    g_simple_action_set_enabled(G_SIMPLE_ACTION(undo_act), can_undo(a));
  gtk_widget_set_visible(a->waiting_box, !mine && !ended);
  gtk_widget_set_visible(a->filter_bar, mine && a->filter_loc > 0);
  cp_board_set_highlight(a->board, mine ? prompt_locations(a) : 0, a->filter_loc);

  if (!mine) {
    if (a->state && !ended) {
      int w = num(a->state, "waiting_for");
      char *t = g_strdup_printf("Waiting for %s: %s", player_name(a, w),
                                str(a->state, "waiting_text"));
      gtk_label_set_text(a->waiting_label, t);
      g_free(t);
    }
    return;
  }
  gtk_label_set_text(a->prompt_label, str(a->prompt, "text"));
  if (a->filter_loc) {
    char *t = g_strdup_printf("Options for the %s", loc_name(a, a->filter_loc));
    gtk_label_set_text(a->filter_label, t);
    g_free(t);
  }
  JsonArray *opts = json_object_get_array_member(a->prompt, "options");
  for (guint i = 0; opts && i < json_array_get_length(opts); i++) {
    JsonObject *o = json_array_get_object_element(opts, i);
    if (a->filter_loc && num(o, "loc") != a->filter_loc && num(o, "loc2") != a->filter_loc)
      continue;
    AdwActionRow *row = ADW_ACTION_ROW(adw_action_row_new());
    adw_preferences_row_set_use_markup(ADW_PREFERENCES_ROW(row), FALSE);
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), str(o, "label"));
    gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(row), TRUE);
    const char *kind = str(o, "kind");
    if (strcmp(kind, "ruby") == 0) {
      gtk_widget_add_css_class(GTK_WIDGET(row), "ruby-option");
      adw_action_row_add_prefix(row, gtk_image_new_from_icon_name("starred-symbolic"));
    } else if (strcmp(kind, "end_turn") == 0 || strcmp(kind, "skip") == 0 ||
               strcmp(kind, "done") == 0) {
      gtk_widget_add_css_class(GTK_WIDGET(row), "dim-option");
    }
    if (num(o, "loc"))
      adw_action_row_add_suffix(row, gtk_image_new_from_icon_name("mark-location-symbolic"));
    g_object_set_data(G_OBJECT(row), "option", GINT_TO_POINTER((int) num(o, "i")));
    g_signal_connect(row, "activated", G_CALLBACK(on_option_activated), a);
    gtk_list_box_append(a->options, GTK_WIDGET(row));
  }
}

static void
add_resource(GString *s, const char *color, const char *text)
{
  if (s->len)
    g_string_append(s, "   ");
  if (color)
    g_string_append_printf(s, "<span foreground=\"%s\">■</span> ", color);
  g_string_append(s, text);
}

static void
update_players(App *a)
{
  gtk_list_box_remove_all(a->players_list);
  JsonArray *players = json_object_get_array_member(a->state, "players");
  JsonArray *winners = json_object_get_array_member(a->state, "winners");
  gboolean ended = json_object_get_boolean_member_with_default(a->state, "ended", FALSE);
  int current = num(a->state, "current");
  for (guint i = 0; players && i < json_array_get_length(players); i++) {
    JsonObject *p = json_array_get_object_element(players, i);
    GtkWidget *row = gtk_list_box_row_new();
    gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(row), FALSE);
    if ((int) i == current && !ended)
      gtk_widget_add_css_class(row, "current-player");
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_widget_set_margin_start(box, 12);
    gtk_widget_set_margin_end(box, 12);
    gtk_widget_set_margin_top(box, 8);
    gtk_widget_set_margin_bottom(box, 8);

    GtkWidget *top = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_append(GTK_BOX(top), player_dot(i));
    gboolean won = FALSE;
    for (guint w = 0; winners && w < json_array_get_length(winners); w++)
      if (json_array_get_int_element(winners, w) == (gint64) i)
        won = TRUE;
    char *name = g_strdup_printf("%s%s", won ? "👑 " : "", str(p, "name"));
    GtkWidget *nl = gtk_label_new(name);
    g_free(name);
    gtk_widget_add_css_class(nl, "heading");
    gtk_label_set_ellipsize(GTK_LABEL(nl), PANGO_ELLIPSIZE_END);
    gtk_box_append(GTK_BOX(top), nl);
    if ((int) i == a->you) {
      GtkWidget *tag = gtk_label_new("you");
      gtk_widget_add_css_class(tag, "tag");
      gtk_box_append(GTK_BOX(top), tag);
    }
    JsonObject *seat = a->seats && i < json_array_get_length(a->seats)
                         ? json_array_get_object_element(a->seats, i) : NULL;
    if (seat && !json_object_get_boolean_member_with_default(seat, "connected", TRUE)) {
      GtkWidget *off = gtk_label_new("offline");
      gtk_widget_add_css_class(off, "error");
      gtk_widget_add_css_class(off, "caption");
      gtk_box_append(GTK_BOX(top), off);
    }
    char *rub = g_strdup_printf("♦ %d", (int) num(p, "rubies"));
    GtkWidget *rl = gtk_label_new(rub);
    g_free(rub);
    gtk_widget_add_css_class(rl, "rubies");
    gtk_widget_set_hexpand(rl, TRUE);
    gtk_widget_set_halign(rl, GTK_ALIGN_END);
    gtk_box_append(GTK_BOX(top), rl);
    gtk_box_append(GTK_BOX(box), top);

    GString *res = g_string_new(NULL);
    char buf[64];
    g_snprintf(buf, sizeof buf, "%d coins", (int) num(p, "coins"));
    add_resource(res, NULL, buf);
    g_snprintf(buf, sizeof buf, "%d coffee", (int) num(p, "coffee"));
    add_resource(res, "#7a5232", buf);
    static const char *const goods[4] = { "red", "green", "yellow", "blue" };
    static const char *const colors[4] = { "#c4402f", "#2f9b55", "#e5b919", "#2f78c4" };
    JsonObject *g = json_object_get_object_member(p, "goods");
    for (int k = 0; k < 4; k++) {
      g_snprintf(buf, sizeof buf, "%d/%d", (int) num(g, goods[k]), (int) num(p, "capacity"));
      add_resource(res, colors[k], buf);
    }
    g_snprintf(buf, sizeof buf, "\n%d/%d assistants · %d caravan · %d guild",
               (int) num(p, "assistants_held"), (int) num(p, "assistants_total"),
               (int) num(p, "caravan_cards"), (int) num(p, "guild_cards"));
    g_string_append(res, buf);
    JsonArray *tiles = json_object_get_array_member(p, "tiles");
    if (tiles && json_array_get_length(tiles)) {
      g_string_append(res, "\nTiles:");
      for (guint t = 0; t < json_array_get_length(tiles); t++)
        g_string_append_printf(res, " %s", json_array_get_string_element(tiles, t));
    }
    GtkWidget *rlab = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(rlab), res->str);
    g_string_free(res, TRUE);
    gtk_label_set_xalign(GTK_LABEL(rlab), 0);
    gtk_label_set_wrap(GTK_LABEL(rlab), TRUE);
    gtk_widget_add_css_class(rlab, "caption");
    gtk_box_append(GTK_BOX(box), rlab);

    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), box);
    gtk_list_box_append(a->players_list, row);
  }
}

static void
add_hand_rows(App *a, JsonArray *cards, const char *kind)
{
  for (guint i = 0; cards && i < json_array_get_length(cards); i++) {
    AdwActionRow *row = ADW_ACTION_ROW(adw_action_row_new());
    adw_preferences_row_set_use_markup(ADW_PREFERENCES_ROW(row), FALSE);
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row),
                                  json_array_get_string_element(cards, i));
    adw_action_row_set_subtitle(row, kind);
    gtk_list_box_append(a->hand_list, GTK_WIDGET(row));
  }
}

static void
update_hand(App *a)
{
  gtk_list_box_remove_all(a->hand_list);
  JsonObject *hand = json_object_get_object_member(a->state, "hand");
  JsonArray *caravan = hand ? json_object_get_array_member(hand, "caravan") : NULL;
  JsonArray *guild = hand ? json_object_get_array_member(hand, "guild") : NULL;
  add_hand_rows(a, caravan, "Caravansery");
  add_hand_rows(a, guild, "Guild: play instead of moving");
  if ((!caravan || !json_array_get_length(caravan)) && (!guild || !json_array_get_length(guild))) {
    AdwActionRow *row = ADW_ACTION_ROW(adw_action_row_new());
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), "No cards");
    gtk_widget_add_css_class(GTK_WIDGET(row), "dim-label");
    gtk_list_box_append(a->hand_list, GTK_WIDGET(row));
  }
  const char *top = str(a->state, "caravan_discard_top");
  char *t = g_strdup_printf("Draw piles: %d caravan, %d guild · face-up discard: %s",
                            (int) num(a->state, "caravan_deck"),
                            (int) num(a->state, "guild_deck"), *top ? top : "none");
  gtk_label_set_text(a->decks_label, t);
  g_free(t);
}

static gboolean
scroll_log_end(gpointer data)
{
  App *a = data;
  GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment(a->log_scroll);
  gtk_adjustment_set_value(adj, gtk_adjustment_get_upper(adj));
  return G_SOURCE_REMOVE;
}

static void
update_log(App *a)
{
  gint64 seq = num(a->state, "log_seq");
  if (seq == a->log_seq)
    return;
  a->log_seq = seq;
  GtkWidget *child;
  while ((child = gtk_widget_get_first_child(GTK_WIDGET(a->log_box))))
    gtk_box_remove(a->log_box, child);
  JsonArray *log = json_object_get_array_member(a->state, "log");
  for (guint i = 0; log && i < json_array_get_length(log); i++) {
    const char *line = json_array_get_string_element(log, i);
    GtkWidget *l = gtk_label_new(line);
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    gtk_label_set_wrap(GTK_LABEL(l), TRUE);
    gtk_widget_add_css_class(l, "caption");
    if (g_str_has_prefix(line, "--"))
      gtk_widget_add_css_class(l, "log-turn");
    else if (strstr(line, " wins with "))
      gtk_widget_add_css_class(l, "heading");
    gtk_box_append(a->log_box, l);
  }
  g_idle_add(scroll_log_end, a);
}

static void
update_banner(App *a)
{
  if (json_object_get_boolean_member_with_default(a->state, "ended", FALSE)) {
    GString *s = g_string_new("Game over: ");
    JsonArray *w = json_object_get_array_member(a->state, "winners");
    for (guint i = 0; w && i < json_array_get_length(w); i++)
      g_string_append_printf(s, "%s%s", i ? " and " : "",
                             player_name(a, json_array_get_int_element(w, i)));
    g_string_append(s, " won!");
    adw_banner_set_title(a->banner, s->str);
    adw_banner_set_revealed(a->banner, TRUE);
    g_string_free(s, TRUE);
  } else if (json_object_get_boolean_member_with_default(a->state, "last_round", FALSE)) {
    adw_banner_set_title(a->banner, "Last round: someone has 6 rubies");
    adw_banner_set_revealed(a->banner, TRUE);
  } else {
    adw_banner_set_revealed(a->banner, FALSE);
  }
}

/* ------------------------------------------------------------------ */
/* Saving the game log                                                  */

static void
set_log_available(App *a)
{
  gboolean have = a->full_log != NULL;
  GAction *act = g_action_map_lookup_action(G_ACTION_MAP(a->app), "save-log");
  if (act)
    g_simple_action_set_enabled(G_SIMPLE_ACTION(act), have);
  if (a->banner)
    adw_banner_set_button_label(a->banner, have ? "Save Log…" : NULL);
}

/* The log as a text file: who played and how it ended, then every event. */
static char *
log_text(App *a)
{
  GString *s = g_string_new(NULL);
  GDateTime *now = g_date_time_new_now_local();
  char *date = g_date_time_format(now, "%Y-%m-%d %H:%M");
  g_string_append_printf(s, "Constantinople game %s, saved %s\n\n", a->game_id ? a->game_id : "",
                         date);
  JsonArray *players = a->state ? json_object_get_array_member(a->state, "players") : NULL;
  JsonArray *winners = a->state ? json_object_get_array_member(a->state, "winners") : NULL;
  if (players) {
    g_string_append(s, "Final standings:\n");
    for (guint i = 0; i < json_array_get_length(players); i++) {
      JsonObject *p = json_array_get_object_element(players, i);
      gboolean won = FALSE;
      for (guint k = 0; winners && k < json_array_get_length(winners); k++)
        won |= json_array_get_int_element(winners, k) == (gint64) i;
      g_string_append_printf(s, "  %s: %d rubies, %d coins%s\n", str(p, "name"),
                             (int) num(p, "rubies"), (int) num(p, "coins"),
                             won ? " (winner)" : "");
    }
    g_string_append(s, "\n");
  }
  for (guint i = 0; i < json_array_get_length(a->full_log); i++) {
    const char *line = json_array_get_string_element(a->full_log, i);
    if (g_str_has_prefix(line, "--") && i > 0)
      g_string_append(s, "\n");
    g_string_append_printf(s, "%s\n", line);
  }
  g_free(date);
  g_date_time_unref(now);
  return g_string_free(s, FALSE);
}

static void
on_log_saved(GObject *source, GAsyncResult *res, gpointer data)
{
  App *a = data;
  GError *err = NULL;
  GFile *file = gtk_file_dialog_save_finish(GTK_FILE_DIALOG(source), res, &err);
  if (!file) {
    if (!g_error_matches(err, GTK_DIALOG_ERROR, GTK_DIALOG_ERROR_DISMISSED))
      toast(a, err->message);
    g_clear_error(&err);
    return;
  }
  char *text = log_text(a);
  if (g_file_replace_contents(file, text, strlen(text), NULL, FALSE, G_FILE_CREATE_NONE, NULL,
                              NULL, &err)) {
    toast(a, "Game log saved");
  } else {
    char *m = g_strdup_printf("Could not save the log: %s", err->message);
    toast(a, m);
    g_free(m);
    g_clear_error(&err);
  }
  g_free(text);
  g_object_unref(file);
}

static void
save_log_action(GSimpleAction *act, GVariant *param, gpointer data)
{
  App *a = data;
  if (!a->full_log)
    return;
  GtkFileDialog *d = gtk_file_dialog_new();
  gtk_file_dialog_set_title(d, "Save Game Log");
  GDateTime *now = g_date_time_new_now_local();
  char *day = g_date_time_format(now, "%Y-%m-%d");
  char *name = g_strdup_printf("constantinople-%s-%s.txt", a->game_id ? a->game_id : "game", day);
  gtk_file_dialog_set_initial_name(d, name);
  gtk_file_dialog_save(d, a->win, NULL, on_log_saved, a);
  g_object_unref(d);
  g_free(name);
  g_free(day);
  g_date_time_unref(now);
}

static void
update_game(App *a)
{
  cp_board_set_state(a->board, a->state, a->you);
  update_prompt(a);
  update_players(a);
  update_hand(a);
  update_log(a);
  update_banner(a);
}

/* ------------------------------------------------------------------ */
/* Messages from the server                                             */

static void
set_subtitle(App *a, gboolean connected)
{
  char *t = a->game_id ? g_strdup_printf("Game %s · %s", a->game_id,
                                         connected ? "connected" : "offline")
                       : g_strdup(connected ? "connected" : "");
  adw_window_title_set_subtitle(a->title, t);
  g_free(t);
}

static void
show_page(App *a, const char *name)
{
  adw_view_stack_set_visible_child_name(a->stack, name);
  gtk_widget_set_visible(a->sidebar_button, strcmp(name, "game") == 0);
  const char *game_actions[] = { "leave", "copy-id" };
  for (gsize i = 0; i < G_N_ELEMENTS(game_actions); i++) {
    GAction *act = g_action_map_lookup_action(G_ACTION_MAP(a->app), game_actions[i]);
    g_simple_action_set_enabled(G_SIMPLE_ACTION(act), strcmp(name, "connect") != 0);
  }
}

static void
copy_text(App *a, const char *text, const char *what)
{
  if (!text || !*text)
    return;
  gdk_clipboard_set_text(gtk_widget_get_clipboard(GTK_WIDGET(a->win)), text);
  char *t = g_strdup_printf("%s copied", what);
  toast(a, t);
  g_free(t);
}

static void
on_copy_id(GtkButton *b, gpointer data)
{
  App *a = data;
  copy_text(a, a->game_id, "Game id");
}

static void
on_copy_secret(GtkButton *b, gpointer data)
{
  App *a = data;
  copy_text(a, a->game_secret, "Game secret");
}

/* constantinople-bot next to this program (a build tree), else on PATH. */
static char *
find_bot(void)
{
  char *self = g_file_read_link("/proc/self/exe", NULL);
  if (self) {
    char *dir = g_path_get_dirname(self);
    char *path = g_build_filename(dir, "constantinople-bot", NULL);
    g_free(dir);
    g_free(self);
    if (g_file_test(path, G_FILE_TEST_IS_EXECUTABLE))
      return path;
    g_free(path);
  }
  return g_find_program_in_path("constantinople-bot");
}

typedef struct {
  App *a;
  char *game;
} BotRun;

static void
bot_exited(GObject *src, GAsyncResult *res, gpointer data)
{
  BotRun *r = data;
  GSubprocess *p = G_SUBPROCESS(src);
  /* Bots exit when their game ends; only complain if it never got going. */
  if (g_subprocess_wait_finish(p, res, NULL) && !g_subprocess_get_successful(p) &&
      r->a->game_id && strcmp(r->a->game_id, r->game) == 0 && !r->a->state &&
      r->a->in_game)
    toast(r->a, "A bot could not join the game.");
  g_free(r->game);
  g_free(r);
}

static void
on_add_bot(GtkWidget *w, gpointer data)
{
  App *a = data;
  if (!a->bot_path || !a->game_id || !a->game_secret || !a->game_url)
    return;
  static const char *const depths[] = { "0", "1", "2" };
  guint strength = adw_combo_row_get_selected(a->bot_strength_row);
  char *name = g_strdup_printf("Bot %d", ++a->bots_started);
  GError *err = NULL;
  GSubprocess *p = g_subprocess_new(
    G_SUBPROCESS_FLAGS_STDOUT_SILENCE | G_SUBPROCESS_FLAGS_STDERR_SILENCE, &err,
    a->bot_path, "--url", a->game_url, "--game", a->game_id,
    "--secret", a->game_secret, "--name", name,
    "--depth", depths[MIN(strength, G_N_ELEMENTS(depths) - 1)], NULL);
  if (!p) {
    toast(a, err->message);
    g_error_free(err);
  } else {
    BotRun *r = g_new0(BotRun, 1);
    r->a = a;
    r->game = g_strdup(a->game_id);
    g_subprocess_wait_async(p, NULL, bot_exited, r);
    g_object_unref(p);
  }
  g_free(name);
}

static void
handle_lobby(App *a, JsonObject *msg)
{
  gtk_list_box_remove_all(a->lobby_list);
  JsonArray *seats = json_object_get_array_member(msg, "seats");
  int players = num(msg, "players");
  for (int i = 0; i < players; i++) {
    AdwActionRow *row = ADW_ACTION_ROW(adw_action_row_new());
    adw_preferences_row_set_use_markup(ADW_PREFERENCES_ROW(row), FALSE);
    if (seats && i < (int) json_array_get_length(seats)) {
      adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row),
                                    str(json_array_get_object_element(seats, i), "name"));
      adw_action_row_add_prefix(row, gtk_image_new_from_icon_name("avatar-default-symbolic"));
    } else {
      adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), "Open seat");
      gtk_widget_add_css_class(GTK_WIDGET(row), "dim-label");
    }
    gtk_list_box_append(a->lobby_list, GTK_WIDGET(row));
  }
  int joined = seats ? (int) json_array_get_length(seats) : 0;
  adw_action_row_set_subtitle(a->invite_id_row, a->game_id ? a->game_id : "");
  gtk_widget_set_visible(GTK_WIDGET(a->invite_secret_row), a->game_secret != NULL);
  if (a->game_secret)
    adw_action_row_set_subtitle(a->invite_secret_row, a->game_secret);
  gboolean can_bot = a->bot_path && a->game_secret && joined < players;
  gtk_widget_set_sensitive(a->add_bot_row, can_bot);
  gtk_widget_set_sensitive(GTK_WIDGET(a->bot_strength_row), can_bot);
  gtk_widget_set_visible(a->add_bot_row, a->bot_path != NULL);
  gtk_widget_set_visible(GTK_WIDGET(a->bot_strength_row), a->bot_path != NULL);
  show_page(a, "lobby");
}

static void
notify_turn(App *a)
{
  if (gtk_window_is_active(a->win))
    return;
  GNotification *n = g_notification_new("Your move in Constantinople");
  g_notification_set_body(n, str(a->prompt, "text"));
  g_application_send_notification(G_APPLICATION(a->app), "turn", n);
  g_object_unref(n);
}

static void
on_message(JsonObject *msg, gpointer data)
{
  App *a = data;
  const char *type = str(msg, "type");
  if (strcmp(type, "joined") == 0) {
    g_free(a->game_id);
    a->game_id = g_strdup(str(msg, "game"));
    g_key_file_set_string(a->config, "tokens", a->game_id, str(msg, "token"));
    g_key_file_set_string(a->config, "client", "last_game", a->game_id);
    config_save(a);
    a->in_game = TRUE;
    set_subtitle(a, TRUE);
  } else if (strcmp(type, "lobby") == 0) {
    handle_lobby(a, msg);
  } else if (strcmp(type, "state") == 0) {
    g_clear_pointer(&a->state, json_object_unref);
    a->state = json_object_ref(json_object_get_object_member(msg, "state"));
    g_clear_pointer(&a->seats, json_array_unref);
    JsonArray *seats = json_object_get_array_member(msg, "seats");
    a->seats = seats ? json_array_ref(seats) : NULL;
    a->you = num(msg, "you");
    if (num(a->state, "waiting_for") != a->you)
      g_clear_pointer(&a->prompt, json_object_unref);
    show_page(a, "game");
    update_game(a);
  } else if (strcmp(type, "prompt") == 0) {
    g_clear_pointer(&a->prompt, json_object_unref);
    a->prompt = json_object_ref(msg);
    a->filter_loc = 0;
    update_prompt(a);
    notify_turn(a);
  } else if (strcmp(type, "log") == 0) {
    JsonArray *lines = json_object_get_array_member(msg, "lines");
    g_clear_pointer(&a->full_log, json_array_unref);
    a->full_log = lines ? json_array_ref(lines) : NULL;
    set_log_available(a);
  } else if (strcmp(type, "error") == 0) {
    const char *m = str(msg, "message");
    toast(a, m);
    if (!a->state && strstr(m, "token")) {
      /* A stale seat token: forget it and let the player join again. */
      if (a->game_id)
        g_key_file_remove_key(a->config, "tokens", a->game_id, NULL);
      config_save(a);
      cp_net_disconnect(a->net);
      a->in_game = FALSE;
      show_page(a, "connect");
    } else if (!a->in_game) {
      cp_net_disconnect(a->net);
      show_page(a, "connect");
    }
  }
}

static void
on_status(gboolean connected, const char *error, gpointer data)
{
  App *a = data;
  set_subtitle(a, connected);
  if (error)
    toast(a, error);
}

/* ------------------------------------------------------------------ */
/* Connect page actions                                                 */

static char *
entry(GtkEditable *e)
{
  return g_strstrip(g_strdup(gtk_editable_get_text(e)));
}

static void
remember_basics(App *a)
{
  char *url = entry(a->url_row), *name = entry(a->name_row);
  g_key_file_set_string(a->config, "client", "url", url);
  g_key_file_set_string(a->config, "client", "name", name);
  config_save(a);
  g_free(url);
  g_free(name);
}

static void
start_join(App *a, const char *game, const char *secret)
{
  char *url = entry(a->url_row), *name = entry(a->name_row);
  char *upper = g_ascii_strup(game, -1);
  char *token = g_key_file_get_string(a->config, "tokens", upper, NULL);
  if (!a->game_id || strcmp(a->game_id, upper) != 0)
    a->bots_started = 0;
  g_free(a->game_id);
  a->game_id = g_strdup(upper);
  g_free(a->game_url);
  a->game_url = g_strdup(url);
  /* Keep the secret so the lobby can show it and start bots, also after a
   * rejoin by token. */
  if (secret && *secret)
    g_key_file_set_string(a->config, "secrets", upper, secret);
  g_free(a->game_secret);
  a->game_secret = g_key_file_get_string(a->config, "secrets", upper, NULL);
  a->in_game = FALSE;
  g_clear_pointer(&a->state, json_object_unref);
  g_clear_pointer(&a->prompt, json_object_unref);
  g_clear_pointer(&a->full_log, json_array_unref);
  set_log_available(a);
  a->log_seq = -1;
  /* With a token we get our old seat back; otherwise we take a new one. */
  cp_net_join(a->net, url, upper, token, token ? NULL : secret, name);
  g_free(token);
  g_free(upper);
  g_free(url);
  g_free(name);
}

static void
on_join(GtkWidget *w, gpointer data)
{
  App *a = data;
  char *game = entry(a->game_row), *secret = entry(a->secret_row), *name = entry(a->name_row);
  if (!*game || !*name) {
    toast(a, "Give your name and the game id.");
  } else {
    remember_basics(a);
    start_join(a, game, secret);
  }
  g_free(game);
  g_free(secret);
  g_free(name);
}

typedef struct {
  App *a;
  char *secret;
} Creating;

static void
on_created(const char *game, const char *error, gpointer data)
{
  Creating *c = data;
  if (error) {
    toast(c->a, error);
  } else {
    gtk_editable_set_text(c->a->game_row, game);
    gtk_editable_set_text(c->a->secret_row, c->secret);
    start_join(c->a, game, c->secret);
  }
  g_free(c->secret);
  g_free(c);
}

static void
on_create(GtkWidget *w, gpointer data)
{
  App *a = data;
  char *url = entry(a->url_row), *name = entry(a->name_row);
  char *ss = entry(a->server_secret_row), *gs = entry(a->new_secret_row);
  if (!*name || !*ss || !*gs) {
    toast(a, "Give your name, the server secret and a game secret.");
  } else {
    remember_basics(a);
    Creating *c = g_new0(Creating, 1);
    c->a = a;
    c->secret = g_strdup(gs);
    cp_net_create_game(a->net, url, ss, gs, (int) adw_spin_row_get_value(a->players_row),
                       adw_switch_row_get_active(a->fountain_row),
                       adw_switch_row_get_active(a->apart_row),
                       adw_switch_row_get_active(a->shared_row), on_created, c);
  }
  g_free(url);
  g_free(name);
  g_free(ss);
  g_free(gs);
}

/* ------------------------------------------------------------------ */
/* Building the pages                                                   */

static GtkEditable *
add_entry(AdwPreferencesGroup *g, const char *title, gboolean password, const char *text)
{
  GtkWidget *row = password ? adw_password_entry_row_new() : adw_entry_row_new();
  adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), title);
  if (text)
    gtk_editable_set_text(GTK_EDITABLE(row), text);
  adw_preferences_group_add(g, row);
  return GTK_EDITABLE(row);
}

static GtkWidget *
add_button_row(AdwPreferencesGroup *g, const char *title, GCallback cb, App *a)
{
  GtkWidget *row = adw_button_row_new();
  adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), title);
  gtk_widget_add_css_class(row, "suggested-action");
  g_signal_connect(row, "activated", cb, a);
  adw_preferences_group_add(g, row);
  return row;
}

static GtkWidget *
build_connect_page(App *a)
{
  GtkWidget *page = adw_preferences_page_new();
  char *url = a->url_override ? g_strdup(a->url_override)
                              : config_get(a, "url", "http://localhost:8080");
  char *name = a->name_override ? g_strdup(a->name_override)
                                : config_get(a, "name", g_get_real_name());

  AdwPreferencesGroup *server = ADW_PREFERENCES_GROUP(adw_preferences_group_new());
  adw_preferences_group_set_title(server, "Server");
  a->url_row = add_entry(server, "Server address", FALSE, url);
  a->name_row = add_entry(server, "Your name", FALSE, name);
  adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), server);

  AdwPreferencesGroup *join = ADW_PREFERENCES_GROUP(adw_preferences_group_new());
  adw_preferences_group_set_title(join, "Join a game");
  adw_preferences_group_set_description(join,
    "Games you have joined before are rejoined to the same seat.");
  char *last = g_key_file_get_string(a->config, "client", "last_game", NULL);
  a->game_row = add_entry(join, "Game id", FALSE, a->rejoin_game ? a->rejoin_game : last);
  a->secret_row = add_entry(join, "Game secret", TRUE, NULL);
  add_button_row(join, "Join", G_CALLBACK(on_join), a);
  adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), join);
  g_free(last);

  AdwPreferencesGroup *create = ADW_PREFERENCES_GROUP(adw_preferences_group_new());
  adw_preferences_group_set_title(create, "Create a game");
  a->server_secret_row = add_entry(create, "Server secret", TRUE, NULL);
  a->new_secret_row = add_entry(create, "Game secret for the other players", FALSE, NULL);
  a->players_row = ADW_SPIN_ROW(adw_spin_row_new_with_range(2, 5, 1));
  adw_preferences_row_set_title(ADW_PREFERENCES_ROW(a->players_row), "Players");
  adw_spin_row_set_value(a->players_row, 3);
  adw_preferences_group_add(create, GTK_WIDGET(a->players_row));
  a->fountain_row = ADW_SWITCH_ROW(adw_switch_row_new());
  adw_preferences_row_set_title(ADW_PREFERENCES_ROW(a->fountain_row), "Fountain off the border");
  adw_action_row_set_subtitle(ADW_ACTION_ROW(a->fountain_row),
    "The Fountain is placed on one of the six inner tiles");
  adw_switch_row_set_active(a->fountain_row, TRUE);
  adw_preferences_group_add(create, GTK_WIDGET(a->fountain_row));
  a->apart_row = ADW_SWITCH_ROW(adw_switch_row_new());
  adw_preferences_row_set_title(ADW_PREFERENCES_ROW(a->apart_row),
                                "Tea House and Black Market apart");
  adw_action_row_set_subtitle(ADW_ACTION_ROW(a->apart_row),
    "Not within one move of each other: 3+ steps, and not in a straight line");
  adw_switch_row_set_active(a->apart_row, TRUE);
  adw_preferences_group_add(create, GTK_WIDGET(a->apart_row));
  a->shared_row = ADW_SWITCH_ROW(adw_switch_row_new());
  adw_preferences_row_set_title(ADW_PREFERENCES_ROW(a->shared_row), "Shared first assistant");
  adw_action_row_set_subtitle(ADW_ACTION_ROW(a->shared_row),
    "Each player's first placed assistant can be used by anyone");
  adw_preferences_group_add(create, GTK_WIDGET(a->shared_row));
  add_button_row(create, "Create and Join", G_CALLBACK(on_create), a);
  adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), create);

  g_free(url);
  g_free(name);
  return page;
}

static void
on_leave(GtkWidget *w, gpointer data)
{
  App *a = data;
  cp_net_disconnect(a->net);
  a->in_game = FALSE;
  g_clear_pointer(&a->state, json_object_unref);
  g_clear_pointer(&a->prompt, json_object_unref);
  g_clear_pointer(&a->full_log, json_array_unref);
  set_log_available(a);
  set_subtitle(a, FALSE);
  show_page(a, "connect");
}

static GtkWidget *
build_lobby_page(App *a)
{
  a->lobby_status = ADW_STATUS_PAGE(adw_status_page_new());
  adw_status_page_set_icon_name(a->lobby_status, "system-users-symbolic");
  adw_status_page_set_title(a->lobby_status, "Waiting for Players");
  adw_status_page_set_description(a->lobby_status,
    "Share the game id and secret with the other players.");
  GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 18);

  GtkWidget *invite = gtk_list_box_new();
  gtk_list_box_set_selection_mode(GTK_LIST_BOX(invite), GTK_SELECTION_NONE);
  gtk_widget_add_css_class(invite, "boxed-list");
  struct { AdwActionRow **row; const char *title; GCallback cb; } inv[] = {
    { &a->invite_id_row, "Game id", G_CALLBACK(on_copy_id) },
    { &a->invite_secret_row, "Game secret", G_CALLBACK(on_copy_secret) },
  };
  for (gsize i = 0; i < G_N_ELEMENTS(inv); i++) {
    AdwActionRow *row = ADW_ACTION_ROW(adw_action_row_new());
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), inv[i].title);
    adw_preferences_row_set_use_markup(ADW_PREFERENCES_ROW(row), FALSE);
    gtk_widget_add_css_class(GTK_WIDGET(row), "property");
    adw_action_row_set_subtitle_selectable(row, TRUE);
    GtkWidget *copy = gtk_button_new_from_icon_name("edit-copy-symbolic");
    gtk_widget_set_valign(copy, GTK_ALIGN_CENTER);
    gtk_widget_add_css_class(copy, "flat");
    gtk_widget_set_tooltip_text(copy, "Copy");
    g_signal_connect(copy, "clicked", inv[i].cb, a);
    adw_action_row_add_suffix(row, copy);
    adw_action_row_set_activatable_widget(row, copy);
    gtk_list_box_append(GTK_LIST_BOX(invite), GTK_WIDGET(row));
    *inv[i].row = row;
  }
  gtk_box_append(GTK_BOX(box), invite);

  a->lobby_list = GTK_LIST_BOX(gtk_list_box_new());
  gtk_list_box_set_selection_mode(a->lobby_list, GTK_SELECTION_NONE);
  gtk_widget_add_css_class(GTK_WIDGET(a->lobby_list), "boxed-list");
  gtk_box_append(GTK_BOX(box), GTK_WIDGET(a->lobby_list));

  GtkWidget *bots = gtk_list_box_new();
  gtk_list_box_set_selection_mode(GTK_LIST_BOX(bots), GTK_SELECTION_NONE);
  gtk_widget_add_css_class(bots, "boxed-list");
  a->bot_strength_row = ADW_COMBO_ROW(adw_combo_row_new());
  adw_preferences_row_set_title(ADW_PREFERENCES_ROW(a->bot_strength_row), "Bot strength");
  const char *strengths[] = { "Easy", "Medium", "Hard", NULL };
  GtkStringList *model = gtk_string_list_new(strengths);
  adw_combo_row_set_model(a->bot_strength_row, G_LIST_MODEL(model));
  g_object_unref(model);
  adw_combo_row_set_selected(a->bot_strength_row, 2);
  gtk_list_box_append(GTK_LIST_BOX(bots), GTK_WIDGET(a->bot_strength_row));
  a->add_bot_row = adw_button_row_new();
  adw_preferences_row_set_title(ADW_PREFERENCES_ROW(a->add_bot_row), "Add Bot");
  adw_button_row_set_start_icon_name(ADW_BUTTON_ROW(a->add_bot_row), "list-add-symbolic");
  g_signal_connect(a->add_bot_row, "activated", G_CALLBACK(on_add_bot), a);
  gtk_list_box_append(GTK_LIST_BOX(bots), a->add_bot_row);
  gtk_box_append(GTK_BOX(box), bots);

  GtkWidget *leave = gtk_button_new_with_label("Leave");
  gtk_widget_set_halign(leave, GTK_ALIGN_CENTER);
  gtk_widget_add_css_class(leave, "pill");
  g_signal_connect(leave, "clicked", G_CALLBACK(on_leave), a);
  gtk_box_append(GTK_BOX(box), leave);
  GtkWidget *clamp = adw_clamp_new();
  adw_clamp_set_maximum_size(ADW_CLAMP(clamp), 420);
  adw_clamp_set_child(ADW_CLAMP(clamp), box);
  adw_status_page_set_child(a->lobby_status, clamp);
  return GTK_WIDGET(a->lobby_status);
}

static GtkWidget *
section(const char *title, GtkWidget *child)
{
  GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
  GtkWidget *l = gtk_label_new(title);
  gtk_label_set_xalign(GTK_LABEL(l), 0);
  gtk_widget_add_css_class(l, "heading");
  gtk_box_append(GTK_BOX(box), l);
  gtk_box_append(GTK_BOX(box), child);
  return box;
}

static GtkListBox *
boxed_list(void)
{
  GtkListBox *l = GTK_LIST_BOX(gtk_list_box_new());
  gtk_list_box_set_selection_mode(l, GTK_SELECTION_NONE);
  gtk_widget_add_css_class(GTK_WIDGET(l), "boxed-list");
  return l;
}

static GtkWidget *
build_game_page(App *a)
{
  /* Content: banner + board. */
  GtkWidget *content = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  a->banner = ADW_BANNER(adw_banner_new(""));
  gtk_actionable_set_action_name(GTK_ACTIONABLE(a->banner), "app.save-log");
  gtk_box_append(GTK_BOX(content), GTK_WIDGET(a->banner));
  a->board = CP_BOARD(cp_board_new());
  gtk_widget_set_margin_start(GTK_WIDGET(a->board), 6);
  gtk_widget_set_margin_end(GTK_WIDGET(a->board), 6);
  gtk_widget_set_margin_top(GTK_WIDGET(a->board), 6);
  gtk_widget_set_margin_bottom(GTK_WIDGET(a->board), 6);
  g_signal_connect(a->board, "location-activated", G_CALLBACK(on_location_activated), a);
  gtk_box_append(GTK_BOX(content), GTK_WIDGET(a->board));

  /* Sidebar. */
  GtkWidget *side = gtk_box_new(GTK_ORIENTATION_VERTICAL, 18);
  gtk_widget_set_margin_start(side, 12);
  gtk_widget_set_margin_end(side, 12);
  gtk_widget_set_margin_top(side, 12);
  gtk_widget_set_margin_bottom(side, 12);

  GtkWidget *prompt = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
  a->prompt_label = GTK_LABEL(gtk_label_new(""));
  gtk_label_set_wrap(a->prompt_label, TRUE);
  gtk_label_set_xalign(a->prompt_label, 0);
  gtk_widget_add_css_class(GTK_WIDGET(a->prompt_label), "title-4");
  gtk_widget_set_hexpand(GTK_WIDGET(a->prompt_label), TRUE);
  GtkWidget *head = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_box_append(GTK_BOX(head), GTK_WIDGET(a->prompt_label));
  a->undo_button = gtk_button_new();
  gtk_button_set_child(GTK_BUTTON(a->undo_button),
                       adw_button_content_new());
  adw_button_content_set_icon_name(ADW_BUTTON_CONTENT(gtk_button_get_child(GTK_BUTTON(a->undo_button))),
                                   "edit-undo-symbolic");
  adw_button_content_set_label(ADW_BUTTON_CONTENT(gtk_button_get_child(GTK_BUTTON(a->undo_button))),
                               "_Undo");
  adw_button_content_set_use_underline(ADW_BUTTON_CONTENT(gtk_button_get_child(GTK_BUTTON(a->undo_button))),
                                       TRUE);
  gtk_widget_set_tooltip_text(a->undo_button,
                              "Take back your last choice (Ctrl+Z). Possible until dice, "
                              "cards or another player's decision reveal something new.");
  gtk_widget_set_valign(a->undo_button, GTK_ALIGN_START);
  gtk_widget_set_visible(a->undo_button, FALSE);
  g_signal_connect(a->undo_button, "clicked", G_CALLBACK(on_undo_clicked), a);
  gtk_box_append(GTK_BOX(head), a->undo_button);
  gtk_box_append(GTK_BOX(prompt), head);

  a->waiting_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
  gtk_box_append(GTK_BOX(a->waiting_box), adw_spinner_new());
  a->waiting_label = GTK_LABEL(gtk_label_new(""));
  gtk_label_set_wrap(a->waiting_label, TRUE);
  gtk_label_set_xalign(a->waiting_label, 0);
  gtk_widget_add_css_class(GTK_WIDGET(a->waiting_label), "dim-label");
  gtk_box_append(GTK_BOX(a->waiting_box), GTK_WIDGET(a->waiting_label));
  gtk_box_append(GTK_BOX(prompt), a->waiting_box);

  a->filter_bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  a->filter_label = GTK_LABEL(gtk_label_new(""));
  gtk_widget_add_css_class(GTK_WIDGET(a->filter_label), "dim-label");
  gtk_widget_set_hexpand(GTK_WIDGET(a->filter_label), TRUE);
  gtk_label_set_xalign(a->filter_label, 0);
  gtk_box_append(GTK_BOX(a->filter_bar), GTK_WIDGET(a->filter_label));
  GtkWidget *all = gtk_button_new_with_label("Show All");
  gtk_widget_add_css_class(all, "flat");
  g_signal_connect(all, "clicked", G_CALLBACK(on_show_all), a);
  gtk_box_append(GTK_BOX(a->filter_bar), all);
  gtk_box_append(GTK_BOX(prompt), a->filter_bar);

  a->options = boxed_list();
  gtk_box_append(GTK_BOX(prompt), GTK_WIDGET(a->options));
  gtk_box_append(GTK_BOX(side), prompt);

  a->players_list = boxed_list();
  gtk_box_append(GTK_BOX(side), section("Players", GTK_WIDGET(a->players_list)));

  GtkWidget *hand = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
  a->hand_list = boxed_list();
  gtk_box_append(GTK_BOX(hand), GTK_WIDGET(a->hand_list));
  a->decks_label = GTK_LABEL(gtk_label_new(""));
  gtk_label_set_wrap(a->decks_label, TRUE);
  gtk_label_set_xalign(a->decks_label, 0);
  gtk_widget_add_css_class(GTK_WIDGET(a->decks_label), "caption");
  gtk_widget_add_css_class(GTK_WIDGET(a->decks_label), "dim-label");
  gtk_box_append(GTK_BOX(hand), GTK_WIDGET(a->decks_label));
  gtk_box_append(GTK_BOX(side), section("Your Cards", hand));

  a->log_box = GTK_BOX(gtk_box_new(GTK_ORIENTATION_VERTICAL, 2));
  a->log_scroll = GTK_SCROLLED_WINDOW(gtk_scrolled_window_new());
  gtk_scrolled_window_set_child(a->log_scroll, GTK_WIDGET(a->log_box));
  gtk_scrolled_window_set_policy(a->log_scroll, GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
  gtk_widget_set_size_request(GTK_WIDGET(a->log_scroll), -1, 220);
  gtk_widget_add_css_class(GTK_WIDGET(a->log_scroll), "card");
  gtk_widget_add_css_class(GTK_WIDGET(a->log_box), "log");
  gtk_box_append(GTK_BOX(side), section("Log", GTK_WIDGET(a->log_scroll)));

  GtkWidget *scroll = gtk_scrolled_window_new();
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER,
                                 GTK_POLICY_AUTOMATIC);
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), side);

  a->split = ADW_OVERLAY_SPLIT_VIEW(adw_overlay_split_view_new());
  adw_overlay_split_view_set_sidebar_position(a->split, GTK_PACK_END);
  adw_overlay_split_view_set_min_sidebar_width(a->split, 320);
  adw_overlay_split_view_set_max_sidebar_width(a->split, 420);
  adw_overlay_split_view_set_sidebar_width_fraction(a->split, 0.3);
  adw_overlay_split_view_set_content(a->split, content);
  adw_overlay_split_view_set_sidebar(a->split, scroll);
  return GTK_WIDGET(a->split);
}

/* ------------------------------------------------------------------ */
/* Preferences                                                          */

typedef struct {
  App *a;
  AdwActionRow *folder_row;
  GObject *dialog;
} Prefs;

static void
update_folder_row(Prefs *p)
{
  char *dir = config_get(p->a, "assets_dir", NULL);
  adw_action_row_set_subtitle(p->folder_row, dir ? dir : "No folder chosen");
  g_free(dir);
}

static void
on_custom_toggled(AdwSwitchRow *row, GParamSpec *ps, gpointer data)
{
  Prefs *p = data;
  g_key_file_set_boolean(p->a->config, "client", "custom_art", adw_switch_row_get_active(row));
  config_save(p->a);
  reload_art(p->a);
}

static void
on_folder_chosen(GObject *src, GAsyncResult *res, gpointer data)
{
  Prefs *p = data;
  GFile *f = gtk_file_dialog_select_folder_finish(GTK_FILE_DIALOG(src), res, NULL);
  if (f) {
    char *path = g_file_get_path(f);
    if (path) {
      g_key_file_set_string(p->a->config, "client", "assets_dir", path);
      config_save(p->a);
      update_folder_row(p);
      reload_art(p->a);
    }
    g_free(path);
    g_object_unref(f);
  }
  g_object_unref(p->dialog); /* p lives as long as the dialog */
}

static void
on_choose_folder(GtkButton *b, gpointer data)
{
  Prefs *p = data;
  GtkFileDialog *d = gtk_file_dialog_new();
  gtk_file_dialog_set_title(d, "Tile Image Folder");
  g_object_ref(p->dialog);
  gtk_file_dialog_select_folder(d, p->a->win, NULL, on_folder_chosen, p);
  g_object_unref(d);
}

static void
show_preferences(GSimpleAction *act, GVariant *param, gpointer data)
{
  App *a = data;
  Prefs *p = g_new0(Prefs, 1);
  p->a = a;
  AdwPreferencesDialog *dlg = ADW_PREFERENCES_DIALOG(adw_preferences_dialog_new());
  p->dialog = G_OBJECT(dlg);
  g_object_set_data_full(G_OBJECT(dlg), "prefs", p, g_free);
  GtkWidget *page = adw_preferences_page_new();
  AdwPreferencesGroup *g = ADW_PREFERENCES_GROUP(adw_preferences_group_new());
  adw_preferences_group_set_title(g, "Board Art");
  adw_preferences_group_set_description(g,
    "Name the images after the location number: 7.png, 07.jpg or 07-fountain.svg. "
    "Locations without an image keep the built-in art.");

  AdwSwitchRow *sw = ADW_SWITCH_ROW(adw_switch_row_new());
  adw_preferences_row_set_title(ADW_PREFERENCES_ROW(sw), "Use Images From a Folder");
  adw_switch_row_set_active(sw, config_bool(a, "custom_art"));
  g_signal_connect(sw, "notify::active", G_CALLBACK(on_custom_toggled), p);
  adw_preferences_group_add(g, GTK_WIDGET(sw));

  p->folder_row = ADW_ACTION_ROW(adw_action_row_new());
  adw_preferences_row_set_title(ADW_PREFERENCES_ROW(p->folder_row), "Folder");
  adw_preferences_row_set_use_markup(ADW_PREFERENCES_ROW(p->folder_row), FALSE);
  GtkWidget *btn = gtk_button_new_with_label("Choose…");
  gtk_widget_set_valign(btn, GTK_ALIGN_CENTER);
  g_signal_connect(btn, "clicked", G_CALLBACK(on_choose_folder), p);
  adw_action_row_add_suffix(p->folder_row, btn);
  update_folder_row(p);
  adw_preferences_group_add(g, GTK_WIDGET(p->folder_row));
  if (a->assets_override) {
    adw_preferences_group_set_description(g,
      "The --assets option is in use for this session; these settings apply next time.");
  }

  adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), g);
  adw_preferences_dialog_add(dlg, ADW_PREFERENCES_PAGE(page));
  adw_dialog_present(ADW_DIALOG(dlg), GTK_WIDGET(a->win));
}

static void
leave_action(GSimpleAction *act, GVariant *param, gpointer data)
{
  on_leave(NULL, data);
}

static void
show_about(GSimpleAction *act, GVariant *param, gpointer data)
{
  App *a = data;
  AdwDialog *d = adw_about_dialog_new();
  adw_about_dialog_set_application_name(ADW_ABOUT_DIALOG(d), "Constantinople");
  adw_about_dialog_set_application_icon(ADW_ABOUT_DIALOG(d), APP_ID);
  adw_about_dialog_set_version(ADW_ABOUT_DIALOG(d), CP_VERSION);
  adw_about_dialog_set_comments(ADW_ABOUT_DIALOG(d),
                                "A client for the Constantinople board game server.");
  adw_dialog_present(d, GTK_WIDGET(a->win));
}

static void
copy_id_action(GSimpleAction *act, GVariant *param, gpointer data)
{
  App *a = data;
  copy_text(a, a->game_id, "Game id");
}

static void
quit_action(GSimpleAction *act, GVariant *param, gpointer data)
{
  App *a = data;
  gtk_window_destroy(a->win);
}

/* ------------------------------------------------------------------ */
/* Application                                                          */

static void
on_active_changed(GtkWindow *win, GParamSpec *ps, gpointer data)
{
  App *a = data;
  if (gtk_window_is_active(win))
    g_application_withdraw_notification(G_APPLICATION(a->app), "turn");
}

static void
activate(GApplication *gapp, gpointer data)
{
  App *a = data;
  if (a->win) {
    gtk_window_present(a->win);
    return;
  }
  static const GActionEntry actions[] = {
    { .name = "preferences", .activate = show_preferences },
    { .name = "leave", .activate = leave_action },
    { .name = "copy-id", .activate = copy_id_action },
    { .name = "about", .activate = show_about },
    { .name = "quit", .activate = quit_action },
    { .name = "undo", .activate = undo_action },
    { .name = "save-log", .activate = save_log_action },
  };
  g_action_map_add_action_entries(G_ACTION_MAP(gapp), actions, G_N_ELEMENTS(actions), a);
  const char *prefs_accels[] = { "<Control>comma", NULL };
  const char *quit_accels[] = { "<Control>q", NULL };
  gtk_application_set_accels_for_action(GTK_APPLICATION(gapp), "app.preferences", prefs_accels);
  gtk_application_set_accels_for_action(GTK_APPLICATION(gapp), "app.quit", quit_accels);
  const char *undo_accels[] = { "<Control>z", NULL };
  gtk_application_set_accels_for_action(GTK_APPLICATION(gapp), "app.undo", undo_accels);
  g_simple_action_set_enabled(
    G_SIMPLE_ACTION(g_action_map_lookup_action(G_ACTION_MAP(gapp), "undo")), FALSE);
  g_simple_action_set_enabled(
    G_SIMPLE_ACTION(g_action_map_lookup_action(G_ACTION_MAP(gapp), "save-log")), FALSE);
  const char *save_accels[] = { "<Control>s", NULL };
  gtk_application_set_accels_for_action(GTK_APPLICATION(gapp), "app.save-log", save_accels);

  a->win = GTK_WINDOW(adw_application_window_new(GTK_APPLICATION(gapp)));
  gtk_window_set_title(a->win, "Constantinople");
  gtk_window_set_icon_name(a->win, APP_ID);
  gtk_window_set_default_size(a->win, 1440, 900);
  g_signal_connect(a->win, "notify::is-active", G_CALLBACK(on_active_changed), a);

  GtkWidget *header = adw_header_bar_new();
  a->title = ADW_WINDOW_TITLE(adw_window_title_new("Constantinople", ""));
  adw_header_bar_set_title_widget(ADW_HEADER_BAR(header), GTK_WIDGET(a->title));
  GMenu *menu = g_menu_new();
  g_menu_append(menu, "_Preferences", "app.preferences");
  g_menu_append(menu, "_Copy Game Id", "app.copy-id");
  g_menu_append(menu, "_Save Game Log…", "app.save-log");
  g_menu_append(menu, "_Leave Game", "app.leave");
  g_menu_append(menu, "_About Constantinople", "app.about");
  GtkWidget *menu_button = gtk_menu_button_new();
  gtk_menu_button_set_icon_name(GTK_MENU_BUTTON(menu_button), "open-menu-symbolic");
  gtk_menu_button_set_menu_model(GTK_MENU_BUTTON(menu_button), G_MENU_MODEL(menu));
  gtk_menu_button_set_primary(GTK_MENU_BUTTON(menu_button), TRUE);
  gtk_widget_set_tooltip_text(menu_button, "Main Menu");
  g_object_unref(menu);
  adw_header_bar_pack_end(ADW_HEADER_BAR(header), menu_button);

  a->stack = ADW_VIEW_STACK(adw_view_stack_new());
  adw_view_stack_add_named(a->stack, build_connect_page(a), "connect");
  adw_view_stack_add_named(a->stack, build_lobby_page(a), "lobby");
  adw_view_stack_add_named(a->stack, build_game_page(a), "game");

  a->sidebar_button = gtk_toggle_button_new();
  gtk_button_set_icon_name(GTK_BUTTON(a->sidebar_button), "sidebar-show-right-symbolic");
  gtk_widget_set_tooltip_text(a->sidebar_button, "Show Sidebar");
  g_object_bind_property(a->split, "show-sidebar", a->sidebar_button, "active",
                         G_BINDING_BIDIRECTIONAL | G_BINDING_SYNC_CREATE);
  adw_header_bar_pack_end(ADW_HEADER_BAR(header), a->sidebar_button);

  a->toasts = ADW_TOAST_OVERLAY(adw_toast_overlay_new());
  adw_toast_overlay_set_child(a->toasts, GTK_WIDGET(a->stack));
  GtkWidget *tv = adw_toolbar_view_new();
  adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(tv), header);
  adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(tv), GTK_WIDGET(a->toasts));
  adw_application_window_set_content(ADW_APPLICATION_WINDOW(a->win), tv);

  reload_art(a);
  show_page(a, "connect");
  gtk_window_present(a->win);

  /* --game: rejoin a game we hold a seat in, or join it with --secret. */
  if (a->rejoin_game) {
    char *upper = g_ascii_strup(a->rejoin_game, -1);
    if (a->join_secret || g_key_file_has_key(a->config, "tokens", upper, NULL)) {
      if (a->join_secret)
        gtk_editable_set_text(a->secret_row, a->join_secret);
      start_join(a, upper, a->join_secret);
    }
    g_free(upper);
  }
}

static int
handle_local_options(GApplication *gapp, GVariantDict *opts, gpointer data)
{
  App *a = data;
  const char *s;
  if (g_variant_dict_lookup(opts, "assets", "^ay", &s)) {
    a->assets_override = g_canonicalize_filename(s, NULL);
    g_free((char *) s);
  }
  if (g_variant_dict_lookup(opts, "url", "&s", &s))
    a->url_override = g_strdup(s);
  if (g_variant_dict_lookup(opts, "game", "&s", &s))
    a->rejoin_game = g_strdup(s);
  if (g_variant_dict_lookup(opts, "secret", "&s", &s))
    a->join_secret = g_strdup(s);
  if (g_variant_dict_lookup(opts, "name", "&s", &s))
    a->name_override = g_strdup(s);
  return -1;
}

int
main(int argc, char **argv)
{
  App a = { 0 };
  a.you = -1;
  a.log_seq = -1;
  a.config = g_key_file_new();
  a.config_path = g_build_filename(g_get_user_config_dir(), "constantinople", "client.ini", NULL);
  g_key_file_load_from_file(a.config, a.config_path, G_KEY_FILE_KEEP_COMMENTS, NULL);

  CpNetCallbacks cb = { on_message, on_status };
  a.net = cp_net_new(&cb, &a);
  a.bot_path = find_bot();

  a.app = adw_application_new(APP_ID, G_APPLICATION_NON_UNIQUE);
  static const GOptionEntry entries[] = {
    { "url", 'u', 0, G_OPTION_ARG_STRING, NULL, "Server address", "URL" },
    { "game", 'g', 0, G_OPTION_ARG_STRING, NULL, "Join or rejoin this game", "ID" },
    { "secret", 's', 0, G_OPTION_ARG_STRING, NULL, "The game secret, to join --game", "SECRET" },
    { "name", 'n', 0, G_OPTION_ARG_STRING, NULL, "Your name", "NAME" },
    { "assets", 'a', 0, G_OPTION_ARG_FILENAME, NULL,
      "Folder with tile images (7.png, 07.svg, ...) for this session", "DIR" },
    { NULL },
  };
  g_application_add_main_option_entries(G_APPLICATION(a.app), entries);
  g_signal_connect(a.app, "handle-local-options", G_CALLBACK(handle_local_options), &a);
  g_signal_connect(a.app, "activate", G_CALLBACK(activate), &a);
  int status = g_application_run(G_APPLICATION(a.app), argc, argv);

  cp_net_free(a.net);
  cp_art_free(a.art);
  g_clear_pointer(&a.state, json_object_unref);
  g_clear_pointer(&a.prompt, json_object_unref);
  g_clear_pointer(&a.seats, json_array_unref);
  g_key_file_free(a.config);
  g_free(a.config_path);
  g_free(a.assets_override);
  g_free(a.url_override);
  g_free(a.rejoin_game);
  g_free(a.join_secret);
  g_free(a.name_override);
  g_free(a.game_id);
  g_free(a.game_url);
  g_free(a.game_secret);
  g_free(a.bot_path);
  g_object_unref(a.app);
  return status;
}
