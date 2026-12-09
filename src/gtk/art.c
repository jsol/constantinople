#include "gtk/art.h"

#include <stdlib.h>
#include <string.h>

#define NLOC 20

struct CpArt {
  GdkTexture *tex[NLOC + 1];
  int custom;
};

static const char *const exts[] = { ".png", ".jpg", ".jpeg", ".webp", ".svg" };

static gboolean
has_image_ext(const char *name)
{
  char *lower = g_ascii_strdown(name, -1);
  gboolean ok = FALSE;
  for (gsize i = 0; i < G_N_ELEMENTS(exts); i++)
    if (g_str_has_suffix(lower, exts[i]))
      ok = TRUE;
  g_free(lower);
  return ok;
}

/* The location number a file name starts with, or 0. */
static int
leading_number(const char *name)
{
  if (!g_ascii_isdigit(name[0]))
    return 0;
  char *end;
  long v = strtol(name, &end, 10);
  if (*end != '.' && *end != '-' && *end != '_' && *end != ' ')
    return 0;
  return v >= 1 && v <= NLOC ? (int) v : 0;
}

static void
load_custom(CpArt *art, const char *dir)
{
  GDir *d = g_dir_open(dir, 0, NULL);
  if (!d)
    return;
  const char *name;
  while ((name = g_dir_read_name(d))) {
    int loc = leading_number(name);
    if (!loc || art->tex[loc] || !has_image_ext(name))
      continue;
    char *path = g_build_filename(dir, name, NULL);
    GError *err = NULL;
    GdkTexture *t = gdk_texture_new_from_filename(path, &err);
    if (t) {
      art->tex[loc] = t;
      art->custom++;
    } else {
      g_warning("Cannot load %s: %s", path, err->message);
      g_error_free(err);
    }
    g_free(path);
  }
  g_dir_close(d);
}

CpArt *
cp_art_new(const char *custom_dir)
{
  CpArt *art = g_new0(CpArt, 1);
  if (custom_dir && *custom_dir)
    load_custom(art, custom_dir);
  for (int loc = 1; loc <= NLOC; loc++) {
    if (art->tex[loc])
      continue;
    char *path = g_strdup_printf("/io/github/jsol/Constantinopel/locations/%02d.svg", loc);
    art->tex[loc] = gdk_texture_new_from_resource(path);
    g_free(path);
  }
  return art;
}

void
cp_art_free(CpArt *art)
{
  if (!art)
    return;
  for (int i = 0; i <= NLOC; i++)
    g_clear_object(&art->tex[i]);
  g_free(art);
}

GdkTexture *
cp_art_location(CpArt *art, int loc)
{
  return art && loc >= 1 && loc <= NLOC ? art->tex[loc] : NULL;
}

int
cp_art_custom_count(CpArt *art)
{
  return art ? art->custom : 0;
}
