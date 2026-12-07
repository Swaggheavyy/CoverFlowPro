/* fm.h - 1.4.0: File Manager (Settings > System > File Manager).
 *
 * A plain browser of the PS3's drives: the first page lists the drives
 * (internal hard drive, USB drives, the disc), then folders first and files
 * by name. Packages (.pkg) can be installed: the app closes and webMAN MOD
 * installs the file from the XMB (its /install_ps3 command). Nothing is
 * deleted, moved or written. */
#ifndef SF_FM_H
#define SF_FM_H

#include <stddef.h>
#include <stdint.h>
#include "scanner.h"

#define FM_MAX_ENTRIES 1024
#define FM_PATH_MAX    512
#define FM_DEPTH_MAX   24

enum { FM_K_DEVICE = 0, FM_K_DIR, FM_K_PKG, FM_K_IMAGE, FM_K_AUDIO, FM_K_VIDEO, FM_K_DISC, FM_K_TEXT, FM_K_OTHER };

typedef struct {
    char name[FS_NAME_MAX];
    int kind;               /* FM_K_* */
    uint64_t size;
} FmEntry;

typedef struct {
    char path[FM_PATH_MAX]; /* "" = the drives */
    FmEntry e[FM_MAX_ENTRIES];
    int n;
    int sel;
    int truncated;          /* the folder had more than FM_MAX_ENTRIES */
    int failed;             /* it couldn't be read */
    int depth;
    int sel_stack[FM_DEPTH_MAX];   /* the selection in each folder above, for going back */
} Fm;

int  fm_kind_of(const char *name, int is_dir);
/* a drive's name as shown ("dev_usb000" -> "USB Drive 1"); "" = not shown */
const char *fm_device_label(const char *dev, char *buf, size_t cap);
/* show the drives (list("/") is asked which exist) */
void fm_open_root(Fm *f, FsListFn list, void *ctx);
/* into the selected folder / drive: 1 = moved, 0 = it's a file */
int  fm_enter(Fm *f, FsListFn list, void *ctx);
/* one folder up: 1 = moved, 0 = already at the drives */
int  fm_up(Fm *f, FsListFn list, void *ctx);
/* read the current folder again (after a change) */
void fm_reload(Fm *f, FsListFn list, void *ctx);
/* the full path of the selected entry */
int  fm_selected_path(const Fm *f, char *out, size_t cap);
/* where the current folder is, for the title ("Internal Hard Drive / game / ...") */
void fm_title(const Fm *f, char *out, size_t cap);

#endif
