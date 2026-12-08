/* A simple bot strategy that works only from the options of a prompt, so it
 * can be used both in-process (tests) and over the network (bot client). */
#pragma once

#include <glib.h>

G_BEGIN_DECLS

/* kinds[i] and values[i] describe option i.  Returns the chosen index. */
int bot_choose(GRand *rng, int n, const char *const *kinds, const int *values);

G_END_DECLS
