/* scanner.c - incremental library scanner. */
#include "scanner.h"
#include "title.h"
#include "log.h"
#include "util.h"
#include "sfo.h"
#include <stdio.h>
#include <string.h>

/* 1.3.0: an installed game's PARAM.SFO title as a name: "[PROTOTYPE®2]"
 * loses its outer brackets (title_clean drops bracketed text), a '/' stays
 * ("Split/Second": title_clean took it for a folder; it is kept as byte 1 and
 * put back by title_clean) and a version at the end goes ("... 1.10") */
void scanner_tidy_title(char *t)
{
    size_t n;
    char *p;
    while (*t == ' ') memmove(t, t + 1, strlen(t));
    n = strlen(t);
    while (n > 0 && t[n - 1] == ' ') t[--n] = 0;
    if (n > 2 && t[0] == '[' && t[n - 1] == ']' && !strchr(t + 1, '[')) {
        memmove(t, t + 1, n - 2);
        t[n - 2] = 0;
        n -= 2;
    }
    {   /* " 1.10", " v1.02" at the end */
        size_t e = n, d;
        while (e > 0 && sf_isdigit(t[e - 1])) e--;
        if (e < n && e > 1 && t[e - 1] == '.') {
            d = e - 1;
            while (d > 0 && sf_isdigit(t[d - 1])) d--;
            if (d < e - 1 && d > 0 && (t[d - 1] == 'v' || t[d - 1] == 'V')) d--;
            if (d < e - 1 && d > 0 && t[d - 1] == ' ') { t[d - 1] = 0; n = d - 1; }
        }
    }
    for (p = t; *p; p++) if (*p == '/' || *p == 92) *p = 1;   /* '/' and '\\' */
}

static const ScanRoot k_roots[] = {
    { PLAT_PS1, "/dev_hdd0/PSXISO",   SRC_HDD_ISO_DIR },
    { PLAT_PS1, "/dev_hdd0/PSXGAMES", SRC_HDD_ISO_DIR },
    { PLAT_PS2, "/dev_hdd0/PS2ISO",   SRC_HDD_ISO_DIR },
    { PLAT_PS3, "/dev_hdd0/PS3ISO",   SRC_HDD_ISO_DIR },
    { PLAT_PS3, "/dev_hdd0/GAMES",    SRC_HDD_GAME_FOLDERS },
    { PLAT_PS3, "/dev_hdd0/GAMEZ",    SRC_HDD_GAME_FOLDERS },
    { PLAT_PS3, NTFS_INDEX_DIR,        SRC_NTFS_INDEX },       /* NTFS drives (PS3 + PS1), via webMAN */
    { PLAT_PS3, INSTALLED_DIR,         SRC_HDD_INSTALLED },    /* 1.2: games installed from PKGs (PS1 / PS2 / PS3) */
};

/* Scratch buffers (single scanner instance; keeps the stack small). */
static FsEntry s_ent[SCAN_DIR_MAX];
#define CUE_MAX 256
static char s_cue_title[CUE_MAX][TITLE_MAX];
static int s_cue_game[CUE_MAX];

const ScanRoot *scanner_default_roots(int *n)
{
    *n = SF_ARRAY_LEN(k_roots);
    return k_roots;
}

const ScanRoot *scanner_roots_with_usb(const ScanRoot *base, int nbase, FsListFn list, void *ctx, int *n, int *ndrives)
{
    static const struct { const char *dir; int plat, kind; } k_usb[] = {
        { "PS3ISO", PLAT_PS3, SRC_HDD_ISO_DIR }, { "GAMES", PLAT_PS3, SRC_HDD_GAME_FOLDERS },
        { "GAMEZ", PLAT_PS3, SRC_HDD_GAME_FOLDERS }, { "PS2ISO", PLAT_PS2, SRC_HDD_ISO_DIR },
        { "PSXISO", PLAT_PS1, SRC_HDD_ISO_DIR }, { "PSXGAMES", PLAT_PS1, SRC_HDD_ISO_DIR },
    };
    enum { NU = (int)(sizeof(k_usb) / sizeof(k_usb[0])), MAXR = 32 + SCAN_USB_PORTS * NU };
    static ScanRoot roots[MAXR];
    static char paths[SCAN_USB_PORTS * NU][32];
    int i, p, m = 0, np = 0;
    *ndrives = 0;
    for (i = 0; i < nbase && m < 32; i++) roots[m++] = base[i];
    for (p = 0; p < SCAN_USB_PORTS && list; p++) {
        char dev[16];
        FsEntry one;
        snprintf(dev, sizeof(dev), "/dev_usb%03d", p);
        if (list(ctx, dev, &one, 1) <= 0) continue;         /* nothing in that port (or an empty drive) */
        (*ndrives)++;
        log_printf("scan: USB drive %s", dev);
        for (i = 0; i < NU; i++) {
            snprintf(paths[np], sizeof(paths[np]), "%s/%s", dev, k_usb[i].dir);
            roots[m].plat = k_usb[i].plat;
            roots[m].path = paths[np];
            roots[m].kind = k_usb[i].kind;
            m++; np++;
        }
    }
    *n = m;
    return roots;
}

void scanner_begin(Scanner *s, const ScanRoot *roots, int nroots)
{
    memset(s, 0, sizeof(*s));
    s->roots = roots;
    s->nroots = nroots;
}

void scanner_set_reader(Scanner *s, ReadAtFn rd, void *ctx)
{
    s->rd = rd;
    s->rd_ctx = ctx;
}

int scanner_ntfs_kind(const char *name, char *stem, size_t cap)
{
    static const struct { const char *tag; int plat; } k[] = {
        { ".ntfs[PS3ISO]", PLAT_PS3 }, { ".ntfs[PSXISO]", PLAT_PS1 },
    };
    size_t n = name ? strlen(name) : 0;
    int i;
    if (cap) stem[0] = '\0';
    for (i = 0; i < SF_ARRAY_LEN(k); i++) {
        size_t lt = strlen(k[i].tag);
        if (n > lt && sf_ends_with_i(name, k[i].tag)) {
            size_t sl = n - lt;
            if (sl + 1 > cap) return -1;
            memcpy(stem, name, sl);
            stem[sl] = '\0';
            return k[i].plat;
        }
    }
    return -1;
}

static uint32_t be32(const unsigned char *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

uint64_t scanner_ntfs_size(const unsigned char *buf, size_t len)
{
    uint32_t ns, i;
    uint64_t sectors = 0;
    if (!buf || len < 20) return 0;
    ns = be32(buf + 12);
    if (ns == 0 || ns > 16384 || 20u + 8u * (size_t)ns > len) return 0;
    for (i = 0; i < ns; i++) sectors += be32(buf + 20 + 4 * (size_t)ns + 4 * (size_t)i);
    return sectors * NTFS_SECTOR;
}

static int join(char *out, size_t cap, const char *dir, const char *name);

/* webMAN's NTFS index: one pointer file per game (see scanner.h) */
static unsigned char s_ntfs_buf[64 * 1024];
static void scan_ntfs_index(Scanner *s, Library *lib, const char *dir, int n)
{
    int i;
    char path[SCAN_PATH_MAX], stem[FS_NAME_MAX], raw[FS_NAME_MAX + 24];
    for (i = 0; i < n; i++) {
        const FsEntry *e = &s_ent[i];
        uint64_t size = 0;
        char id[64] = "";
        int plat, got;
        if (e->is_dir || e->name[0] == '.') continue;
        plat = scanner_ntfs_kind(e->name, stem, sizeof(stem));
        if (plat < 0 || !join(path, sizeof(path), dir, e->name)) continue;
        if (s->rd) {
            got = s->rd(s->rd_ctx, path, 0, s_ntfs_buf, sizeof(s_ntfs_buf));
            if (got > 0) size = scanner_ntfs_size(s_ntfs_buf, (size_t)got);
            if (plat == PLAT_PS3) {                    /* title ID from the PARAM.SFO webMAN extracted */
                char sfo[SCAN_PATH_MAX];
                if (snprintf(sfo, sizeof(sfo), "%s/%s.SFO", dir, stem) < (int)sizeof(sfo)) {
                    got = s->rd(s->rd_ctx, sfo, 0, s_ntfs_buf, sizeof(s_ntfs_buf));
                    if (got > 0 && sfo_get_str(s_ntfs_buf, (size_t)got, "TITLE_ID", id, sizeof(id)) != 0) id[0] = '\0';
                }
            }
        }
        /* the display name: the stem as an .iso (webMAN may keep the ".iso"),
         * with the title ID as a tag so the library picks it up */
        {
            size_t sl = strlen(stem);
            if (sl > 4 && sf_ends_with_i(stem, ".iso")) stem[sl - 4] = '\0';
            else if (sl > 4 && (sf_ends_with_i(stem, ".bin") || sf_ends_with_i(stem, ".img"))) stem[sl - 4] = '\0';
        }
        if (id[0]) snprintf(raw, sizeof(raw), "%s [%s].iso", stem, id);
        else snprintf(raw, sizeof(raw), "%s.iso", stem);
        if (lib_add(lib, plat, path, raw, size, NULL, 0, 0, 0) >= 0) { s->found[plat]++; s->found_ntfs++; }
    }
}

static int join(char *out, size_t cap, const char *dir, const char *name)
{
    int n = snprintf(out, cap, "%s/%s", dir, name);
    return n > 0 && (size_t)n < cap;
}

/* ".iso" or ".iso.N" -> returns N (0 for plain .iso is reported as -1) */
static int iso_part(const char *name, size_t *stem_len)
{
    size_t n = strlen(name), k = n;
    while (k > 0 && sf_isdigit(name[k - 1])) k--;
    if (k < n && k >= 5 && name[k - 1] == '.' && sf_strnicmp(name + k - 5, ".iso", 4) == 0) {
        int v = 0; size_t i;
        for (i = k; i < n && v < 100000; i++) v = v * 10 + (name[i] - '0');
        *stem_len = k;          /* includes the trailing '.' */
        return v;
    }
    if (sf_ends_with_i(name, ".iso")) { *stem_len = n; return -1; }
    return -2;
}

static int is_ps1_image(const char *name)
{
    return sf_ends_with_i(name, ".bin") || sf_ends_with_i(name, ".img") ||
           sf_ends_with_i(name, ".iso") || sf_ends_with_i(name, ".mdf");
}

static void scan_iso_dir(Scanner *s, Library *lib, int plat, const char *dir, int n, int depth)
{
    int i, j, ncue = 0;
    char path[SCAN_PATH_MAX];

    for (i = 0; i < n; i++) {
        const FsEntry *e = &s_ent[i];
        if (e->name[0] == '.' ) continue;
        if (e->is_dir) {
            if (depth == 0 && s->qn < SCAN_QUEUE_MAX && join(path, sizeof(path), dir, e->name))
                sf_strlcpy(s->queue[s->qn++], path, SCAN_PATH_MAX);
            continue;
        }
        /* 1.2.1: PS2 CD games as .bin/.cue too (webMAN mounts them like PS1 ones) */
        if (plat == PLAT_PS1 || (plat == PLAT_PS2 && sf_ends_with_i(e->name, ".cue"))) {
            if (sf_ends_with_i(e->name, ".cue") && join(path, sizeof(path), dir, e->name)) {
                int gi = lib_add(lib, plat, path, e->name, e->size, NULL, 0, 0, 0);
                if (gi >= 0) {
                    s->found[plat]++;
                    if (ncue < CUE_MAX) {
                        title_clean(e->name, s_cue_title[ncue], TITLE_MAX);
                        s_cue_game[ncue] = gi;
                        ncue++;
                    }
                }
            }
        } else {
            size_t stem;
            int part = iso_part(e->name, &stem);
            if (part == -1 || part == 0) {
                uint64_t size = e->size;
                if (part == 0) {      /* split image: sum .iso.1, .iso.2 ... */
                    for (j = 0; j < n; j++) {
                        size_t st2;
                        int p2;
                        if (j == i || s_ent[j].is_dir) continue;
                        p2 = iso_part(s_ent[j].name, &st2);
                        if (p2 > 0 && st2 == stem && strncmp(s_ent[j].name, e->name, stem) == 0) size += s_ent[j].size;
                    }
                }
                if (join(path, sizeof(path), dir, e->name) &&
                    lib_add(lib, plat, path, e->name, size, NULL, 0, 0, 0) >= 0)
                    s->found[plat]++;
            }
        }
    }

    if (plat == PLAT_PS1 || plat == PLAT_PS2) {
        /* .bin/.img: attach to a .cue with the same cleaned title, else standalone
         * (PS2: its .iso files were added above) */
        for (i = 0; i < n; i++) {
            const FsEntry *e = &s_ent[i];
            char t[TITLE_MAX];
            int matched = 0;
            if (e->is_dir || e->name[0] == '.' || !is_ps1_image(e->name)) continue;
            if (plat == PLAT_PS2 && sf_ends_with_i(e->name, ".iso")) continue;
            title_clean(e->name, t, sizeof(t));
            for (j = 0; j < ncue; j++) {
                if (sf_stricmp(t, s_cue_title[j]) == 0) {
                    lib->tab[plat].games[s_cue_game[j]].size += e->size;
                    matched = 1;
                    break;
                }
            }
            if (!matched && join(path, sizeof(path), dir, e->name) &&
                lib_add(lib, plat, path, e->name, e->size, NULL, 0, 0, 0) >= 0)
                s->found[plat]++;
        }
    }
}

uint64_t scanner_dir_size(FsListFn list, void *ctx, const char *dir, FsEntry *ent,
                          char (*queue)[SCAN_PATH_MAX], int qmax, volatile const int *cancel,
                          int *ndirs, int *skipped)
{
    uint64_t total = 0;
    int head = 0, count = 0, i, n;
    if (!list || !dir || !ent || !queue || qmax <= 0) return 0;
    sf_strlcpy(queue[0], dir, SCAN_PATH_MAX);
    count = 1;
    while (count > 0) {
        char cur[SCAN_PATH_MAX];
        if (cancel && *cancel) break;
        memcpy(cur, queue[head], SCAN_PATH_MAX);
        head = (head + 1) % qmax;
        count--;
        n = list(ctx, cur, ent, SCAN_DIR_MAX);
        if (ndirs) (*ndirs)++;
        for (i = 0; i < n; i++) {
            if (!ent[i].is_dir) { total += ent[i].size; continue; }
            if (ent[i].name[0] == '.') continue;
            if (count < qmax && join(queue[(head + count) % qmax], SCAN_PATH_MAX, cur, ent[i].name)) count++;
            else if (skipped) (*skipped)++;
        }
    }
    return total;
}

static void scan_folders(Scanner *s, Library *lib, int plat, const char *dir, int n)
{
    int i;
    char path[SCAN_PATH_MAX];
    for (i = 0; i < n; i++) {
        const FsEntry *e = &s_ent[i];
        if (!e->is_dir || e->name[0] == '.') continue;
        /* size: added after loading by a background walk (0.9.0, app.c sizes_*) */
        if (join(path, sizeof(path), dir, e->name) &&
            lib_add(lib, plat, path, e->name, 0, NULL, 0, 0, GAME_DIR) >= 0)
            s->found[plat]++;
    }
}

int scanner_installed_kind(const unsigned char *sfo, size_t len, char *title, size_t tcap, char *id, size_t icap)
{
    char cat[16], raw[256];
    int i, plat, num = 0;
    size_t o = 0;
    if (tcap) title[0] = '\0';
    if (icap) id[0] = '\0';
    if (sfo_get_str(sfo, len, "CATEGORY", cat, sizeof(cat)) != 0) return -1;
    if (strcmp(cat, "HG") == 0) plat = PLAT_PS3;
    else if (strcmp(cat, "1P") == 0) plat = PLAT_PS1;
    else if (strcmp(cat, "2P") == 0) plat = PLAT_PS2;
    else return -1;                                   /* GD (data, updates), apps, minis, ... */
    if (sfo_get_str(sfo, len, "TITLE_ID", id, icap) != 0 || strlen(id) != 9) return -1;
    for (i = 0; i < 9; i++) {
        char c = id[i];
        if (i < 4 ? !(c >= 'A' && c <= 'Z') : !(c >= '0' && c <= '9')) return -1;
        if (i >= 4) num = num * 10 + (c - '0');
    }
    if (strcmp(id, SELF_TITLE_ID) == 0) return -1;
    if (id[0] == 'B' && num >= 80000) return -1;     /* multiMAN, IRISMAN & co. */
    if (sfo_get_str(sfo, len, "TITLE", raw, sizeof(raw)) != 0 || !raw[0]) return -1;
    /* one line, without the ™ / ® / © the font doesn't have */
    for (i = 0; raw[i] && o + 1 < tcap; ) {
        unsigned char c = (unsigned char)raw[i];
        if (c == 0xE2 && (unsigned char)raw[i + 1] == 0x84 && (unsigned char)raw[i + 2] == 0xA2) { i += 3; continue; }   /* ™ */
        if (c == 0xC2 && ((unsigned char)raw[i + 1] == 0xAE || (unsigned char)raw[i + 1] == 0xA9)) { i += 2; continue; }  /* ® © */
        if (c < 32) { if (o > 0 && title[o - 1] != ' ') title[o++] = ' '; i++; continue; }
        title[o++] = (char)c; i++;
    }
    while (o > 0 && title[o - 1] == ' ') o--;
    title[o] = '\0';
    return title[0] ? plat : -1;
}

static int has_pkgi(const char *s)                  /* "pkgi" in any case */
{
    size_t i;
    for (i = 0; s[i] && s[i + 1] && s[i + 2] && s[i + 3]; i++)
        if ((s[i] | 32) == 'p' && (s[i + 1] | 32) == 'k' && (s[i + 2] | 32) == 'g' && (s[i + 3] | 32) == 'i') return 1;
    return 0;
}

int scanner_pkgi_kind(const unsigned char *sfo, size_t len, char *id, size_t icap, char *title, size_t tcap, char *ver, size_t vcap)
{
    char cat[16], raw[128];
    size_t i, o = 0;
    if (icap) id[0] = '\0';
    if (tcap) title[0] = '\0';
    if (vcap) ver[0] = '\0';
    if (sfo_get_str(sfo, len, "TITLE_ID", id, icap) != 0 || !id[0]) return 0;
    if (strcmp(id, SELF_TITLE_ID) == 0) return 0;
    if (sfo_get_str(sfo, len, "TITLE", raw, sizeof(raw)) != 0) raw[0] = '\0';
    if (!has_pkgi(id) && !has_pkgi(raw)) return 0;
    if (sfo_get_str(sfo, len, "CATEGORY", cat, sizeof(cat)) == 0 && strcmp(cat, "GD") == 0) return 0;   /* its data, not the app */
    for (i = 0; raw[i] && o + 1 < tcap; i++) {      /* one line */
        unsigned char c = (unsigned char)raw[i];
        if (c < 32) { if (o > 0 && title[o - 1] != ' ') title[o++] = ' '; continue; }
        title[o++] = (char)c;
    }
    while (o > 0 && title[o - 1] == ' ') o--;
    if (tcap) title[o] = '\0';
    if (tcap && !title[0]) sf_strlcpy(title, "PKGi", tcap);
    if (vcap && sfo_get_str(sfo, len, "APP_VER", ver, vcap) == 0) {
        if (ver[0] == '0' && ver[1] >= '0' && ver[1] <= '9') memmove(ver, ver + 1, strlen(ver));   /* 01.30 -> 1.30 */
    } else if (vcap) ver[0] = '\0';
    return 1;
}

/* 1.2: /dev_hdd0/game/<ID>/PARAM.SFO for each folder. 1.6.5: and the PKGi
 * apps among them (whatever their folder is called) */
static void scan_installed(Scanner *s, Library *lib, const char *dir, int n)
{
    int i, found = 0, read = 0;
    char path[SCAN_PATH_MAX], sfo[SCAN_PATH_MAX], title[TITLE_MAX], id[16], raw[TITLE_MAX + 24];
    if (!s->rd) { log_printf("scan: installed games need a file reader, skipped"); return; }
    for (i = 0; i < n; i++) {
        const FsEntry *e = &s_ent[i];
        int got, plat;
        if (!e->is_dir || e->name[0] == '.') continue;
        if (!join(path, sizeof(path), dir, e->name) || !join(sfo, sizeof(sfo), path, "PARAM.SFO")) continue;
        got = s->rd(s->rd_ctx, sfo, 0, s_ntfs_buf, sizeof(s_ntfs_buf));
        read++;
        if (got <= 0) continue;
        if (s->npkgi < SCAN_PKGI_MAX) {
            ScanPkgi *p = &s->pkgi[s->npkgi];
            if (scanner_pkgi_kind(s_ntfs_buf, (size_t)got, p->id, sizeof(p->id), p->title, sizeof(p->title), p->ver, sizeof(p->ver))) {
                log_printf("scan: PKGi: %s \"%s\" %s (%s)", p->id, p->title, p->ver, path);
                s->npkgi++;
                continue;
            }
        }
        if (strlen(e->name) != 9) continue;           /* games: in title-ID folders */
        plat = scanner_installed_kind(s_ntfs_buf, (size_t)got, title, sizeof(title), id, sizeof(id));
        if (plat < 0) continue;
        scanner_tidy_title(title);
        snprintf(raw, sizeof(raw), "%s [%s]", title, id);
        if (lib_add(lib, plat, path, raw, 0, NULL, 0, 0, GAME_DIR | GAME_PKG) >= 0) { s->found[plat]++; found++; }
    }
    s->found_pkg += found;
    log_printf("scan: %d installed games (PKG) among %d folders in %s", found, read, dir);
}

static void process(Scanner *s, Library *lib, const ScanRoot *r, const char *dir, int depth, FsListFn list, void *ctx)
{
    int n = list(ctx, dir, s_ent, SCAN_DIR_MAX);
    s->dirs_listed++;
    if (n < 0) {
        if (depth == 0) log_printf("scan: %s not found", dir);
        else { log_printf("scan: cannot open %s", dir); s->errors++; }
        return;
    }
    if (n >= SCAN_DIR_MAX) log_printf("scan: %s has more than %d entries; extra ignored", dir, SCAN_DIR_MAX);
    log_printf("scan: %s (%d entries)", dir, n);
    switch (r->kind) {
    case SRC_HDD_GAME_FOLDERS: if (depth == 0) scan_folders(s, lib, r->plat, dir, n); break;
    case SRC_NTFS_INDEX: if (depth == 0) scan_ntfs_index(s, lib, dir, n); break;
    case SRC_HDD_INSTALLED: if (depth == 0) scan_installed(s, lib, dir, n); break;
    case SRC_HDD_ISO_DIR:
    default: scan_iso_dir(s, lib, r->plat, dir, n, depth); break;
    }
}

int scanner_step(Scanner *s, Library *lib, FsListFn list, void *ctx)
{
    const ScanRoot *r;
    if (s->done) return 1;
    if (s->root_i >= s->nroots) { s->done = 1; return 1; }
    r = &s->roots[s->root_i];
    if (s->phase == 0) {
        s->qn = 0; s->qi = 0;
        process(s, lib, r, r->path, 0, list, ctx);
        s->phase = 1;
    } else if (s->qi < s->qn) {
        process(s, lib, r, s->queue[s->qi], 1, list, ctx);
        s->qi++;
    } else {
        s->root_i++;
        s->phase = 0;
    }
    if (s->root_i >= s->nroots) s->done = 1;
    return s->done;
}

int scanner_platform(const Scanner *s)
{
    if (s->nroots <= 0) return PLAT_PS3;
    if (s->root_i >= s->nroots) return s->roots[s->nroots - 1].plat;
    return s->roots[s->root_i].plat;
}

float scanner_progress(const Scanner *s)
{
    float sub = 0.0f;
    if (s->nroots <= 0 || s->done) return 1.0f;
    if (s->phase == 1) sub = (float)(s->qi + 1) / (float)(s->qn + 1);
    return sf_clampf(((float)s->root_i + sub) / (float)s->nroots, 0.0f, 1.0f);
}
