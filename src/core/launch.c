/* launch.c - build the webMAN MOD mount/play request (see launch.h). */
#include "launch.h"
#include "layout.h"     /* PLAT_* */
#include "util.h"
#include <stdio.h>
#include <string.h>

int launch_parse_wm_config(const unsigned char *buf, size_t len, WmConfig *cfg)
{
    memset(cfg, 0, sizeof(*cfg));
    unsigned ver;
    if (!buf || len < 585) return 0;
    ver = (unsigned)((buf[0] << 8) | buf[1]);
    if (ver != 0x1337 && !(ver == 0 && len == 1024)) return 0;
    cfg->ps1_netemu = buf[581] ? 1 : 0;
    cfg->autoplay = buf[582] ? 1 : 0;
    cfg->ps2_netemu = buf[583] ? 1 : 0;
    cfg->ps2config_off = buf[584] ? 1 : 0;
    cfg->valid = 1;
    return 1;
}

int launch_url_encode(const char *path, char *out, size_t cap)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t o = 0;
    const unsigned char *p;
    if (!path || !out || cap == 0) return -1;
    for (p = (const unsigned char *)path; *p; p++) {
        unsigned char c = *p;
        int keep = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                   c == '/' || c == '-' || c == '_' || c == '.' || c == '~' || c == '(' || c == ')' ||
                   c == '!' || c == '*' || c == '\'';
        if (keep) {
            if (o + 1 >= cap) { out[0] = '\0'; return -1; }
            out[o++] = (char)c;
        } else {
            if (o + 3 >= cap) { out[0] = '\0'; return -1; }
            out[o++] = '%'; out[o++] = hex[c >> 4]; out[o++] = hex[c & 15];
        }
    }
    out[o] = '\0';
    return 0;
}

int launch_installed_id(const char *path, char *out, size_t cap)
{
    const char *id;
    size_t n;
    int i;
    if (!out || cap < 10) return -1;
    out[0] = '\0';
    if (!path || strncmp(path, "/dev_hdd0/game/", 15) != 0) return -1;
    id = path + 15;
    n = strlen(id);
    while (n > 0 && id[n - 1] == '/') n--;            /* a trailing slash is fine */
    if (n != 9) return -1;
    for (i = 0; i < 9; i++) {
        char c = id[i];
        if (i < 4 ? !(c >= 'A' && c <= 'Z') : !(c >= '0' && c <= '9')) return -1;
    }
    memcpy(out, id, 9);
    out[9] = '\0';
    return 0;
}

int launch_build_app(const char *id, char *out, size_t cap)
{
    int i, n;
    if (!out || cap == 0) return -1;
    out[0] = '\0';
    if (!id || strlen(id) != 9) return -1;
    for (i = 0; i < 9; i++) {
        char ch = id[i];
        if (!((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9'))) return -1;
    }
    n = snprintf(out, cap, "/wait.ps3?xmb;/wait.ps3?2;/play.ps3?%s", id);
    if (n < 0 || (size_t)n >= cap) { out[0] = '\0'; return -1; }
    return 0;
}

int launch_build(const LaunchReq *req, const WmConfig *wm, char *out, size_t cap)
{
    char enc[LAUNCH_CMD_MAX];
    const char *emu = NULL;
    int wm_valid = wm && wm->valid, n;
    if (!out || cap == 0) return -1;
    out[0] = '\0';
    if (!req || !req->path || !req->path[0] || req->path[0] != '/') return -1;
    if (req->plat < PLAT_PS1 || req->plat > PLAT_PS3) return -1;
    if (req->installed) {
        /* 1.2.3: an installed PS3 game is started with webMAN's
         * /play.ps3?<TITLE_ID> (include/cmd/pad_combo_play.h): webMAN maps
         * /app_home/PS3_GAME to /dev_hdd0/game/<ID> and presses the XMB's
         * "/app_home" icon. That icon has to be on the XMB: on HEN, HFW Tools >
         * Maintenance > Toggle app_home Support. Without it the press lands on
         * whatever is selected (Cover Flow Pro, just closed) and that restarts.
         * Tested on HEN 3.6.0 / 4.93 / webMAN 1.47.48 with the toggle on.
         * (1.2.2's /play.ps3?col=game&seg=<ID> didn't find the game's icon.)
         * Installed PS1 / PS2 Classics have no EBOOT.BIN (only ISO.BIN.EDAT /
         * .ENC) so app_home can't start them: -1, the caller says so.
         * There's nothing to mount, so it always starts (Auto-play and
         * Offline mode don't apply). */
        char id[16];
        if (req->plat != PLAT_PS3) return -1;
        if (launch_installed_id(req->path, id, sizeof(id)) != 0) return -1;
        n = snprintf(out, cap, "/wait.ps3?xmb;/wait.ps3?2;/play.ps3?%s", id);
        if (n < 0 || (size_t)n >= cap) { out[0] = '\0'; return -1; }
        return 0;
    }
    if (launch_url_encode(req->path, enc, sizeof(enc)) != 0) return -1;
    if (req->plat == PLAT_PS1) {
        emu = req->emulator == 1 ? "ps1_netemu.self" : "ps1_emu.self";
    } else if (req->plat == PLAT_PS2) {
        if (req->emulator == 1) emu = "ps2_netemu.self";
        else if (wm_valid) emu = wm->ps2_netemu ? "ps2_netemu.self" : "ps2_emu.self";   /* the user's webMAN default */
    }
    n = snprintf(out, cap, "/wait.ps3?xmb;/mount_ps3%s?random=0%s%s%s%s",
                 enc,
                 (req->offline && req->plat != PLAT_PS1) ? "&offline=1" : "",
                 emu ? "&emu=" : "", emu ? emu : "",
                 (req->autoplay && !(wm_valid && wm->autoplay)) ? ";/wait.ps3?2;/play.ps3" : "");
    if (n < 0 || (size_t)n >= cap || n >= LAUNCH_CMD_MAX - 64) { out[0] = '\0'; return -1; }
    return 0;
}

/* ------------------------------------------------------------------ */
/* PS2 CONFIG files                                                    */

const char *ps2cfg_name(int type)
{
    static const char *const n[PS2CFG_COUNT + 1] = { "Auto", "CUSTOM", "NET", "GX", "SOFT", "PS2 Config app", "game's own file" };
    return (type >= 0 && type <= PS2CFG_COUNT) ? n[type] : "Auto";
}

int ps2cfg_is_iso(const char *path)
{
    return path && (sf_ends_with_i(path, ".iso") || sf_ends_with_i(path, ".iso.0"));
}

int ps2cfg_game_id(const char *id, char *out, size_t cap)
{
    char c[10];
    int n = 0, i;
    if (!out || cap < 12) return 0;
    out[0] = '\0';
    if (!id) return 0;
    for (; *id && n < 9; id++) {
        char ch = *id;
        if (ch == '_' || ch == '-' || ch == '.' || ch == ' ') continue;
        if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 32);
        if (n < 4 ? !(ch >= 'A' && ch <= 'Z') : !(ch >= '0' && ch <= '9')) return 0;
        c[n++] = ch;
    }
    for (; *id; id++) if (*id != '_' && *id != '-' && *id != '.' && *id != ' ') return 0;   /* nothing after it */
    if (n != 9) return 0;
    for (i = 0; i < 4; i++) out[i] = c[i];
    out[4] = '_'; out[5] = c[4]; out[6] = c[5]; out[7] = c[6]; out[8] = '.'; out[9] = c[7]; out[10] = c[8]; out[11] = '\0';
    return 1;
}

int ps2cfg_find(int type, const char *gid, IsFileFn is_file, void *ctx, char *out, size_t cap)
{
    static const char *const dir[5] = { "", "CUSTOM", "NET", "GX", "SOFT" };
    if (!gid || !gid[0] || !is_file || !out || cap == 0) return 0;
    out[0] = '\0';
    if (type == PS2CFG_APP) {
        snprintf(out, cap, "%s/%s.CONFIG", PS2CFG_APP_DIR, gid);
        if (is_file(ctx, out)) return 1;
    } else if (type >= PS2CFG_CUSTOM && type <= PS2CFG_SOFT) {
        snprintf(out, cap, "%s/CONFIG/%s/%s.CONFIG", PS2CFG_APP_DIR, dir[type], gid);
        if (is_file(ctx, out)) return 1;
        snprintf(out, cap, "%s/CONFIG/%s/%s.CONFIG", PS2CFG_MGZ_DIR, dir[type], gid);
        if (is_file(ctx, out)) return 1;
    }
    out[0] = '\0';
    return 0;
}

/* ------------------------------------------------------------------ */
/* 1.2.5: installed PS1 / PS2 Classics through an XMB folder (launch.h) */

/* a title ID the XMB folder can look for: 9 capital letters / digits
 * (BLUS30443, SCES13840; 1.3.0: also homebrew like NP00PKGI3) */
static int id_is_title(const char *id)
{
    int i;
    if (!id || strlen(id) != 9) return 0;
    for (i = 0; i < 9; i++) {
        char c = id[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) return 0;
    }
    return 1;
}

/* find needle in the first len bytes of s */
static const char *mem_find(const char *s, size_t len, const char *needle, size_t from)
{
    size_t n = strlen(needle), i;
    if (n == 0 || len < n) return NULL;
    for (i = from; i + n <= len; i++) if (memcmp(s + i, needle, n) == 0) return s + i;
    return NULL;
}

int launch_xmb_strip(const char *in, size_t len, char *out, size_t cap)
{
    static const char *const t_open = "<T key=\"" XMB_SF_KEY "\">";
    static const char *const q_key = "key=\"" XMB_SF_KEY "\"";
    size_t i = 0, o = 0;
    if (!in || !out) return -1;
    while (i < len) {
        const char *rest = in + i;
        size_t left = len - i, skip = 0;
        if (left >= strlen(t_open) && memcmp(rest, t_open, strlen(t_open)) == 0) {
            const char *end = mem_find(in, len, "</T>", i);
            if (end) skip = (size_t)(end - rest) + 4;
        } else if (left >= 3 && memcmp(rest, "<Q ", 3) == 0) {
            const char *end = mem_find(in, len, "/>", i), *k = mem_find(in, len, q_key, i);
            if (end && k && k < end) skip = (size_t)(end - rest) + 2;
        }
        if (skip) {
            i += skip;
            if (i < len && in[i] == '\r') i++;
            if (i < len && in[i] == '\n') i++;
            continue;
        }
        if (o + 1 >= cap) return -1;
        out[o++] = in[i++];
    }
    out[o] = '\0';
    return (int)o;
}

int launch_xmb_add(const char *in, size_t len, const char *title_id, char *out, size_t cap)
{
    char t[256], q[320];
    const char *a, *it;
    int n, tl, ql;
    size_t pa, pi;
    if (!in || !out || !id_is_title(title_id)) return -1;
    n = launch_xmb_strip(in, len, out, cap);
    if (n < 0) return -1;
    /* only webMAN's own file: its webMAN Games entry, attributes then items */
    if (!mem_find(out, (size_t)n, "key=\"mgames\"", 0)) return -1;
    a = mem_find(out, (size_t)n, "<A>", 0);
    it = mem_find(out, (size_t)n, "<I>", 0);
    if (!a || !it || it < a) return -1;
    tl = snprintf(t, sizeof(t), "<T key=\"" XMB_SF_KEY "\"><P key=\"icon_rsc\"><>item_tex_ps3util</></P>"
                  "<P key=\"title\"><>Cover Flow Pro</></P><P key=\"info\"><>Last game started from Cover Flow Pro</></P></T>");
    ql = snprintf(q, sizeof(q), "<Q class=\"type:x-xmb/folder-pixmap\" key=\"" XMB_SF_KEY "\" attr=\"" XMB_SF_KEY "\" "
                  "src=\"xcb://localhost/query?limit=2048&table=MMS_MEDIA_TYPE_HDD&genre=Game&cond=Ae+Game:Game.titleId %s\"/>",
                  title_id);
    if (tl <= 0 || ql <= 0 || (size_t)(n + tl + ql) + 1 > cap) return -1;
    pa = (size_t)(a - out) + 3;
    pi = (size_t)(it - out) + 3;
    /* the item first (it's further in), then the attributes */
    memmove(out + pi + ql, out + pi, (size_t)n - pi + 1);
    memcpy(out + pi, q, (size_t)ql);
    n += ql;
    memmove(out + pa + tl, out + pa, (size_t)n - pa + 1);
    memcpy(out + pa, t, (size_t)tl);
    n += tl;
    return n;
}

int launch_build_xmb_folder(char *out, size_t cap)
{
    /* wait for the XMB (it reads fb.xml again as this app exits), then the
     * Game column, its webMAN entry (the folder is first), open it, X.
     * 1.3.2 tested shorter: "reload_category game" doesn't make the XMB read
     * fb.xml again, and right after a game the XMB puts its focus back on that
     * game while it rebuilds the column, so the 6 s wait stays. The folder's
     * one item can take more than 3 s to come up: on 2026-11-28 the ✖ 3 s
     * after open_list was lost (PKGi sat selected in the open folder), so 5 s */
    int n = snprintf(out, cap, "/wait.ps3?xmb;/wait.ps3?6;/xmb.ps3$close_all_list;"
                     "/xmb.ps3$focus_category%%20game;/wait.ps3?1;"
                     "/xmb.ps3$focus_segment_index%%20xmb_app3;/wait.ps3?1;"
                     "/xmb.ps3$open_list%%20nocheck;/wait.ps3?5;/pad.ps3?cross");
    if (n < 0 || (size_t)n >= cap) { if (cap) out[0] = '\0'; return -1; }
    return 0;
}
