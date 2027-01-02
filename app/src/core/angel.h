/* Angel Studios: a built-in addon for Angel Studios' free titles (angel.com/category/free).
   It is an ordinary addon of the app's list whose transport URL is "builtin://angel/manifest.json":
   core/net.c answers its requests inside the app (angel_serve), so the catalog rows, the title
   pages and the streams work with no server anywhere. Free films play from the film's public HLS
   link, free series from their free episodes' public HLS links (both from Angel's public API). */
#ifndef SB_ANGEL_H
#define SB_ANGEL_H
#include "cJSON.h"
#include <stddef.h>

/* the addon's entry for the addon list: {"transportUrl": "builtin://angel/manifest.json", "manifest": {...}} */
cJSON *angel_addon_entry(void);
/* one request of the built-in addon (url: "builtin://angel/..."): *body is malloc'd (NUL-terminated) and
   freed by the caller; *status is 200 (an answer, JSON) or 0 (no answer now: the free list or the API
   could not be reached; the app asks again later). Runs on a network worker thread (net.c's perform). */
void angel_serve(const char *url, unsigned char **body, size_t *len, int *status);
#endif
