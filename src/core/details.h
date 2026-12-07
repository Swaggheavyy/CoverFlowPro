/* details.h - 1.5.0: Game Settings > About This Game: a short description of
 * the game from Wikipedia (its search, then the page's summary), kept on the
 * hard drive after the first look-up.
 *
 *   search   https://en.wikipedia.org/w/api.php?action=query&list=search
 *            &srsearch=<name> video game <console>&srlimit=5&format=json&srprop=
 *   summary  https://en.wikipedia.org/api/rest_v1/page/summary/<Page_title>
 * The text is Wikipedia's (CC BY-SA): the card says where it comes from. */
#ifndef SF_DETAILS_H
#define SF_DETAILS_H

#include <stddef.h>
#include <stdint.h>

#define DETAILS_TEXT_MAX 1400
#define DETAILS_URL_MAX  512
#define DETAILS_DIR_NAME "about"     /* under APP_DATA_DIR: <key>.txt */

typedef struct {
    char page[160];                  /* Wikipedia's page title */
    char desc[128];                  /* its one-line description ("2002 video game") */
    char text[DETAILS_TEXT_MAX];     /* the summary */
} Details;

/* the search for a game's page: its name, "video game" and its console */
int  details_search_url(const char *title, int plat, char *out, size_t cap);
/* the first result that is a page about one game (no "List of", series,
 * characters, franchise...). 0 = found */
int  details_pick(const char *json, size_t len, char *page, size_t cap);
int  details_summary_url(const char *page, char *out, size_t cap);
/* the summary's title, description and text; 0 = it is about a video game */
int  details_parse_summary(const char *json, size_t len, Details *d);
/* the first "key": "..." string in json, its escapes decoded (UTF-8). 0 = found */
int  details_json_str(const char *json, size_t len, const char *key, char *out, size_t cap);
/* the cache file: page, description and text on three lines */
size_t details_format(const Details *d, char *buf, size_t cap);
int  details_parse_cache(const char *buf, size_t len, Details *d);   /* 0 = read */

#endif
