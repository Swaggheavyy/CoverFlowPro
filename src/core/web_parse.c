/* web_parse.c - the Web tab's pure parts: addresses, HTML entities, search
 * results (DuckDuckGo, Bing images, Wallhaven) and web pages in reader form.
 * No PS3 headers: unit tested on the PC with real pages (tests/test_core.c). */
#include "web.h"
#include "util.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* small string helpers                                                */

static int lower_c(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }

/* case-insensitive search for needle in [s, s+len) from position `from` */
static const char *find_i(const char *s, size_t len, const char *needle, size_t from)
{
    size_t n = strlen(needle), i, k;
    if (n == 0 || len < n) return NULL;
    for (i = from; i + n <= len; i++) {
        for (k = 0; k < n; k++) if (lower_c((unsigned char)s[i + k]) != lower_c((unsigned char)needle[k])) break;
        if (k == n) return s + i;
    }
    return NULL;
}

static const char *find_s(const char *s, size_t len, const char *needle, size_t from)
{
    size_t n = strlen(needle), i;
    if (n == 0 || len < n) return NULL;
    for (i = from; i + n <= len; i++) if (s[i] == needle[0] && memcmp(s + i, needle, n) == 0) return s + i;
    return NULL;
}

static void put_utf8(char **o, char *end, uint32_t cp)
{
    char *p = *o;
    if (cp < 0x80) { if (p + 1 > end) return; *p++ = (char)cp; }
    else if (cp < 0x800) { if (p + 2 > end) return; *p++ = (char)(0xC0 | (cp >> 6)); *p++ = (char)(0x80 | (cp & 0x3F)); }
    else if (cp < 0x10000) {
        if (p + 3 > end) return;
        *p++ = (char)(0xE0 | (cp >> 12)); *p++ = (char)(0x80 | ((cp >> 6) & 0x3F)); *p++ = (char)(0x80 | (cp & 0x3F));
    } else if (cp < 0x110000) {
        if (p + 4 > end) return;
        *p++ = (char)(0xF0 | (cp >> 18)); *p++ = (char)(0x80 | ((cp >> 12) & 0x3F));
        *p++ = (char)(0x80 | ((cp >> 6) & 0x3F)); *p++ = (char)(0x80 | (cp & 0x3F));
    }
    *o = p;
}

/* the common named entities; the font covers Latin-1 and a little punctuation */
typedef struct { const char *name; uint32_t cp; } Ent;
static const Ent k_ents[] = {
    { "amp", '&' }, { "lt", '<' }, { "gt", '>' }, { "quot", '"' }, { "apos", '\'' }, { "nbsp", ' ' },
    { "ndash", 0x2013 }, { "mdash", 0x2014 }, { "hellip", 0x2026 }, { "lsquo", 0x2018 }, { "rsquo", 0x2019 },
    { "ldquo", 0x201C }, { "rdquo", 0x201D }, { "laquo", 0xAB }, { "raquo", 0xBB }, { "copy", 0xA9 },
    { "reg", 0xAE }, { "trade", 0x2122 }, { "euro", 0x20AC }, { "pound", 0xA3 }, { "yen", 0xA5 },
    { "cent", 0xA2 }, { "deg", 0xB0 }, { "middot", 0xB7 }, { "bull", 0x2022 }, { "times", 0xD7 },
    { "divide", 0xF7 }, { "plusmn", 0xB1 }, { "frac12", 0xBD }, { "frac14", 0xBC }, { "frac34", 0xBE },
    { "para", 0xB6 }, { "sect", 0xA7 }, { "iexcl", 0xA1 }, { "iquest", 0xBF }, { "shy", 0 },
    { "eacute", 0xE9 }, { "egrave", 0xE8 }, { "aacute", 0xE1 }, { "agrave", 0xE0 }, { "oacute", 0xF3 },
    { "uacute", 0xFA }, { "iacute", 0xED }, { "ntilde", 0xF1 }, { "ccedil", 0xE7 }, { "uuml", 0xFC },
    { "ouml", 0xF6 }, { "auml", 0xE4 }, { "szlig", 0xDF }, { "Eacute", 0xC9 }, { "zwj", 0 }, { "zwnj", 0 },
    { "thinsp", ' ' }, { "ensp", ' ' }, { "emsp", ' ' }, { "prime", 0x2032 }, { "rarr", 0x2192 }, { "larr", 0x2190 }
};

/* one entity at s ('&' first); returns bytes used (0 = not an entity) */
static int entity(const char *s, size_t left, uint32_t *cp)
{
    size_t i;
    if (left < 3 || s[0] != '&') return 0;
    if (s[1] == '#') {
        uint32_t v = 0;
        int hex = s[2] == 'x' || s[2] == 'X', digits = 0;
        for (i = hex ? 3 : 2; i < left && i < 12; i++) {
            char c = s[i];
            if (c == ';') { i++; break; }
            if (hex && ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')))
                v = v * 16 + (uint32_t)(c <= '9' ? c - '0' : (c | 32) - 'a' + 10);
            else if (!hex && c >= '0' && c <= '9') v = v * 10 + (uint32_t)(c - '0');
            else break;
            digits++;
        }
        if (!digits) return 0;
        *cp = v == 0xA0 ? ' ' : v;
        return (int)i;
    }
    for (i = 0; i < SF_ARRAY_LEN(k_ents); i++) {
        size_t n = strlen(k_ents[i].name);
        if (left >= n + 2 && memcmp(s + 1, k_ents[i].name, n) == 0 && s[n + 1] == ';') { *cp = k_ents[i].cp; return (int)n + 2; }
    }
    return 0;
}

void web_entities(char *s)
{
    char *o = s, *end;
    const char *p = s;
    size_t len = strlen(s);
    end = s + len;
    while (*p) {
        uint32_t cp;
        int n = *p == '&' ? entity(p, (size_t)(s + len - p), &cp) : 0;
        if (n > 0) {
            char tmp[4], *t = tmp;
            put_utf8(&t, tmp + 4, cp);
            /* the UTF-8 form is never longer than the entity */
            if (cp) { memcpy(o, tmp, (size_t)(t - tmp)); o += t - tmp; }
            p += n;
            continue;
        }
        *o++ = *p++;
    }
    (void)end;
    *o = '\0';
}

/* collapse runs of white space to one space, trim both ends */
static void squash(char *s)
{
    char *o = s, *p = s;
    int sp = 0;
    while (*p) {
        unsigned char c = (unsigned char)*p++;
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v') { sp = 1; continue; }
        if (sp && o > s) *o++ = ' ';
        sp = 0;
        *o++ = (char)c;
    }
    *o = '\0';
}

/* text between tags: tags dropped, entities decoded, spaces collapsed */
static void text_of(const char *s, size_t len, char *out, size_t cap)
{
    size_t i, o = 0;
    int in_tag = 0;
    if (!cap) return;
    for (i = 0; i < len && o + 1 < cap; i++) {
        char c = s[i];
        if (c == '<') { in_tag = 1; continue; }
        if (c == '>') { in_tag = 0; continue; }
        if (!in_tag) out[o++] = c;
    }
    out[o] = '\0';
    web_entities(out);
    squash(out);
}

static int hexv(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    c |= 32;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

/* %XX decoding (and + -> space when plus) */
static void pct_decode(const char *in, size_t n, char *out, size_t cap, int plus)
{
    size_t i, o = 0;
    for (i = 0; i < n && o + 1 < cap; i++) {
        if (in[i] == '%' && i + 2 < n + 0 && hexv((unsigned char)in[i + 1]) >= 0 && hexv((unsigned char)in[i + 2]) >= 0) {
            out[o++] = (char)(hexv((unsigned char)in[i + 1]) * 16 + hexv((unsigned char)in[i + 2]));
            i += 2;
        } else if (plus && in[i] == '+') out[o++] = ' ';
        else out[o++] = in[i];
    }
    out[o] = '\0';
}

void web_query_encode(const char *in, char *out, size_t cap)
{
    static const char hx[] = "0123456789ABCDEF";
    size_t o = 0;
    if (!cap) return;
    for (; *in && o + 4 < cap; in++) {
        unsigned char c = (unsigned char)*in;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~')
            out[o++] = (char)c;
        else if (c == ' ') out[o++] = '+';
        else { out[o++] = '%'; out[o++] = hx[c >> 4]; out[o++] = hx[c & 15]; }
    }
    out[o] = '\0';
}

void web_url_host(const char *url, char *out, size_t cap)
{
    const char *p = strstr(url, "://"), *e;
    size_t n;
    if (!cap) return;
    out[0] = '\0';
    p = p ? p + 3 : url;
    if (strncmp(p, "www.", 4) == 0) p += 4;
    e = p;
    while (*e && *e != '/' && *e != ':' && *e != '?' && *e != '#') e++;
    n = (size_t)(e - p);
    if (n >= cap) n = cap - 1;
    memcpy(out, p, n);
    out[n] = '\0';
}

int web_url_resolve(const char *base, const char *rel, char *out, size_t cap)
{
    char tmp[WEB_URL_MAX * 2];
    const char *bs, *bp;
    size_t n;
    if (!rel || !out || cap < 16) return -1;
    while (*rel == ' ' || *rel == '\t' || *rel == '\n' || *rel == '\r') rel++;
    if (!rel[0]) return -1;
    if (strncmp(rel, "http://", 7) == 0 || strncmp(rel, "https://", 8) == 0) { sf_strlcpy(out, rel, cap); goto clean; }
    if (strncmp(rel, "javascript:", 11) == 0 || strncmp(rel, "mailto:", 7) == 0 || strncmp(rel, "data:", 5) == 0 ||
        strncmp(rel, "tel:", 4) == 0) return -1;
    if (!base || !(bs = strstr(base, "://"))) return -1;
    if (rel[0] == '/' && rel[1] == '/') {                     /* //host/path: the page's scheme */
        n = (size_t)(bs - base) + 1;
        snprintf(tmp, sizeof(tmp), "%.*s%s", (int)n, base, rel);
        sf_strlcpy(out, tmp, cap);
        goto clean;
    }
    bp = bs + 3;
    while (*bp && *bp != '/' && *bp != '?' && *bp != '#') bp++;      /* end of scheme://host */
    if (rel[0] == '/') {
        snprintf(tmp, sizeof(tmp), "%.*s%s", (int)(bp - base), base, rel);
    } else if (rel[0] == '?') {
        const char *q = bp;
        while (*q && *q != '?' && *q != '#') q++;
        snprintf(tmp, sizeof(tmp), "%.*s%s", (int)(q - base), base, rel);
    } else if (rel[0] == '#') {
        const char *q = strchr(base, '#');
        snprintf(tmp, sizeof(tmp), "%.*s%s", (int)(q ? (size_t)(q - base) : strlen(base)), base, rel);
    } else {
        /* relative to the page's folder */
        const char *q = bp, *slash = NULL;
        while (*q && *q != '?' && *q != '#') { if (*q == '/') slash = q; q++; }
        if (slash) snprintf(tmp, sizeof(tmp), "%.*s%s", (int)(slash - base + 1), base, rel);
        else snprintf(tmp, sizeof(tmp), "%.*s/%s", (int)(bp - base), base, rel);
    }
    sf_strlcpy(out, tmp, cap);
clean:
    {   /* "/./" and "/x/../" out of the path; spaces as %20; the #fragment dropped */
        char *p = strstr(out, "://"), *path, *h;
        if (!p) return -1;
        path = strchr(p + 3, '/');
        h = strchr(out, '#');
        if (h) *h = '\0';
        if (path) {
            char *seg;
            while ((seg = strstr(path, "/./")) != NULL) memmove(seg, seg + 2, strlen(seg + 2) + 1);
            while ((seg = strstr(path, "/../")) != NULL) {
                char *prev = seg;
                if (seg == path) { memmove(seg, seg + 3, strlen(seg + 3) + 1); continue; }
                prev--;
                while (prev > path && *prev != '/') prev--;
                memmove(prev, seg + 3, strlen(seg + 3) + 1);
            }
        }
        if (strchr(out, ' ')) {
            char enc[WEB_URL_MAX * 2];
            size_t i, o = 0;
            for (i = 0; out[i] && o + 4 < sizeof(enc); i++) {
                if (out[i] == ' ') { enc[o++] = '%'; enc[o++] = '2'; enc[o++] = '0'; }
                else enc[o++] = out[i];
            }
            enc[o] = '\0';
            sf_strlcpy(out, enc, cap);
        }
    }
    return 0;
}

void web_typed_url(const char *typed, char *out, size_t cap)
{
    char t[WEB_URL_MAX];
    const char *dot;
    size_t n;
    if (!cap) return;
    out[0] = '\0';
    sf_strlcpy(t, typed ? typed : "", sizeof(t));
    squash(t);
    n = strlen(t);
    if (!n || strchr(t, ' ')) return;                          /* words: a search */
    if (strncmp(t, "http://", 7) == 0 || strncmp(t, "https://", 8) == 0) { sf_strlcpy(out, t, cap); return; }
    dot = strchr(t, '.');
    if (!dot || dot == t || dot[1] == '\0') return;            /* no domain: a search */
    snprintf(out, cap, "https://%s", t);
    if (!strchr(out + 8, '/') && strlen(out) + 1 < cap) sf_strlcat(out, "/", cap);
}

int web_bg_ok(int w, int h)
{
    float r;
    if (w < WEB_BG_MIN_W || h <= 0) return 0;
    r = (float)w / (float)h;
    return r >= WEB_BG_RATIO_MIN && r <= WEB_BG_RATIO_MAX;
}

/* the value of attribute `name` in the tag that starts at tag (up to '>') */
static int attr_val(const char *tag, size_t len, const char *name, char *out, size_t cap)
{
    size_t i, n = strlen(name);
    for (i = 0; i + n + 1 < len; i++) {
        char q;
        size_t j, o = 0;
        if (tag[i] == '>') break;
        if (i > 0 && !(tag[i - 1] == ' ' || tag[i - 1] == '\t' || tag[i - 1] == '\n' || tag[i - 1] == '\r')) continue;
        if (sf_strnicmp(tag + i, name, n) != 0) continue;
        j = i + n;
        while (j < len && tag[j] == ' ') j++;
        if (j >= len || tag[j] != '=') continue;
        j++;
        while (j < len && tag[j] == ' ') j++;
        q = (j < len && (tag[j] == '"' || tag[j] == '\'')) ? tag[j++] : 0;
        while (j < len && o + 1 < cap) {
            char c = tag[j];
            if (q ? c == q : (c == ' ' || c == '>' || c == '\t' || c == '\n')) break;
            out[o++] = c;
            j++;
        }
        out[o] = '\0';
        return 1;
    }
    if (cap) out[0] = '\0';
    return 0;
}

/* ------------------------------------------------------------------ */
/* DuckDuckGo (html.duckduckgo.com/html/?q=)                           */

/* a search result's link: DuckDuckGo's //duckduckgo.com/l/?uddg=<address>
 * (ads go through y.js), Bing's bing.com/ck/a?...&u=a1<address in base64url>,
 * or the address itself. 0 = not a result */
static int b64v(int c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '-' || c == '+') return 62;
    if (c == '_' || c == '/') return 63;
    return -1;
}

static int result_url(const char *href, char *out, size_t cap)
{
    const char *u;
    if (!cap) return 0;
    out[0] = '\0';
    if ((u = strstr(href, "uddg=")) != NULL) {
        const char *e = strchr(u + 5, '&');
        pct_decode(u + 5, e ? (size_t)(e - (u + 5)) : strlen(u + 5), out, cap, 0);
    } else if (strstr(href, "bing.com/ck/a") && (u = strstr(href, "&u=a1")) != NULL) {
        size_t o = 0;
        uint32_t acc = 0;
        int bits = 0;
        for (u += 5; *u && *u != '&' && o + 1 < cap; u++) {
            int v = b64v((unsigned char)*u);
            if (v < 0) break;
            acc = (acc << 6) | (uint32_t)v;
            bits += 6;
            if (bits >= 8) { bits -= 8; out[o++] = (char)((acc >> bits) & 0xFF); }
        }
        out[o] = '\0';
    } else if (strncmp(href, "http", 4) == 0) {
        sf_strlcpy(out, href, cap);
    }
    if (strncmp(out, "http", 4) != 0 || strstr(out, "duckduckgo.com/y.js") || strstr(out, "bing.com/aclick")) { out[0] = '\0'; return 0; }
    return 1;
}

/* results that are a link (marked by `marker` in its tag or just before it)
 * followed by a snippet (snip_marker ... snip_end) before the next result */
static int parse_results(const char *html, size_t len, const char *marker, const char *snip_marker, const char *snip_end,
                         WebResult *out, int max)
{
    size_t pos = 0;
    int n = 0;
    while (n < max) {
        const char *a = find_s(html, len, marker, pos), *tag, *gt, *end, *sn, *next;
        char href[WEB_URL_MAX * 2], dec[WEB_URL_MAX * 2];
        WebResult *r;
        if (!a) break;
        pos = (size_t)(a - html) + strlen(marker);
        /* the <a ...> around the marker, or the first one after it (Bing's <h2>) */
        tag = a;
        while (tag > html && *tag != '<') tag--;
        if (sf_strnicmp(tag, "<a ", 3) != 0) {
            tag = find_i(html, len, "<a ", (size_t)(a - html));
            if (!tag) break;
        }
        gt = find_s(html, len, ">", (size_t)(tag - html));
        if (!gt) break;
        end = find_i(html, len, "</a>", (size_t)(gt - html));
        if (!end) break;
        if (!attr_val(tag, (size_t)(gt - tag) + 1, "href", href, sizeof(href))) continue;
        web_entities(href);
        if (!result_url(href, dec, sizeof(dec))) continue;
        r = &out[n];
        memset(r, 0, sizeof(*r));
        sf_strlcpy(r->url, dec, sizeof(r->url));
        text_of(gt + 1, (size_t)(end - gt - 1), r->title, sizeof(r->title));
        web_url_host(r->url, r->host, sizeof(r->host));
        next = find_s(html, len, marker, (size_t)(end - html));
        sn = snip_marker ? find_s(html, len, snip_marker, (size_t)(end - html)) : NULL;
        if (sn && (!next || sn < next)) {
            const char *sgt = find_s(html, len, ">", (size_t)(sn - html)), *se = NULL;
            if (sgt) se = find_i(html, len, snip_end, (size_t)(sgt - html));
            if (sgt && se) text_of(sgt + 1, (size_t)(se - sgt - 1), r->snippet, sizeof(r->snippet));
        }
        if (!r->title[0]) sf_strlcpy(r->title, r->host, sizeof(r->title));
        {   /* the same address twice */
            int k, dup = 0;
            for (k = 0; k < n; k++) if (strcmp(out[k].url, r->url) == 0) dup = 1;
            if (!dup) n++;
        }
    }
    return n;
}

/* DuckDuckGo: html.duckduckgo.com/html/?q= */
int web_parse_ddg(const char *html, size_t len, WebResult *out, int max)
{
    return parse_results(html, len, "class=\"result__a\"", "class=\"result__snippet\"", "</a>", out, max);
}

/* DuckDuckGo Lite: lite.duckduckgo.com/lite/?q= */
int web_parse_ddg_lite(const char *html, size_t len, WebResult *out, int max)
{
    return parse_results(html, len, "class='result-link'", "class='result-snippet'", "</td>", out, max);
}

/* Bing: www.bing.com/search?q= (each result an <li class="b_algo"> with an <h2><a>) */
int web_parse_bing_web(const char *html, size_t len, WebResult *out, int max)
{
    size_t pos = 0;
    int n = 0;
    while (n < max) {
        const char *li = find_s(html, len, "<li class=\"b_algo\"", pos), *nx, *h2, *cap;
        size_t seg;
        WebResult tmp[1];
        if (!li) break;
        nx = find_s(html, len, "<li class=\"b_algo\"", (size_t)(li - html) + 18);
        seg = nx ? (size_t)(nx - li) : len - (size_t)(li - html);
        pos = (size_t)(li - html) + 18;
        h2 = find_i(li, seg, "<h2", 0);
        if (!h2) continue;
        if (parse_results(h2, seg - (size_t)(h2 - li), "<h2", NULL, NULL, tmp, 1) != 1) continue;
        cap = find_s(li, seg, "class=\"b_caption\"", 0);
        if (cap) {
            const char *pp = find_i(li, seg, "<p", (size_t)(cap - li)), *pg, *pe;
            pg = pp ? find_s(li, seg, ">", (size_t)(pp - li)) : NULL;
            pe = pg ? find_i(li, seg, "</p>", (size_t)(pg - li)) : NULL;
            if (pg && pe) text_of(pg + 1, (size_t)(pe - pg - 1), tmp[0].snippet, sizeof(tmp[0].snippet));
        }
        {
            int k, dup = 0;
            for (k = 0; k < n; k++) if (strcmp(out[k].url, tmp[0].url) == 0) dup = 1;
            if (!dup) out[n++] = tmp[0];
        }
    }
    return n;
}

/* ------------------------------------------------------------------ */
/* Bing images (www.bing.com/images/async?q=&first=&count=&mmasync=1)  */

/* a "key":"value" in JSON text (already entity-decoded), unescaped */
static int json_str(const char *s, size_t len, const char *key, char *out, size_t cap)
{
    char pat[48];
    const char *p;
    size_t i, o = 0;
    snprintf(pat, sizeof(pat), "\"%s\":", key);
    p = find_s(s, len, pat, 0);
    if (!cap) return 0;
    out[0] = '\0';
    if (!p) return 0;
    i = (size_t)(p - s) + strlen(pat);
    while (i < len && s[i] == ' ') i++;
    if (i >= len || s[i] != '"') return 0;
    i++;
    while (i < len && s[i] != '"' && o + 1 < cap) {
        if (s[i] == '\\' && i + 1 < len) {
            char c = s[i + 1];
            if (c == 'u' && i + 5 < len) {
                uint32_t cp = 0;
                int k, ok = 1;
                for (k = 0; k < 4; k++) { int v = hexv((unsigned char)s[i + 2 + k]); if (v < 0) ok = 0; else cp = cp * 16 + (uint32_t)v; }
                if (ok) {
                    char tmp[4], *t = tmp;
                    put_utf8(&t, tmp + 4, cp);
                    if (o + (size_t)(t - tmp) < cap) { memcpy(out + o, tmp, (size_t)(t - tmp)); o += (size_t)(t - tmp); }
                    i += 6;
                    continue;
                }
            }
            out[o++] = c == 'n' ? ' ' : c == 't' ? ' ' : c;
            i += 2;
            continue;
        }
        out[o++] = s[i++];
    }
    out[o] = '\0';
    return 1;
}

static long json_num(const char *s, size_t len, const char *key)
{
    char pat[48];
    const char *p;
    snprintf(pat, sizeof(pat), "\"%s\":", key);
    p = find_s(s, len, pat, 0);
    if (!p) return 0;
    p += strlen(pat);
    while (*p == ' ' || *p == '"') p++;
    return strtol(p, NULL, 10);
}

/* "&expw=4320&amp;exph=3240" style numbers in a link */
static int query_num(const char *s, const char *key)
{
    char pat[24];
    const char *p;
    snprintf(pat, sizeof(pat), "%s=", key);
    p = strstr(s, pat);
    while (p && p > s && p[-1] != '&' && p[-1] != '?' && p[-1] != ';') p = strstr(p + 1, pat);
    return p ? atoi(p + strlen(pat)) : 0;
}

int web_parse_bing(const char *html, size_t len, WebImage *out, int max)
{
    size_t pos = 0;
    int n = 0;
    char *m = (char *)malloc(8192), *href = (char *)malloc(8192);
    if (!m || !href) { free(m); free(href); return 0; }
    while (n < max) {
        const char *a = find_s(html, len, "class=\"iusc\"", pos), *tag, *gt;
        WebImage *im;
        size_t tl;
        if (!a) break;
        pos = (size_t)(a - html) + 12;
        tag = a;
        while (tag > html && *tag != '<') tag--;
        gt = a;
        {   /* the end of the tag: '>' outside quotes */
            char q = 0;
            while ((size_t)(gt - html) < len) {
                if (q) { if (*gt == q) q = 0; }
                else if (*gt == '"' || *gt == '\'') q = *gt;
                else if (*gt == '>') break;
                gt++;
            }
        }
        if ((size_t)(gt - html) >= len) break;
        tl = (size_t)(gt - tag) + 1;
        if (!attr_val(tag, tl, "m", m, 8192)) continue;
        web_entities(m);
        im = &out[n];
        memset(im, 0, sizeof(*im));
        json_str(m, strlen(m), "murl", im->full, sizeof(im->full));
        json_str(m, strlen(m), "turl", im->thumb, sizeof(im->thumb));
        json_str(m, strlen(m), "t", im->title, sizeof(im->title));
        {
            char purl[WEB_URL_MAX];
            json_str(m, strlen(m), "purl", purl, sizeof(purl));
            web_url_host(purl[0] ? purl : im->full, im->site, sizeof(im->site));
        }
        if (attr_val(tag, tl, "href", href, 8192)) {
            web_entities(href);
            im->w = query_num(href, "expw");
            im->h = query_num(href, "exph");
        }
        if (!im->w || !im->h) {   /* else "4320&#215;3240" in the info line after it */
            const char *nw = find_s(html, len, "class=\"nowrap\">", (size_t)(gt - html)), *nx = find_s(html, len, "class=\"iusc\"", (size_t)(gt - html));
            if (nw && (!nx || nw < nx)) {
                char t[64];
                const char *e = find_s(html, len, "<", (size_t)(nw - html) + 15);
                text_of(nw + 15, e ? (size_t)(e - (nw + 15)) : 0, t, sizeof(t));
                im->w = atoi(t);
                {
                    const char *x = t;
                    while (*x && *x >= '0' && *x <= '9') x++;
                    while (*x && !(*x >= '0' && *x <= '9')) x++;
                    im->h = atoi(x);
                }
            }
        }
        squash(im->title);
        if (strncmp(im->full, "http", 4) == 0 && strncmp(im->thumb, "http", 4) == 0) n++;
    }
    free(m); free(href);
    return n;
}

/* ------------------------------------------------------------------ */
/* Wallhaven (wallhaven.cc/api/v1/search)                              */

int web_parse_wallhaven(const char *json, size_t len, WebImage *out, int max)
{
    const char *p = find_s(json, len, "\"data\":[", 0);
    int n = 0;
    if (!p) return 0;
    p += 8;
    while (n < max && (size_t)(p - json) < len) {
        const char *ob = strchr(p, '{'), *e;
        int depth = 0;
        WebImage *im;
        char type[32];
        if (!ob || (size_t)(ob - json) >= len) break;
        /* the object's end (thumbs and colors nest one level) */
        for (e = ob; (size_t)(e - json) < len; e++) {
            if (*e == '"') { e++; while ((size_t)(e - json) < len && *e != '"') { if (*e == '\\') e++; e++; } continue; }
            if (*e == '{' || *e == '[') depth++;
            else if (*e == '}' || *e == ']') { if (--depth == 0) break; }
        }
        if ((size_t)(e - json) >= len) break;
        im = &out[n];
        memset(im, 0, sizeof(*im));
        json_str(ob, (size_t)(e - ob), "path", im->full, sizeof(im->full));
        json_str(ob, (size_t)(e - ob), "large", im->thumb, sizeof(im->thumb));
        if (!im->thumb[0]) json_str(ob, (size_t)(e - ob), "small", im->thumb, sizeof(im->thumb));
        json_str(ob, (size_t)(e - ob), "file_type", type, sizeof(type));
        im->w = (int)json_num(ob, (size_t)(e - ob), "dimension_x");
        im->h = (int)json_num(ob, (size_t)(e - ob), "dimension_y");
        {
            char cat[32];
            json_str(ob, (size_t)(e - ob), "category", cat, sizeof(cat));
            snprintf(im->title, sizeof(im->title), "Wallpaper %dx%d%s%s", im->w, im->h, cat[0] ? " \xC2\xB7 " : "", cat);
        }
        sf_strlcpy(im->site, "wallhaven.cc", sizeof(im->site));
        if (strncmp(im->full, "http", 4) == 0 && strncmp(im->thumb, "http", 4) == 0) n++;
        p = e + 1;
        while ((size_t)(p - json) < len && (*p == ',' || *p == ' ' || *p == '\n')) p++;
        if (*p == ']') break;
    }
    return n;
}

/* ------------------------------------------------------------------ */
/* 1.3.0: Wikimedia Commons (api.php?action=query&generator=search...) */

int web_parse_commons(const char *json, size_t len, WebImage *out, int max)
{
    size_t pos = 0;
    int n = 0;
    while (n < max) {
        const char *ii = find_s(json, len, "\"imageinfo\":[{", pos), *e, *tt;
        char mime[32], thumb[WEB_URL_MAX], full[WEB_URL_MAX], title[160];
        size_t seg;
        int w, h;
        WebImage *im;
        if (!ii) break;
        pos = (size_t)(ii - json) + 14;
        e = find_s(json, len, "}]", pos);
        if (!e) break;
        seg = (size_t)(e - ii);
        json_str(ii, seg, "mime", mime, sizeof(mime));
        if (strcmp(mime, "image/jpeg") != 0 && strcmp(mime, "image/png") != 0) continue;
        json_str(ii, seg, "thumburl", thumb, sizeof(thumb));
        json_str(ii, seg, "url", full, sizeof(full));
        w = (int)json_num(ii, seg, "width");
        h = (int)json_num(ii, seg, "height");
        if (strncmp(thumb, "http", 4) != 0 || strncmp(full, "http", 4) != 0 || w <= 0 || h <= 0) continue;
        /* the page's title is just before its imageinfo: "title":"File:Name.jpg" */
        title[0] = '\0';
        for (tt = ii; tt > json && (size_t)(ii - tt) < 2048; tt--) {
            if (*tt == '"' && strncmp(tt, "\"title\":\"File:", 14) == 0) {
                const char *q = tt + 14, *qe = strchr(q, '"');
                size_t tl = qe ? (size_t)(qe - q) : 0;
                if (tl >= sizeof(title)) tl = sizeof(title) - 1;
                memcpy(title, q, tl); title[tl] = '\0';
                break;
            }
        }
        {   /* the name without its extension */
            char *dot = strrchr(title, '.');
            if (dot && dot != title) *dot = '\0';
        }
        im = &out[n];
        memset(im, 0, sizeof(*im));
        sf_strlcpy(im->thumb, thumb, sizeof(im->thumb));
        /* a 1920-wide copy instead of a huge original (the same picture) */
        {
            char *px = strstr(thumb, "/384px-");
            if (w > 1920 && px) {
                snprintf(im->full, sizeof(im->full), "%.*s/1920px-%s", (int)(px - thumb), thumb, px + 7);
                h = (int)((long)h * 1920 / w);
                w = 1920;
            } else {
                sf_strlcpy(im->full, full, sizeof(im->full));
            }
        }
        im->w = w; im->h = h;
        sf_strlcpy(im->title, title, sizeof(im->title));
        sf_strlcpy(im->site, "commons.wikimedia.org", sizeof(im->site));
        n++;
    }
    return n;
}

/* 1.3.0: Openverse (api.openverse.org/v1/images/?q=), Flickr and other open
 * collections. Its own thumbnails can be WebP: the picture itself is used. */
int web_parse_openverse(const char *json, size_t len, WebImage *out, int max)
{
    const char *p = find_s(json, len, "\"results\":[", 0);
    int n = 0;
    if (!p) return 0;
    p += 11;
    while (n < max && (size_t)(p - json) < len) {
        const char *ob = strchr(p, '{'), *e;
        int depth = 0;
        char url[WEB_URL_MAX], low[WEB_URL_MAX], src[64];
        WebImage *im;
        if (!ob || (size_t)(ob - json) >= len) break;
        for (e = ob; (size_t)(e - json) < len; e++) {
            if (*e == '"') { e++; while ((size_t)(e - json) < len && *e != '"') { if (*e == '\\') e++; e++; } continue; }
            if (*e == '{' || *e == '[') depth++;
            else if (*e == '}' || *e == ']') { if (--depth == 0) break; }
        }
        if ((size_t)(e - json) >= len) break;
        json_str(ob, (size_t)(e - ob), "url", url, sizeof(url));
        {
            size_t i;
            for (i = 0; url[i] && i + 1 < sizeof(low); i++) low[i] = (char)lower_c((unsigned char)url[i]);
            low[i] = '\0';
        }
        if (strncmp(url, "http", 4) == 0 && (strstr(low, ".jpg") || strstr(low, ".jpeg") || strstr(low, ".png"))) {
            im = &out[n];
            memset(im, 0, sizeof(*im));
            sf_strlcpy(im->full, url, sizeof(im->full));
            sf_strlcpy(im->thumb, url, sizeof(im->thumb));
            json_str(ob, (size_t)(e - ob), "title", im->title, sizeof(im->title));
            json_str(ob, (size_t)(e - ob), "source", src, sizeof(src));
            web_url_host(url, im->site, sizeof(im->site));
            im->w = (int)json_num(ob, (size_t)(e - ob), "width");
            im->h = (int)json_num(ob, (size_t)(e - ob), "height");
            n++;
        }
        p = e + 1;
        while ((size_t)(p - json) < len && (*p == ',' || *p == ' ' || *p == '\n')) p++;
        if (*p == ']') break;
    }
    return n;
}

/* ------------------------------------------------------------------ */
/* Web pages in reader form                                            */

static int doc_reserve_text(WebDoc *d, uint32_t more)
{
    if (d->text_len + more + 1 <= d->text_cap) return 0;
    {
        uint32_t cap = d->text_cap ? d->text_cap * 2 : 65536;
        char *t;
        while (cap < d->text_len + more + 1) cap *= 2;
        if (cap > 4u * 1024u * 1024u) return -1;
        t = (char *)realloc(d->text, cap);
        if (!t) return -1;
        d->text = t; d->text_cap = cap;
    }
    return 0;
}

static uint32_t doc_add_str(WebDoc *d, const char *s)
{
    uint32_t n = (uint32_t)strlen(s), off;
    if (d->str_len + n + 1 > d->str_cap) {
        uint32_t cap = d->str_cap ? d->str_cap * 2 : 16384;
        char *t;
        while (cap < d->str_len + n + 1) cap *= 2;
        if (cap > 2u * 1024u * 1024u) return 0;
        t = (char *)realloc(d->str, cap);
        if (!t) return 0;
        if (!d->str_cap) { t[0] = 0; d->str_len = 1; }    /* offset 0 = "" */
        d->str = t; d->str_cap = cap;
    }
    off = d->str_len;
    memcpy(d->str + off, s, n + 1);
    d->str_len += n + 1;
    return off;
}

static int doc_add_block(WebDoc *d, int kind, uint32_t off, uint32_t len, int pic)
{
    if (d->nblocks >= d->cap_blocks) {
        int cap = d->cap_blocks ? d->cap_blocks * 2 : 512;
        WebBlock *b;
        if (cap > 40000) return -1;
        b = (WebBlock *)realloc(d->block, sizeof(WebBlock) * (size_t)cap);
        if (!b) return -1;
        d->block = b; d->cap_blocks = cap;
    }
    d->block[d->nblocks].kind = (uint8_t)kind;
    d->block[d->nblocks].off = off;
    d->block[d->nblocks].len = len;
    d->block[d->nblocks].pic = pic;
    d->nblocks++;
    return 0;
}

static void doc_add_link(WebDoc *d, uint32_t start, uint32_t end, uint32_t href)
{
    if (end <= start) return;
    if (d->nlinks >= d->cap_links) {
        int cap = d->cap_links ? d->cap_links * 2 : 256;
        WebLink *l;
        if (cap > 20000) return;
        l = (WebLink *)realloc(d->link, sizeof(WebLink) * (size_t)cap);
        if (!l) return;
        d->link = l; d->cap_links = cap;
    }
    d->link[d->nlinks].start = start;
    d->link[d->nlinks].end = end;
    d->link[d->nlinks].href = href;
    d->nlinks++;
}

void web_doc_free(WebDoc *d)
{
    if (!d) return;
    free(d->text); free(d->str); free(d->block); free(d->link);
    free(d);
}

typedef struct {
    WebDoc *d;
    uint32_t bstart;        /* this block's first byte in d->text */
    int kind;               /* kind of the block being filled */
    int space;              /* a space is due before the next character */
    int pre;
    uint32_t link_start, link_href;
    int in_link;
} Bld;

static void bld_flush(Bld *b)
{
    WebDoc *d = b->d;
    uint32_t len;
    if (b->in_link && d->text_len > b->link_start) {           /* a link running over the block's end */
        doc_add_link(d, b->link_start, d->text_len, b->link_href);
        b->link_start = d->text_len;
    }
    while (d->text_len > b->bstart && d->text[d->text_len - 1] == ' ') d->text_len--;
    len = d->text_len - b->bstart;
    if (len > 0) {
        if (doc_reserve_text(d, 1) == 0) d->text[d->text_len++] = '\0';
        doc_add_block(d, b->kind, b->bstart, len, -1);
    }
    b->bstart = d->text_len;
    if (b->in_link) b->link_start = d->text_len;
    b->kind = WB_PARA;
    b->space = 0;
}

static void bld_char(Bld *b, const char *s, size_t n)
{
    WebDoc *d = b->d;
    if (b->space && d->text_len > b->bstart) {
        if (doc_reserve_text(d, 1) != 0) return;
        d->text[d->text_len++] = ' ';
    }
    b->space = 0;
    if (doc_reserve_text(d, (uint32_t)n) != 0) return;
    memcpy(d->text + d->text_len, s, n);
    d->text_len += (uint32_t)n;
}

static void bld_text(Bld *b, const char *s, size_t len)
{
    size_t i = 0;
    while (i < len) {
        unsigned char c = (unsigned char)s[i];
        if (c == '&') {
            uint32_t cp;
            int n = entity(s + i, len - i, &cp);
            if (n > 0) {
                char tmp[4], *t = tmp;
                if (cp == ' ') b->space = b->d->text_len > b->bstart;
                else if (cp) { put_utf8(&t, tmp + 4, cp); bld_char(b, tmp, (size_t)(t - tmp)); }
                i += (size_t)n;
                continue;
            }
        }
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f') {
            if (b->pre && c == '\n') { bld_flush(b); b->kind = WB_PRE; }
            else b->space = b->d->text_len > b->bstart;
            i++;
            continue;
        }
        bld_char(b, s + i, 1);
        i++;
    }
}

/* Windows-1252 / Latin-1 bytes -> UTF-8 when the page isn't valid UTF-8 */
/* 1: UTF-8 (a stray bad byte among many good characters still counts) */
static int utf8_valid(const unsigned char *s, size_t n)
{
    size_t i = 0;
    int bad = 0, good = 0;
    while (i < n && bad < 64) {
        unsigned char c = s[i];
        int k = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;
        int j;
        if (k < 0) { bad++; i++; continue; }
        for (j = 1; j <= k; j++) if (i + (size_t)j >= n || (s[i + (size_t)j] & 0xC0) != 0x80) break;
        if (j <= k) { bad++; i++; continue; }
        if (k > 0) good++;
        i += (size_t)k + 1;
    }
    return bad == 0 || good > bad * 4;
}

static char *latin1_to_utf8(const char *s, size_t n, size_t *out_n)
{
    char *o = (char *)malloc(n * 2 + 1), *p, *end;
    size_t i;
    if (!o) return NULL;
    p = o; end = o + n * 2;
    for (i = 0; i < n; i++) put_utf8(&p, end, (unsigned char)s[i]);
    *p = '\0';
    *out_n = (size_t)(p - o);
    return o;
}

/* Menus, language lists, tag clouds: long runs of short entries that are
 * nothing but a link. A reader view leaves them out. */
static void drop_link_lists(WebDoc *d)
{
    unsigned char *flag;
    int i, li = 0, o = 0;
    if (d->nblocks <= 0) return;
    flag = (unsigned char *)calloc((size_t)d->nblocks, 1);
    if (!flag) return;
    for (i = 0; i < d->nblocks; i++) {
        WebBlock *b = &d->block[i];
        uint32_t covered = 0, bs = b->off, be = b->off + b->len;
        if (b->kind == WB_PIC || b->kind == WB_RULE || b->len == 0 || b->len > 48) continue;
        while (li < d->nlinks && d->link[li].end <= bs) li++;
        {
            int k;
            for (k = li; k < d->nlinks && d->link[k].start < be; k++) {
                uint32_t s0 = d->link[k].start > bs ? d->link[k].start : bs, s1 = d->link[k].end < be ? d->link[k].end : be;
                if (s1 > s0) covered += s1 - s0;
            }
        }
        if (covered * 10 >= b->len * 8) flag[i] = 1;
    }
    if (d->nbuttons >= 3) {   /* 1.4.1: a page that is a menu of buttons (and little else) keeps it */
        uint32_t rest = 0;
        for (i = 0; i < d->nblocks; i++) if (!flag[i] && d->block[i].kind != WB_PIC) rest += d->block[i].len;
        if (rest < 240) { free(flag); return; }
    }
    for (i = 0; i < d->nblocks; ) {
        int j = i;
        while (j < d->nblocks && flag[j]) j++;
        if (j - i >= 6) { i = j; continue; }            /* a run of 6+ link entries: dropped */
        if (j == i) j = i + 1;
        while (i < j) d->block[o++] = d->block[i++];
    }
    d->nblocks = o;
    free(flag);
}

/* 1.4.1: a button that goes somewhere: onclick="location.href='<url>'" (also
 * window.location = '...', document.location.href, location.assign('...')).
 * 1 = its address is in out */
static int onclick_url(const char *js, char *out, size_t cap)
{
    const char *p = strstr(js, "location"), *q, *e;
    size_t n;
    if (!p) return 0;
    p += 8;
    q = strpbrk(p, "'\"");
    if (!q || q - p > 24) return 0;
    e = strchr(q + 1, *q);
    if (!e || e == q + 1) return 0;
    n = (size_t)(e - q - 1);
    if (n >= cap) return 0;
    memcpy(out, q + 1, n);
    out[n] = '\0';
    return 1;
}

static int is_tag(const char *name, const char *const *list)
{
    int i;
    for (i = 0; list[i]; i++) if (strcmp(name, list[i]) == 0) return 1;
    return 0;
}

WebDoc *web_parse_html(const char *html, size_t len, const char *base_url)
{
    static const char *const k_skip[] = { "script", "style", "noscript", "svg", "template", "iframe", "select", "canvas",
                                          "nav", "footer", "aside", "button", "form", "object", "video", "audio", "sup", NULL };
    static const char *const k_block[] = { "p", "div", "section", "article", "header", "main", "ul", "ol", "li", "table",
                                           "tr", "dl", "dt", "dd", "figure", "figcaption", "blockquote", "pre", "h1", "h2",
                                           "h3", "h4", "h5", "h6", "br", "hr", "center", "address", "details", "summary",
                                           "fieldset", "legend", "caption", "tbody", "thead", "body", "html", "label", NULL };
    WebDoc *d = (WebDoc *)calloc(1, sizeof(WebDoc));
    Bld b;
    char *conv = NULL;
    size_t i = 0;
    int in_button = 0;                     /* 1.4.1: inside a <button> read as a link */
    char tagbuf[1024], name[16], val[WEB_URL_MAX * 2], abs_url[WEB_URL_MAX];
    if (!d) return NULL;
    sf_strlcpy(d->url, base_url ? base_url : "", sizeof(d->url));
    if (!utf8_valid((const unsigned char *)html, len)) {
        size_t n2;
        conv = latin1_to_utf8(html, len, &n2);
        if (conv) { html = conv; len = n2; }
    }
    {   /* 1.3.0: a page that marks its content (<main>, else <article>) is read
         * from there: menus, language lists and sidebars stay out */
        static const char *const k_roots[][2] = { { "<main", "</main" }, { "<article", "</article" } };
        int r;
        for (r = 0; r < 2; r++) {
            const char *m = find_i(html, len, k_roots[r][0], 0), *e = NULL, *x;
            char c;
            if (!m) continue;
            c = m[strlen(k_roots[r][0])];
            if (!(c == '>' || c == ' ' || c == 10 || c == 9)) continue;   /* not <mainframe> */
            /* the title is before it: read it first */
            {
                const char *t = find_i(html, (size_t)(m - html), "<title", 0);
                const char *tg = t ? find_s(html, (size_t)(m - html), ">", (size_t)(t - html)) : NULL;
                const char *te = tg ? find_i(html, (size_t)(m - html), "</title", (size_t)(tg - html)) : NULL;
                if (te) text_of(tg + 1, (size_t)(te - tg - 1), d->title, sizeof(d->title));
            }
            for (x = find_i(html, len, k_roots[r][1], (size_t)(m - html)); x; x = find_i(html, len, k_roots[r][1], (size_t)(x - html) + 1)) e = x;
            if (e && e > m) { len = (size_t)(e - html); i = (size_t)(m - html); }
            break;
        }
    }
    memset(&b, 0, sizeof(b));
    b.d = d;
    if (doc_reserve_text(d, 1) != 0) { web_doc_free(d); free(conv); return NULL; }
    d->text[0] = '\0';
    d->text_len = 1;                       /* offset 0 = "" */
    b.bstart = d->text_len;
    while (i < len) {
        const char *s = html + i;
        if (s[0] != '<') {
            size_t e = i;
            while (e < len && html[e] != '<') e++;
            bld_text(&b, s, e - i);
            i = e;
            continue;
        }
        if (len - i >= 4 && memcmp(s, "<!--", 4) == 0) {
            const char *e = find_s(html, len, "-->", i + 4);
            i = e ? (size_t)(e - html) + 3 : len;
            continue;
        }
        {
            size_t j = i + 1, nl = 0, tl;
            int closing = 0, self = 0;
            char q = 0;
            const char *gt;
            if (j < len && html[j] == '/') { closing = 1; j++; }
            if (j >= len || !((html[j] >= 'a' && html[j] <= 'z') || (html[j] >= 'A' && html[j] <= 'Z') || html[j] == '!')) {
                bld_text(&b, "<", 1);                       /* a lone '<' in the text */
                i++;
                continue;
            }
            while (j < len && nl + 1 < sizeof(name) && ((html[j] >= 'a' && html[j] <= 'z') || (html[j] >= 'A' && html[j] <= 'Z') || (html[j] >= '0' && html[j] <= '9')))
                name[nl++] = (char)lower_c((unsigned char)html[j++]);
            name[nl] = '\0';
            /* the tag's end ('>' outside quotes) */
            for (gt = html + j; (size_t)(gt - html) < len; gt++) {
                if (q) { if (*gt == q) q = 0; continue; }
                if (*gt == '"' || *gt == '\'') { if (gt > html + j && (gt[-1] == '=' || gt[-1] == ' ')) q = *gt; continue; }
                if (*gt == '>') break;
            }
            if ((size_t)(gt - html) >= len) break;
            if (gt > s && gt[-1] == '/') self = 1;
            tl = (size_t)(gt - s) + 1;
            if (tl >= sizeof(tagbuf)) tl = sizeof(tagbuf) - 1;
            memcpy(tagbuf, s, tl); tagbuf[tl] = '\0';
            i = (size_t)(gt - html) + 1;
            if (!nl) continue;                              /* <!DOCTYPE ...> */
            if (strcmp(name, "button") == 0) {              /* 1.4.1: a button that opens a page: a link */
                char oc[WEB_URL_MAX * 2];
                if (closing) {
                    if (in_button) {
                        if (b.in_link) { doc_add_link(d, b.link_start, d->text_len, b.link_href); b.in_link = 0; }
                        bld_flush(&b);
                        in_button = 0;
                    }
                    continue;
                }
                if (!self && attr_val(tagbuf, tl, "onclick", oc, sizeof(oc)) && (web_entities(oc), onclick_url(oc, val, sizeof(val))) &&
                    val[0] != '#' && strncmp(val, "javascript:", 11) != 0 && web_url_resolve(d->url, val, abs_url, sizeof(abs_url)) == 0) {
                    bld_flush(&b);
                    if (b.in_link) { doc_add_link(d, b.link_start, d->text_len, b.link_href); b.in_link = 0; }
                    b.link_href = doc_add_str(d, abs_url);
                    b.link_start = d->text_len;
                    b.in_link = b.link_href != 0;
                    in_button = 1;
                    d->nbuttons++;
                    continue;
                }
            }
            if (!closing && !self && is_tag(name, k_skip)) {
                char endtag[24];
                const char *e;
                snprintf(endtag, sizeof(endtag), "</%s", name);
                e = find_i(html, len, endtag, i);
                if (e) { const char *g2 = find_s(html, len, ">", (size_t)(e - html)); i = g2 ? (size_t)(g2 - html) + 1 : len; }
                else i = len;
                continue;
            }
            if (!closing && strcmp(name, "title") == 0) {
                const char *e = find_i(html, len, "</title", i);
                if (e && !d->title[0]) text_of(html + i, (size_t)(e - (html + i)), d->title, sizeof(d->title));
                if (e) { const char *g2 = find_s(html, len, ">", (size_t)(e - html)); i = g2 ? (size_t)(g2 - html) + 1 : len; }
                continue;
            }
            if (strcmp(name, "head") == 0 && !closing) {
                /* only its <title> matters: jump to the end of the head */
                const char *t = find_i(html, len, "<title", i), *e = find_i(html, len, "</head", i);
                if (t && (!e || t < e)) {
                    const char *tg = find_s(html, len, ">", (size_t)(t - html)), *te = tg ? find_i(html, len, "</title", (size_t)(tg - html)) : NULL;
                    if (te && !d->title[0]) text_of(tg + 1, (size_t)(te - tg - 1), d->title, sizeof(d->title));
                }
                if (e) i = (size_t)(e - html);
                continue;
            }
            if (strcmp(name, "a") == 0) {
                if (closing) {
                    if (b.in_link) {
                        doc_add_link(d, b.link_start, d->text_len, b.link_href);
                        b.in_link = 0;
                    }
                } else if (attr_val(tagbuf, tl, "href", val, sizeof(val))) {
                    web_entities(val);
                    if (b.in_link) doc_add_link(d, b.link_start, d->text_len, b.link_href);
                    b.in_link = 0;
                    if (val[0] != '#' && web_url_resolve(d->url, val, abs_url, sizeof(abs_url)) == 0) {
                        if (b.space && d->text_len > b.bstart && doc_reserve_text(d, 1) == 0) {
                            d->text[d->text_len++] = ' ';      /* the space before the link isn't part of it */
                            b.space = 0;
                        }
                        b.link_href = doc_add_str(d, abs_url);
                        b.link_start = d->text_len;
                        b.in_link = b.link_href != 0;
                    }
                }
                continue;
            }
            if (strcmp(name, "img") == 0 && !closing) {
                char src[WEB_URL_MAX * 2], alt[160], ws[16], hs[16];
                int w, h;
                src[0] = '\0';
                if (!attr_val(tagbuf, tl, "data-src", src, sizeof(src)) || !src[0]) attr_val(tagbuf, tl, "src", src, sizeof(src));
                if (!src[0] || strncmp(src, "data:", 5) == 0) {
                    char ss[WEB_URL_MAX * 2];
                    if (attr_val(tagbuf, tl, "srcset", ss, sizeof(ss)) || attr_val(tagbuf, tl, "data-srcset", ss, sizeof(ss))) {
                        char *sp = strchr(ss, ' ');
                        if (sp) *sp = '\0';
                        sf_strlcpy(src, ss, sizeof(src));
                    }
                }
                attr_val(tagbuf, tl, "width", ws, sizeof(ws));
                attr_val(tagbuf, tl, "height", hs, sizeof(hs));
                w = atoi(ws); h = atoi(hs);
                web_entities(src);
                if (d->npics < WEB_MAX_PICS && src[0] && !(w > 0 && w < 48) && !(h > 0 && h < 48) &&
                    !sf_ends_with_i(src, ".svg") && !strstr(src, ".svg?") && !sf_ends_with_i(src, ".gif") &&
                    web_url_resolve(d->url, src, abs_url, sizeof(abs_url)) == 0) {
                    WebPic *p = &d->pic[d->npics];
                    int was_link = b.in_link;
                    uint32_t lhref = b.link_href;
                    attr_val(tagbuf, tl, "alt", alt, sizeof(alt));
                    web_entities(alt);
                    squash(alt);
                    bld_flush(&b);
                    p->src = doc_add_str(d, abs_url);
                    p->alt = doc_add_str(d, alt);
                    p->w = (uint16_t)(w > 0 && w < 10000 ? w : 0);
                    p->h = (uint16_t)(h > 0 && h < 10000 ? h : 0);
                    if (p->src) {
                        doc_add_block(d, WB_PIC, 0, 0, d->npics);
                        d->npics++;
                    }
                    b.bstart = d->text_len;
                    (void)was_link; (void)lhref;
                }
                continue;
            }
            if (is_tag(name, k_block)) {
                bld_flush(&b);
                if (!closing) {
                    if (strcmp(name, "h1") == 0) b.kind = WB_H1;
                    else if (strcmp(name, "h2") == 0) b.kind = WB_H2;
                    else if (name[0] == 'h' && name[1] >= '3' && name[1] <= '6') b.kind = WB_H3;
                    else if (strcmp(name, "li") == 0 || strcmp(name, "dt") == 0) b.kind = WB_ITEM;
                    else if (strcmp(name, "blockquote") == 0) b.kind = WB_QUOTE;
                    else if (strcmp(name, "pre") == 0) { b.kind = WB_PRE; b.pre = 1; }
                    else if (strcmp(name, "hr") == 0) doc_add_block(d, WB_RULE, 0, 0, -1);
                } else if (strcmp(name, "pre") == 0) b.pre = 0;
                continue;
            }
            if (!closing && (strcmp(name, "td") == 0 || strcmp(name, "th") == 0)) {
                if (d->text_len > b.bstart) b.space = 1;
                continue;
            }
            /* anything else (span, b, em, strong...) is inline */
        }
    }
    bld_flush(&b);
    if (b.in_link) b.in_link = 0;
    drop_link_lists(d);
    web_entities(d->title);
    squash(d->title);
    free(conv);
    return d;
}
