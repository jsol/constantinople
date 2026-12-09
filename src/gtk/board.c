#include "gtk/board.h"

#include <adwaita.h>

#define COLS 5
#define ROWS 4
#define NLOC 20
#define GAP 8.0
#define TILE_RATIO 0.86 /* height / width */
#define ART_PART 0.58   /* of the tile's height */

struct _CpBoard {
  GtkWidget parent;
  JsonObject *state;
  int you;
  CpArt *art;
  guint32 choosable;
  int selected;
  /* Layout of the last snapshot. */
  double x0, y0, tw, th;
};

G_DEFINE_FINAL_TYPE(CpBoard, cp_board, GTK_TYPE_WIDGET)

enum { SIGNAL_ACTIVATED, N_SIGNALS };
static guint signals[N_SIGNALS];

void
cp_player_color(int seat, GdkRGBA *color)
{
  static const char *const colors[] = {
    "#e07b24", "#9a5cd0", "#1fb39a", "#e0508f", "#7d93b8",
  };
  gdk_rgba_parse(color, colors[((seat % 5) + 5) % 5]);
}

static void
rgba(GdkRGBA *c, const char *spec)
{
  gdk_rgba_parse(c, spec);
}

/* ------------------------------------------------------------------ */
/* State helpers                                                        */

static int
board_loc(CpBoard *b, int cell)
{
  JsonArray *a = json_object_get_array_member(b->state, "board");
  return a && cell < (int) json_array_get_length(a) ? json_array_get_int_element(a, cell) : 0;
}

static JsonObject *
location_info(CpBoard *b, int loc)
{
  JsonArray *a = json_object_get_array_member(b->state, "locations");
  if (!a || loc < 0 || loc >= (int) json_array_get_length(a))
    return NULL;
  return json_array_get_object_element(a, loc);
}

static const char *
member_str(JsonObject *o, const char *name)
{
  return o ? json_object_get_string_member_with_default(o, name, "") : "";
}

static JsonArray *
array(CpBoard *b, const char *name)
{
  return json_object_get_array_member(b->state, name);
}

/* ------------------------------------------------------------------ */
/* Layout                                                               */

static void
layout(CpBoard *b, double w, double h)
{
  double tw = (w - GAP * (COLS + 1)) / COLS;
  double th = tw * TILE_RATIO;
  if (th * ROWS + GAP * (ROWS + 1) > h) {
    th = (h - GAP * (ROWS + 1)) / ROWS;
    tw = th / TILE_RATIO;
  }
  b->tw = MAX(tw, 1);
  b->th = MAX(th, 1);
  b->x0 = (w - (b->tw * COLS + GAP * (COLS - 1))) / 2;
  b->y0 = GAP; /* top-aligned: the sidebar starts at the top too */
}

static graphene_rect_t
cell_rect(CpBoard *b, int cell)
{
  graphene_rect_t r;
  graphene_rect_init(&r, b->x0 + (cell % COLS) * (b->tw + GAP),
                     b->y0 + (cell / COLS) * (b->th + GAP), b->tw, b->th);
  return r;
}

static int
cell_at(CpBoard *b, double x, double y)
{
  for (int c = 0; c < NLOC; c++) {
    graphene_rect_t r = cell_rect(b, c);
    graphene_point_t p = GRAPHENE_POINT_INIT(x, y);
    if (graphene_rect_contains_point(&r, &p))
      return c;
  }
  return -1;
}

/* ------------------------------------------------------------------ */
/* Drawing helpers                                                      */

static void
fill_round(GtkSnapshot *s, const graphene_rect_t *r, double radius, const GdkRGBA *c)
{
  GskRoundedRect rr;
  gsk_rounded_rect_init_from_rect(&rr, r, radius);
  gtk_snapshot_push_rounded_clip(s, &rr);
  gtk_snapshot_append_color(s, c, r);
  gtk_snapshot_pop(s);
}

static void
border_round(GtkSnapshot *s, const graphene_rect_t *r, double radius, double width,
             const GdkRGBA *c)
{
  GskRoundedRect rr;
  gsk_rounded_rect_init_from_rect(&rr, r, radius);
  float w[4] = { width, width, width, width };
  GdkRGBA cs[4] = { *c, *c, *c, *c };
  gtk_snapshot_append_border(s, &rr, w, cs);
}

static double
text(CpBoard *b, GtkSnapshot *s, const char *str, double x, double y, double width,
     double size, gboolean bold, int lines, const GdkRGBA *c, gboolean center)
{
  PangoLayout *l = gtk_widget_create_pango_layout(GTK_WIDGET(b), str);
  PangoFontDescription *fd = pango_font_description_new();
  pango_font_description_set_family(fd, "Sans");
  pango_font_description_set_absolute_size(fd, size * PANGO_SCALE);
  pango_font_description_set_weight(fd, bold ? PANGO_WEIGHT_BOLD : PANGO_WEIGHT_NORMAL);
  pango_layout_set_font_description(l, fd);
  pango_font_description_free(fd);
  if (width > 0) {
    pango_layout_set_width(l, width * PANGO_SCALE);
    pango_layout_set_wrap(l, PANGO_WRAP_WORD_CHAR);
    pango_layout_set_ellipsize(l, PANGO_ELLIPSIZE_END);
    pango_layout_set_height(l, -lines);
  }
  if (center)
    pango_layout_set_alignment(l, PANGO_ALIGN_CENTER);
  int pw, ph;
  pango_layout_get_pixel_size(l, &pw, &ph);
  gtk_snapshot_save(s);
  gtk_snapshot_translate(s, &GRAPHENE_POINT_INIT(x, y));
  gtk_snapshot_append_layout(s, l, c);
  gtk_snapshot_restore(s);
  g_object_unref(l);
  return ph;
}

static void
draw_texture_cover(GtkSnapshot *s, GdkTexture *t, const graphene_rect_t *area)
{
  double tw = gdk_texture_get_width(t), th = gdk_texture_get_height(t);
  double scale = MAX(area->size.width / tw, area->size.height / th);
  double w = tw * scale, h = th * scale;
  graphene_rect_t r;
  graphene_rect_init(&r, area->origin.x + (area->size.width - w) / 2,
                     area->origin.y + (area->size.height - h) / 2, w, h);
  gtk_snapshot_push_clip(s, area);
  gtk_snapshot_append_scaled_texture(s, t, GSK_SCALING_FILTER_TRILINEAR, &r);
  gtk_snapshot_pop(s);
}

/* ------------------------------------------------------------------ */
/* Tokens                                                               */

typedef struct {
  GtkSnapshot *s;
  CpBoard *b;
  double x, y, size; /* cursor, row baseline (top), token size */
  double right;      /* wrap limit */
  double left;
} Tokens;

static void
tok_advance(Tokens *t, double w)
{
  t->x += w + t->size * 0.2;
}

static void
tok_room(Tokens *t, double w)
{
  if (t->x + w > t->right) {
    t->x = t->left;
    t->y -= t->size * 1.15;
  }
}

static void
tok_merchant(Tokens *t, int seat, int held)
{
  double d = t->size;
  tok_room(t, d);
  graphene_rect_t r = GRAPHENE_RECT_INIT(t->x, t->y, d, d);
  GdkRGBA c, white;
  cp_player_color(seat, &c);
  rgba(&white, "#ffffff");
  fill_round(t->s, &r, d / 2, &c);
  border_round(t->s, &r, d / 2, MAX(1.5, d * 0.09), &white);
  char num[8];
  g_snprintf(num, sizeof num, "%d", held);
  text(t->b, t->s, num, t->x, t->y + d * 0.18, d, d * 0.55, TRUE, 1, &white, TRUE);
  tok_advance(t, d);
}

static void
tok_assistant(Tokens *t, int owner, gboolean shared)
{
  double d = t->size * 0.62;
  tok_room(t, d);
  graphene_rect_t r = GRAPHENE_RECT_INIT(t->x, t->y + (t->size - d) / 2, d, d);
  GdkRGBA c, edge;
  cp_player_color(owner, &c);
  rgba(&edge, shared ? "#ffffff" : "rgba(0,0,0,0.5)");
  fill_round(t->s, &r, d * 0.15, &c);
  border_round(t->s, &r, d * 0.15, shared ? 2 : 1, &edge);
  tok_advance(t, d);
}

static void
tok_cousin(Tokens *t, int seat)
{
  double d = t->size * 0.6;
  tok_room(t, t->size * 0.85);
  GdkRGBA c;
  cp_player_color(seat, &c);
  gtk_snapshot_save(t->s);
  gtk_snapshot_translate(t->s, &GRAPHENE_POINT_INIT(t->x + t->size * 0.42,
                                                    t->y + t->size / 2));
  gtk_snapshot_rotate(t->s, 45);
  graphene_rect_t r = GRAPHENE_RECT_INIT(-d / 2, -d / 2, d, d);
  border_round(t->s, &r, 1, MAX(2, d * 0.22), &c);
  gtk_snapshot_restore(t->s);
  tok_advance(t, t->size * 0.85);
}

static void
tok_encounter(Tokens *t, const char *name)
{
  const char *label = g_str_has_prefix(name, "Gov") ? "Gov"
                    : g_str_has_prefix(name, "Smug") ? "Smug"
                                                     : "Cof";
  double w = t->size * 1.6, h = t->size * 0.8;
  tok_room(t, w);
  graphene_rect_t r = GRAPHENE_RECT_INIT(t->x, t->y + (t->size - h) / 2, w, h);
  GdkRGBA bg, fg;
  rgba(&bg, "#3b2f1e");
  rgba(&fg, "#f5e9cc");
  fill_round(t->s, &r, h * 0.25, &bg);
  text(t->b, t->s, label, t->x, r.origin.y + h * 0.12, w, h * 0.62, TRUE, 1, &fg, TRUE);
  tok_advance(t, w);
}

static void
draw_tokens(CpBoard *b, GtkSnapshot *s, int loc, const graphene_rect_t *art)
{
  Tokens t = { s, b, 0, 0, MAX(10, b->th * 0.13), 0, 0 };
  t.left = art->origin.x + b->tw * 0.04;
  t.right = art->origin.x + art->size.width - b->tw * 0.04;
  t.x = t.left;
  t.y = art->origin.y + art->size.height - t.size - b->th * 0.03;

  /* A soft shade behind the tokens so they show on any art. */
  gboolean any = FALSE;
  JsonArray *players = array(b, "players");
  JsonArray *assistants = array(b, "assistants");
  JsonArray *encounters = array(b, "encounters");
  for (guint i = 0; players && i < json_array_get_length(players); i++) {
    JsonObject *p = json_array_get_object_element(players, i);
    if (json_object_get_int_member(p, "merchant") == loc ||
        json_object_get_int_member(p, "cousin") == loc)
      any = TRUE;
  }
  for (guint i = 0; assistants && i < json_array_get_length(assistants); i++)
    if (json_object_get_int_member(json_array_get_object_element(assistants, i), "loc") == loc)
      any = TRUE;
  for (guint i = 0; encounters && i < json_array_get_length(encounters); i++)
    if (json_object_get_int_member(json_array_get_object_element(encounters, i), "loc") == loc)
      any = TRUE;
  if (!any)
    return;
  GdkRGBA shade;
  rgba(&shade, "rgba(20,16,10,0.35)");
  graphene_rect_t sr = GRAPHENE_RECT_INIT(art->origin.x, t.y - t.size * 0.25,
                                          art->size.width,
                                          art->origin.y + art->size.height - t.y + t.size * 0.25);
  gtk_snapshot_append_color(s, &shade, &sr);

  for (guint i = 0; players && i < json_array_get_length(players); i++) {
    JsonObject *p = json_array_get_object_element(players, i);
    if (json_object_get_int_member(p, "merchant") == loc)
      tok_merchant(&t, i, json_object_get_int_member(p, "assistants_held"));
  }
  for (guint i = 0; assistants && i < json_array_get_length(assistants); i++) {
    JsonObject *a = json_array_get_object_element(assistants, i);
    if (json_object_get_int_member(a, "loc") == loc)
      tok_assistant(&t, json_object_get_int_member(a, "owner"),
                    json_object_get_boolean_member_with_default(a, "shared", FALSE));
  }
  for (guint i = 0; players && i < json_array_get_length(players); i++) {
    JsonObject *p = json_array_get_object_element(players, i);
    if (json_object_get_int_member(p, "cousin") == loc)
      tok_cousin(&t, i);
  }
  for (guint i = 0; encounters && i < json_array_get_length(encounters); i++) {
    JsonObject *e = json_array_get_object_element(encounters, i);
    if (json_object_get_int_member(e, "loc") == loc)
      tok_encounter(&t, member_str(e, "name"));
  }
}

/* ------------------------------------------------------------------ */

static void
draw_tile(CpBoard *b, GtkSnapshot *s, int cell)
{
  int loc = board_loc(b, cell);
  JsonObject *info = location_info(b, loc);
  graphene_rect_t r = cell_rect(b, cell);
  double radius = b->tw * 0.05;
  GskRoundedRect rr;
  gsk_rounded_rect_init_from_rect(&rr, &r, radius);

  GdkRGBA parchment, ink, status, badge, badge_text;
  rgba(&parchment, "#efe2c4");
  rgba(&ink, "#2b2418");
  rgba(&status, "#7a3b12");
  rgba(&badge, "rgba(43,36,24,0.85)");
  rgba(&badge_text, "#efe2c4");

  gtk_snapshot_push_rounded_clip(s, &rr);
  gtk_snapshot_append_color(s, &parchment, &r);
  graphene_rect_t art = GRAPHENE_RECT_INIT(r.origin.x, r.origin.y, r.size.width,
                                           r.size.height * ART_PART);
  GdkTexture *tex = cp_art_location(b->art, loc);
  if (tex)
    draw_texture_cover(s, tex, &art);
  draw_tokens(b, s, loc, &art);

  double pad = b->tw * 0.045;
  double y = art.origin.y + art.size.height + b->th * 0.03;
  y += text(b, s, member_str(info, "name"), r.origin.x + pad, y, r.size.width - 2 * pad,
            b->th * 0.082, TRUE, 1, &ink, FALSE);
  const char *st = member_str(info, "status");
  if (*st)
    text(b, s, st, r.origin.x + pad, y + b->th * 0.01, r.size.width - 2 * pad,
         b->th * 0.062, FALSE, 2, &status, FALSE);
  else
    text(b, s, member_str(info, "text"), r.origin.x + pad, y + b->th * 0.01,
         r.size.width - 2 * pad, b->th * 0.06, FALSE, 2, &ink, FALSE);

  /* Number badge. */
  double d = b->th * 0.14;
  graphene_rect_t br = GRAPHENE_RECT_INIT(r.origin.x + r.size.width - d - pad * 0.6,
                                          r.origin.y + pad * 0.6, d, d);
  fill_round(s, &br, d / 2, &badge);
  char num[8];
  g_snprintf(num, sizeof num, "%d", loc);
  text(b, s, num, br.origin.x, br.origin.y + d * 0.2, d, d * 0.5, TRUE, 1, &badge_text, TRUE);
  gtk_snapshot_pop(s);

  /* Highlights. */
  JsonArray *players = array(b, "players");
  if (b->you >= 0 && players && b->you < (int) json_array_get_length(players)) {
    JsonObject *me = json_array_get_object_element(players, b->you);
    if (json_object_get_int_member(me, "merchant") == loc) {
      GdkRGBA gold;
      rgba(&gold, "#e0a82e");
      border_round(s, &r, radius, 3, &gold);
    }
  }
  if (b->choosable & (1u << loc)) {
    AdwStyleManager *sm = adw_style_manager_get_default();
    GdkRGBA *accent = adw_style_manager_get_accent_color_rgba(sm);
    GdkRGBA white;
    rgba(&white, "#ffffff");
    graphene_rect_t outer;
    graphene_rect_inset_r(&r, -3, -3, &outer);
    border_round(s, &outer, radius + 3, loc == b->selected ? 5 : 4,
                 loc == b->selected ? &white : accent);
    gdk_rgba_free(accent);
  } else if (b->choosable) {
    GdkRGBA dim;
    rgba(&dim, "rgba(0,0,0,0.25)");
    fill_round(s, &r, radius, &dim);
  }
}

static void
draw_barriers(CpBoard *b, GtkSnapshot *s)
{
  JsonArray *bars = array(b, "barriers");
  for (guint i = 0; bars && i < json_array_get_length(bars); i++) {
    JsonObject *o = json_array_get_object_element(bars, i);
    int la = json_object_get_int_member(o, "a"), lb = json_object_get_int_member(o, "b");
    int ca = -1, cb = -1;
    for (int c = 0; c < NLOC; c++) {
      if (board_loc(b, c) == la)
        ca = c;
      if (board_loc(b, c) == lb)
        cb = c;
    }
    if (ca < 0 || cb < 0)
      continue;
    if (ca > cb) {
      int t = ca;
      ca = cb;
      cb = t;
    }
    graphene_rect_t ra = cell_rect(b, ca), bar;
    double thick = GAP * 0.9;
    if (cb == ca + 1)
      graphene_rect_init(&bar, ra.origin.x + ra.size.width + (GAP - thick) / 2,
                         ra.origin.y + ra.size.height * 0.05, thick, ra.size.height * 0.9);
    else
      graphene_rect_init(&bar, ra.origin.x + ra.size.width * 0.05,
                         ra.origin.y + ra.size.height + (GAP - thick) / 2,
                         ra.size.width * 0.9, thick);
    GdkRGBA c, edge;
    cp_player_color(json_object_get_int_member(o, "owner"), &c);
    rgba(&edge, "#1b1b1b");
    graphene_rect_t outer;
    graphene_rect_inset_r(&bar, -1.5, -1.5, &outer);
    fill_round(s, &outer, 3, &edge);
    fill_round(s, &bar, 2, &c);
  }
}

static void
cp_board_snapshot(GtkWidget *w, GtkSnapshot *s)
{
  CpBoard *b = CP_BOARD(w);
  if (!b->state)
    return;
  layout(b, gtk_widget_get_width(w), gtk_widget_get_height(w));
  GdkRGBA table;
  rgba(&table, "#3a2f22");
  graphene_rect_t bg = GRAPHENE_RECT_INIT(b->x0 - GAP, b->y0 - GAP,
                                          b->tw * COLS + GAP * (COLS + 1),
                                          b->th * ROWS + GAP * (ROWS + 1));
  fill_round(s, &bg, 12, &table);
  for (int c = 0; c < NLOC; c++)
    draw_tile(b, s, c);
  draw_barriers(b, s);
}

static void
cp_board_measure(GtkWidget *w, GtkOrientation o, int for_size, int *min, int *nat,
                 int *min_base, int *nat_base)
{
  if (o == GTK_ORIENTATION_HORIZONTAL) {
    *min = 520;
    *nat = 1000;
  } else {
    *min = 380;
    *nat = 720;
  }
}

/* ------------------------------------------------------------------ */
/* Input                                                                */

static void
on_pressed(GtkGestureClick *g, int n, double x, double y, gpointer data)
{
  CpBoard *b = data;
  if (!b->state)
    return;
  int cell = cell_at(b, x, y);
  if (cell < 0)
    return;
  int loc = board_loc(b, cell);
  if (b->choosable & (1u << loc))
    g_signal_emit(b, signals[SIGNAL_ACTIVATED], 0, loc);
}

static void
on_motion(GtkEventControllerMotion *m, double x, double y, gpointer data)
{
  CpBoard *b = data;
  int cell = b->state ? cell_at(b, x, y) : -1;
  gboolean hot = cell >= 0 && (b->choosable & (1u << board_loc(b, cell)));
  gtk_widget_set_cursor_from_name(GTK_WIDGET(b), hot ? "pointer" : NULL);
}

static gboolean
on_query_tooltip(GtkWidget *w, int x, int y, gboolean keyboard, GtkTooltip *tip,
                 gpointer data)
{
  CpBoard *b = CP_BOARD(w);
  if (!b->state)
    return FALSE;
  int cell = cell_at(b, x, y);
  if (cell < 0)
    return FALSE;
  int loc = board_loc(b, cell);
  JsonObject *info = location_info(b, loc);
  GString *s = g_string_new(NULL);
  char *name = g_markup_escape_text(member_str(info, "name"), -1);
  char *desc = g_markup_escape_text(member_str(info, "text"), -1);
  g_string_append_printf(s, "<b>%s (%d)</b>\n%s", name, loc, desc);
  if (*member_str(info, "status")) {
    char *st = g_markup_escape_text(member_str(info, "status"), -1);
    g_string_append_printf(s, "\n<i>%s</i>", st);
    g_free(st);
  }
  JsonArray *players = array(b, "players");
  for (guint i = 0; players && i < json_array_get_length(players); i++) {
    JsonObject *p = json_array_get_object_element(players, i);
    char *pn = g_markup_escape_text(member_str(p, "name"), -1);
    if (json_object_get_int_member(p, "merchant") == loc)
      g_string_append_printf(s, "\n%s's merchant (%d assistants)", pn,
                             (int) json_object_get_int_member(p, "assistants_held"));
    if (json_object_get_int_member(p, "cousin") == loc)
      g_string_append_printf(s, "\n%s's cousin", pn);
    g_free(pn);
  }
  JsonArray *encounters = array(b, "encounters");
  for (guint i = 0; encounters && i < json_array_get_length(encounters); i++) {
    JsonObject *e = json_array_get_object_element(encounters, i);
    if (json_object_get_int_member(e, "loc") == loc)
      g_string_append_printf(s, "\nThe %s is here", member_str(e, "name"));
  }
  gtk_tooltip_set_markup(tip, s->str);
  g_string_free(s, TRUE);
  g_free(name);
  g_free(desc);
  return TRUE;
}

static void
cp_board_dispose(GObject *o)
{
  CpBoard *b = CP_BOARD(o);
  g_clear_pointer(&b->state, json_object_unref);
  G_OBJECT_CLASS(cp_board_parent_class)->dispose(o);
}

static void
cp_board_class_init(CpBoardClass *klass)
{
  GObjectClass *oc = G_OBJECT_CLASS(klass);
  GtkWidgetClass *wc = GTK_WIDGET_CLASS(klass);
  oc->dispose = cp_board_dispose;
  wc->snapshot = cp_board_snapshot;
  wc->measure = cp_board_measure;
  signals[SIGNAL_ACTIVATED] =
    g_signal_new("location-activated", G_TYPE_FROM_CLASS(klass), G_SIGNAL_RUN_LAST,
                 0, NULL, NULL, NULL, G_TYPE_NONE, 1, G_TYPE_INT);
  gtk_widget_class_set_css_name(wc, "cp-board");
}

static void
cp_board_init(CpBoard *b)
{
  b->you = -1;
  GtkGesture *click = gtk_gesture_click_new();
  g_signal_connect(click, "pressed", G_CALLBACK(on_pressed), b);
  gtk_widget_add_controller(GTK_WIDGET(b), GTK_EVENT_CONTROLLER(click));
  GtkEventController *motion = gtk_event_controller_motion_new();
  g_signal_connect(motion, "motion", G_CALLBACK(on_motion), b);
  gtk_widget_add_controller(GTK_WIDGET(b), motion);
  gtk_widget_set_has_tooltip(GTK_WIDGET(b), TRUE);
  g_signal_connect(b, "query-tooltip", G_CALLBACK(on_query_tooltip), NULL);
  gtk_widget_set_hexpand(GTK_WIDGET(b), TRUE);
  gtk_widget_set_vexpand(GTK_WIDGET(b), TRUE);
  g_signal_connect_object(adw_style_manager_get_default(), "notify::accent-color",
                          G_CALLBACK(gtk_widget_queue_draw), b, G_CONNECT_SWAPPED);
}

GtkWidget *
cp_board_new(void)
{
  return g_object_new(CP_TYPE_BOARD, NULL);
}

void
cp_board_set_state(CpBoard *b, JsonObject *state, int you)
{
  if (state)
    json_object_ref(state);
  g_clear_pointer(&b->state, json_object_unref);
  b->state = state;
  b->you = you;
  gtk_widget_queue_draw(GTK_WIDGET(b));
}

void
cp_board_set_art(CpBoard *b, CpArt *art)
{
  b->art = art;
  gtk_widget_queue_draw(GTK_WIDGET(b));
}

void
cp_board_set_highlight(CpBoard *b, guint32 choosable, int selected)
{
  b->choosable = choosable;
  b->selected = selected;
  gtk_widget_queue_draw(GTK_WIDGET(b));
}
