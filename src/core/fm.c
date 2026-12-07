/* fm.c - 1.4.0: File Manager (see fm.h). */
#include "fm.h"
#include "util.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static FsEntry g_ls[FM_MAX_ENTRIES + 1];

int fm_kind_of(const char *name, int is_dir)
{
    static const char *const img[] = { ".jpg", ".jpeg", ".png", ".bmp", ".gif", NULL };
    static const char *const aud[] = { ".mp3", ".wav", ".at3", ".aac", ".ogg", ".flac", NULL };
    static const char *const vid[] = { ".mp4", ".mkv", ".avi", ".m4v", ".mov", ".wmv", ".m2ts", NULL };
    static const char *const dsk[] = { ".iso", ".bin", ".img", ".cue", ".mdf", ".ntfs[ps3iso]", ".ntfs[ps2iso]", ".ntfs[psxiso]", NULL };
    static const char *const txt[] = { ".txt", ".ini", ".xml", ".cfg", ".log", ".json", ".conf", NULL };
    int i;
    if (is_dir) return FM_K_DIR;
    if (sf_ends_with_i(name, ".pkg")) return FM_K_PKG;
    for (i = 0; img[i]; i++) if (sf_ends_with_i(name, img[i])) return FM_K_IMAGE;
    for (i = 0; aud[i]; i++) if (sf_ends_with_i(name, aud[i])) return FM_K_AUDIO;
    for (i = 0; vid[i]; i++) if (sf_ends_with_i(name, vid[i])) return FM_K_VIDEO;
    for (i = 0; dsk[i]; i++) if (sf_ends_with_i(name, dsk[i])) return FM_K_DISC;
    for (i = 0; txt[i]; i++) if (sf_ends_with_i(name, txt[i])) return FM_K_TEXT;
    return FM_K_OTHER;
}

const char *fm_device_label(const char *dev, char *buf, size_t cap)
{
    if (strcmp(dev, "dev_hdd0") == 0) return "Internal Hard Drive";
    if (strcmp(dev, "dev_bdvd") == 0) return "Disc";
    if (strncmp(dev, "dev_usb", 7) == 0 && strlen(dev) == 10) {
        snprintf(buf, cap, "USB Drive %d", atoi(dev + 7) + 1);
        return buf;
    }
    if (strcmp(dev, "dev_flash") == 0) return "System Flash (read only)";
    return "";
}

static int cmp_entry(const void *x, const void *y)
{
    const FmEntry *a = (const FmEntry *)x, *b = (const FmEntry *)y;
    int da = a->kind == FM_K_DIR || a->kind == FM_K_DEVICE, db = b->kind == FM_K_DIR || b->kind == FM_K_DEVICE;
    if (da != db) return db - da;                    /* folders first */
    return sf_stricmp(a->name, b->name);
}

/* drive order: hard drive, USB drives, disc, flash */
static int dev_rank(const char *n)
{
    if (strcmp(n, "dev_hdd0") == 0) return 0;
    if (strncmp(n, "dev_usb", 7) == 0) return 100 + atoi(n + 7);
    if (strcmp(n, "dev_bdvd") == 0) return 200;
    return 300;
}

static int cmp_dev(const void *x, const void *y)
{
    return dev_rank(((const FmEntry *)x)->name) - dev_rank(((const FmEntry *)y)->name);
}

static void list_dir(Fm *f, FsListFn list, void *ctx)
{
    int n, i;
    char lb[32];
    f->n = 0; f->truncated = 0; f->failed = 0;
    if (!f->path[0]) {
        n = list ? list(ctx, "/", g_ls, FM_MAX_ENTRIES) : -1;
        for (i = 0; i < n && f->n < FM_MAX_ENTRIES; i++) {
            if (!fm_device_label(g_ls[i].name, lb, sizeof(lb))[0]) continue;
            sf_strlcpy(f->e[f->n].name, g_ls[i].name, sizeof(f->e[0].name));
            f->e[f->n].kind = FM_K_DEVICE;
            f->e[f->n].size = 0;
            f->n++;
        }
        if (f->n == 0) {                             /* "/" not listable: the hard drive at least */
            sf_strlcpy(f->e[0].name, "dev_hdd0", sizeof(f->e[0].name));
            f->e[0].kind = FM_K_DEVICE; f->e[0].size = 0;
            f->n = 1;
        }
        qsort(f->e, (size_t)f->n, sizeof(f->e[0]), cmp_dev);
        return;
    }
    n = list ? list(ctx, f->path, g_ls, FM_MAX_ENTRIES + 1) : -1;
    if (n < 0) { f->failed = 1; return; }
    if (n > FM_MAX_ENTRIES) { n = FM_MAX_ENTRIES; f->truncated = 1; }
    for (i = 0; i < n; i++) {
        sf_strlcpy(f->e[f->n].name, g_ls[i].name, sizeof(f->e[0].name));
        f->e[f->n].kind = fm_kind_of(g_ls[i].name, g_ls[i].is_dir);
        f->e[f->n].size = g_ls[i].is_dir ? 0 : g_ls[i].size;
        f->n++;
    }
    qsort(f->e, (size_t)f->n, sizeof(f->e[0]), cmp_entry);
}

void fm_open_root(Fm *f, FsListFn list, void *ctx)
{
    f->path[0] = '\0';
    f->sel = 0;
    f->depth = 0;
    list_dir(f, list, ctx);
}

int fm_selected_path(const Fm *f, char *out, size_t cap)
{
    int n;
    if (f->sel < 0 || f->sel >= f->n) { if (cap) out[0] = '\0'; return -1; }
    n = f->path[0] ? snprintf(out, cap, "%s/%s", f->path, f->e[f->sel].name)
                   : snprintf(out, cap, "/%s", f->e[f->sel].name);
    return (n < 0 || (size_t)n >= cap) ? -1 : 0;
}

int fm_enter(Fm *f, FsListFn list, void *ctx)
{
    char p[FM_PATH_MAX];
    int k;
    if (f->sel < 0 || f->sel >= f->n) return 0;
    k = f->e[f->sel].kind;
    if (k != FM_K_DIR && k != FM_K_DEVICE) return 0;
    if (fm_selected_path(f, p, sizeof(p)) != 0) return 0;
    if (f->depth < FM_DEPTH_MAX) f->sel_stack[f->depth] = f->sel;
    f->depth++;
    sf_strlcpy(f->path, p, sizeof(f->path));
    f->sel = 0;
    list_dir(f, list, ctx);
    return 1;
}

int fm_up(Fm *f, FsListFn list, void *ctx)
{
    char *slash;
    if (!f->path[0]) return 0;
    slash = strrchr(f->path, '/');
    if (!slash || slash == f->path) f->path[0] = '\0';   /* "/dev_hdd0" -> the drives */
    else *slash = '\0';
    list_dir(f, list, ctx);
    f->depth = f->depth > 0 ? f->depth - 1 : 0;
    f->sel = (f->depth < FM_DEPTH_MAX) ? f->sel_stack[f->depth] : 0;
    if (f->sel < 0 || f->sel >= f->n) f->sel = 0;
    return 1;
}

void fm_reload(Fm *f, FsListFn list, void *ctx)
{
    int sel = f->sel;
    list_dir(f, list, ctx);
    f->sel = (sel >= 0 && sel < f->n) ? sel : 0;
}

void fm_title(const Fm *f, char *out, size_t cap)
{
    char lb[32], dev[64];
    const char *p = f->path, *rest;
    size_t dl;
    if (!p[0]) { sf_strlcpy(out, "Drives", cap); return; }
    p++;                                              /* past the first '/' */
    rest = strchr(p, '/');
    dl = rest ? (size_t)(rest - p) : strlen(p);
    if (dl >= sizeof(dev)) dl = sizeof(dev) - 1;
    memcpy(dev, p, dl); dev[dl] = '\0';
    {
        const char *l = fm_device_label(dev, lb, sizeof(lb));
        snprintf(out, cap, "%s%s", l[0] ? l : dev, rest ? rest : "");
    }
}
