/* The 5x4 board, drawn from the server's "state" object. */
#pragma once

#include "gtk/art.h"

#include <gtk/gtk.h>
#include <json-glib/json-glib.h>

G_BEGIN_DECLS

#define CP_TYPE_BOARD (cp_board_get_type())
G_DECLARE_FINAL_TYPE(CpBoard, cp_board, CP, BOARD, GtkWidget)

GtkWidget *cp_board_new(void);
/* state is the "state" object of a state message; you is your seat. */
void cp_board_set_state(CpBoard *board, JsonObject *state, int you);
/* The art is borrowed: keep it alive while the board uses it. */
void cp_board_set_art(CpBoard *board, CpArt *art);
/* Bit (1 << loc) for every location that can be clicked; selected is the
 * location whose options are shown, or 0. */
void cp_board_set_highlight(CpBoard *board, guint32 choosable, int selected);

void cp_player_color(int seat, GdkRGBA *color);

/* Signal "location-activated" (int loc): a highlighted tile was clicked. */

G_END_DECLS
