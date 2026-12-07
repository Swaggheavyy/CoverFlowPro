/* details.c - 1.5.0: About This Game (see details.h). */
#include "details.h"
#include "layout.h"     /* PLAT_* */
#include "util.h"
#include <stdio.h>
#include <string.h>

/* percent-encoding for a query string or a path piece: letters, digits and
 * -_.~ as they are, spaces as `space` ('+' in a query, '_' in a page path) */
static int enc(const char *in, char space, char *out, size_t cap)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t o = 0;
    for (; *in; in++) {
        unsigned char c = (unsigned char)*in;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            if (o + 1 >= cap) return -1;
            out[o++] = (char)c;
        } else if (c == ' ') {
            if (o + 1 >= cap) return -1;
            out[o++] = space;
        } else {
            if (o + 3 >= cap) return -1;
            out[o++] = '%'; out[o++] = hex[c >> 4]; out[o++] = hex[c & 15];
        }
    }
    out[o] = '\0';
    return 0;
}

int details_search_url(const char *title, int plat, char *out, size_t cap)
{
    static const char *const con[3] = { "PlayStation", "PlayStation 2", "PlayStation 3" };
    char q[256], e[640];
    snprintf(q, sizeof(q), "%s video game %s", title ? title : "", con[plat >= 0 && plat < 3 ? plat : 2]);
    if (enc(q, '+', e, sizeof(e)) != 0) return -1;
    return snprintf(out, cap, "https://en.wikipedia.org/w/api.php?action=query&list=search&srsearch=%s&srlimit=5&format=json&srprop=", e)
           < (int)cap ? 0 : -1;
}

int details_summary_url(const char *page, char *out, size_t cap)
{
    char e[480];
    if (!page || !page[0] || enc(page, '_', e, sizeof(e)) != 0) return -1;
    return snprintf(out, cap, "https://en.wikipedia.org/api/rest_v1/page/summary/%s", e) < (int)cap ? 0 : -1;
}

static void put_utf8(char *out, size_t cap, size_t *o, uint32_t cp)
{
    char b[4];
    int n, i;
    if (cp < 0x80) { b[0] = (char)cp; n = 1; }
    else if (cp < 0x800) { b[0] = (char)(0xC0 | (cp >> 6)); b[1] = (char)(0x80 | (cp & 63)); n = 2; }
    else if (cp < 0x10000) { b[0] = (char)(0xE0 | (cp >> 12)); b[1] = (char)(0x80 | ((cp >> 6) & 63)); b[2] = (char)(0x80 | (cp & 63)); n = 3; }
    else { b[0] = (char)(0xF0 | (cp >> 18)); b[1] = (char)(0x80 | ((cp >> 12) & 63)); b[2] = (char)(0x80 | ((cp >> 6) & 63));
           b[3] = (char)(0x80 | (cp & 63)); n = 4; }
    if (*o + (size_t)n >= cap) return;
    for (i = 0; i < n; i++) out[(*o)++] = b[i];
}

static int hexv(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

static uint32_t hex4(const char *p)
{
    uint32_t v = 0;
    int i;
    for (i = 0; i < 4; i++) { int h = hexv((unsigned char)p[i]); if (h < 0) return 0xFFFFFFFFu; v = v * 16u + (uint32_t)h; }
    return v;
}

/* decode the JSON string starting after its opening quote at p; returns
 * where it ended (after the closing quote), or NULL */
static const char *json_decode(const char *p, const char *end, char *out, size_t cap)
{
    size_t o = 0;
    while (p < end && *p != '"') {
        if (*p == '\\' && p + 1 < end) {
            char c = p[1];
            p += 2;
            switch (c) {
            case 'n': case 'r': case 't': if (o + 1 < cap) out[o++] = ' '; break;
            case 'b': case 'f': break;
            case 'u': {
                uint32_t cp = p + 4 <= end ? hex4(p) : 0xFFFFFFFFu;
                if (cp == 0xFFFFFFFFu) break;
                p += 4;
                if (cp >= 0xD800 && cp < 0xDC00 && p + 6 <= end && p[0] == '\\' && p[1] == 'u') {   /* a surrogate pair */
                    uint32_t lo = hex4(p + 2);
                    if (lo >= 0xDC00 && lo < 0xE000) { cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00); p += 6; }
                }
                put_utf8(out, cap, &o, cp);
                break;
            }
            default: if (o + 1 < cap) out[o++] = c; break;   /* \" \\ \/ */
            }
            continue;
        }
        if (o + 1 < cap) out[o++] = *p;
        p++;
    }
    out[o] = '\0';
    return p < end ? p + 1 : NULL;
}

/* the next "key": "..." from p (start: the whole text); returns after it,
 * NULL when none */
static const char *json_next(const char *start, const char *p, const char *end, const char *key, char *out, size_t cap)
{
    size_t kl = strlen(key);
    while (p && p < end) {
        const char *q = strstr(p, key), *v;
        if (!q || q + kl >= end) return NULL;
        p = q + kl;
        if (q > start && q[-1] == '"' && q[kl] == '"') {
            v = q + kl + 1;
            while (v < end && (*v == ' ' || *v == ':')) v++;
            if (v < end && *v == '"') return json_decode(v + 1, end, out, cap);
        }
    }
    return NULL;
}

int details_json_str(const char *json, size_t len, const char *key, char *out, size_t cap)
{
    if (out && cap) out[0] = '\0';
    if (!json || !key) return -1;
    return json_next(json, json, json + len, key, out, cap) ? 0 : -1;
}

static int has_i(const char *s, const char *needle)
{
    size_t n = strlen(needle);
    for (; *s; s++) if (sf_strnicmp(s, needle, n) == 0) return 1;
    return 0;
}

int details_pick(const char *json, size_t len, char *page, size_t cap)
{
    const char *end = json + len, *p;
    static const char *const bad[] = { "List of", "(character", "series)", "(franchise)", "(series", "characters)", "(soundtrack" };
    if (!json || !page || cap == 0) return -1;
    page[0] = '\0';
    p = strstr(json, "\"search\"");
    if (!p) return -1;
    while (p && p < end) {
        char t[160];
        size_t k;
        int ok = 1;
        p = json_next(json, p, end, "title", t, sizeof(t));
        if (!p) break;
        for (k = 0; k < sizeof(bad) / sizeof(bad[0]); k++) if (has_i(t, bad[k])) ok = 0;
        if (ok && t[0]) { sf_strlcpy(page, t, cap); return 0; }
    }
    return -1;
}

int details_parse_summary(const char *json, size_t len, Details *d)
{
    memset(d, 0, sizeof(*d));
    if (!json) return -1;
    details_json_str(json, len, "title", d->page, sizeof(d->page));
    details_json_str(json, len, "description", d->desc, sizeof(d->desc));
    if (details_json_str(json, len, "extract", d->text, sizeof(d->text)) != 0 || !d->text[0]) return -1;
    /* only a page about a game (not a film or a book of the same name) */
    if (!has_i(d->desc, "game") && !has_i(d->text, "video game")) return -1;
    return 0;
}

size_t details_format(const Details *d, char *buf, size_t cap)
{
    int n = snprintf(buf, cap, "%s\n%s\n%s\n", d->page, d->desc, d->text);
    return n < 0 ? 0 : (size_t)n < cap ? (size_t)n : cap - 1;
}

int details_parse_cache(const char *buf, size_t len, Details *d)
{
    const char *p = buf, *end = buf + len, *nl;
    char *fields[3];
    size_t caps[3], i;
    memset(d, 0, sizeof(*d));
    fields[0] = d->page; fields[1] = d->desc; fields[2] = d->text;
    caps[0] = sizeof(d->page); caps[1] = sizeof(d->desc); caps[2] = sizeof(d->text);
    for (i = 0; i < 3; i++) {
        size_t n;
        if (p >= end) return -1;
        nl = memchr(p, '\n', (size_t)(end - p));
        n = nl ? (size_t)(nl - p) : (size_t)(end - p);
        if (n >= caps[i]) n = caps[i] - 1;
        memcpy(fields[i], p, n);
        fields[i][n] = '\0';
        p = nl ? nl + 1 : end;
    }
    return d->text[0] ? 0 : -1;
}
