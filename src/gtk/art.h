/* Tile art: the built-in illustrations, or images from a folder. */
#pragma once

#include <gtk/gtk.h>

G_BEGIN_DECLS

typedef struct CpArt CpArt;

/* custom_dir may be NULL.  Files there are named after the location number:
 * 7.png, 07.png or 07-fountain.svg (png, jpg, jpeg, webp or svg).  Locations
 * without a file there use the built-in art. */
CpArt *cp_art_new(const char *custom_dir);
void cp_art_free(CpArt *art);
/* Returns a borrowed texture, or NULL. */
GdkTexture *cp_art_location(CpArt *art, int loc);
/* How many locations come from the custom folder. */
int cp_art_custom_count(CpArt *art);

G_END_DECLS
