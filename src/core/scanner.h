/* scanner.h - incremental (time-sliced) library scanner over an abstract FS.
 *
 * Sources are a table of roots; each root has a source kind:
 *   SRC_HDD_ISO_DIR       a folder of disc images (PS3ISO, PS2ISO, PSXISO...)
 *   SRC_HDD_GAME_FOLDERS  a folder of PS3 game folders (GAMES, GAMEZ)
 *   SRC_NTFS_INDEX        webMAN MOD's index of NTFS/exFAT drives
 *                         (/dev_hdd0/tmp/wmtmp/<name>.ntfs[PS3ISO|PSXISO]).
 *
 * NTFS: the PS3 can't read NTFS itself; webMAN MOD's prepNTFS walks every
 * NTFS drive it has mounted (any number at once) and writes, per game, a
 * pointer file "<name>.ntfs[PS3ISO]" (rawseciso arguments: a 20-byte header
 * - u64 device, u32 emu mode, u32 sections, u32 tracks - then the sections'
 * start sectors and their lengths in 512-byte sectors, big-endian) plus the
 * PS3 game's PARAM.SFO as "<name>.SFO" and its icon/cover as "<name>.PNG".
 * Those files are what webMAN mounts, so Cover Flow Pro lists them and launches
 * them like any other path. (webMAN MOD source: include/scan/prepntfs.h,
 * include/mount/rawseciso.h.) prepNTFS indexes PS3ISO, BDISO, DVDISO and
 * PSXISO folders (at the drive root and under /PS3/), not PS2ISO. */
#ifndef SF_SCANNER_H
#define SF_SCANNER_H

#include <stdint.h>
#include "library.h"
#include "discid.h"     /* ReadAtFn */

#define FS_NAME_MAX     256
#define SCAN_DIR_MAX    4096    /* entries read per directory (wmtmp holds the NTFS index + webMAN's covers) */
#define SCAN_QUEUE_MAX  64      /* subfolders queued per root (one level deep) */
#define SCAN_PATH_MAX   512

typedef struct {
    char name[FS_NAME_MAX];
    int is_dir;
    uint64_t size;
} FsEntry;

/* List a directory. Return entry count (<= max), or -1 if it can't be opened. */
typedef int (*FsListFn)(void *ctx, const char *dir, FsEntry *out, int max);

enum { SRC_HDD_ISO_DIR = 0, SRC_HDD_GAME_FOLDERS = 1, SRC_NTFS_INDEX = 2,
       SRC_HDD_INSTALLED = 3 /* 1.2: /dev_hdd0/game: games installed from PKGs (PARAM.SFO decides the console) */ };
#define INSTALLED_DIR    "/dev_hdd0/game"
#define SELF_TITLE_ID    "SPKF00001"     /* Cover Flow Pro itself (sfo.xml): never listed as a game */

/* 1.2: an installed game's PARAM.SFO: its console (PLAT_*) from CATEGORY
 * (HG = PS3, 1P = PS1 Classic, 2P = PS2 Classic), or -1 for anything that
 * isn't a game to list (game data and updates, apps, PSP minis...,
 * homebrew: a title ID that isn't 4 letters + 5 digits, Cover Flow Pro itself,
 * B... IDs from 80000 up, which homebrew uses). title / id are filled. */
int scanner_installed_kind(const unsigned char *sfo, size_t len, char *title, size_t tcap, char *id, size_t icap);
/* 1.6.5: 1 if this PARAM.SFO is a PKGi app (any fork: "PKGi" in its name or
 * title ID, any case; not game data or Cover Flow Pro itself), with its
 * title ID, name (one line) and version ("01.30" -> "1.30") */
int scanner_pkgi_kind(const unsigned char *sfo, size_t len, char *id, size_t icap, char *title, size_t tcap, char *ver, size_t vcap);

#define NTFS_INDEX_DIR   "/dev_hdd0/tmp/wmtmp"
#define NTFS_SECTOR      512u

typedef struct {
    int plat;
    const char *path;
    int kind;
} ScanRoot;

#define SCAN_PKGI_MAX 6
typedef struct { char id[16], title[64], ver[16]; } ScanPkgi;

typedef struct {
    const ScanRoot *roots;
    int nroots;
    int root_i;
    int phase;                       /* 0 = list root next, 1 = walking queued subfolders */
    char queue[SCAN_QUEUE_MAX][SCAN_PATH_MAX];
    int qn, qi;
    int found[PLAT_COUNT];
    int found_ntfs;                  /* of found[], games from NTFS drives */
    int found_pkg;                   /* 1.2: of found[], games installed from PKGs */
    ReadAtFn rd;                     /* optional: read files (NTFS sizes and title IDs) */
    void *rd_ctx;
    int dirs_listed, errors, skipped_long;
    int done;
    /* 1.6.5: the PKGi apps found in /dev_hdd0/game (any fork: its name or
     * title ID says PKGi), in the order the folders were listed */
    ScanPkgi pkgi[SCAN_PKGI_MAX];
    int npkgi;
} Scanner;

/* Default /dev_hdd0 roots. */
const ScanRoot *scanner_default_roots(int *n);

/* 1.1: FAT32 USB drives. The PS3 mounts them itself as /dev_usb000 ...
 * /dev_usb010 (NTFS / exFAT drives never show up there: those come through
 * webMAN's NTFS index). Returns base's roots plus, for each port with a
 * drive in it, its PS3ISO, GAMES, GAMEZ, PS2ISO, PSXISO and PSXGAMES folders
 * (the folders webMAN MOD plays from USB). Static storage: valid until the
 * next call. *ndrives = drives found. */
#define SCAN_USB_PORTS   11
const ScanRoot *scanner_roots_with_usb(const ScanRoot *base, int nbase, FsListFn list, void *ctx, int *n, int *ndrives);

void  scanner_begin(Scanner *s, const ScanRoot *roots, int nroots);
/* Let the scanner read files (call after scanner_begin). Without it, NTFS
 * games still show, but with no size and no title ID from their .SFO. */
void  scanner_set_reader(Scanner *s, ReadAtFn rd, void *ctx);

/* 0.9.0: total size of the files under dir, every subfolder included (a
 * folder game). Breadth first, with a ring of at most qmax pending folders
 * (more are skipped and counted in *skipped). ent / queue are the caller's
 * buffers (SCAN_DIR_MAX entries, qmax paths), so it can run on any thread.
 * Stops early when *cancel becomes non-zero. *ndirs += folders listed. */
uint64_t scanner_dir_size(FsListFn list, void *ctx, const char *dir, FsEntry *ent,
                          char (*queue)[SCAN_PATH_MAX], int qmax, volatile const int *cancel,
                          int *ndirs, int *skipped);

/* NTFS index helpers (unit tested). */
/* "Name.ntfs[PS3ISO]" -> PLAT_PS3 (PSXISO -> PLAT_PS1), stem = "Name";
 * -1 for other kinds (BDISO, DVDISO, PSPISO...) and other files. */
int      scanner_ntfs_kind(const char *name, char *stem, size_t cap);
/* Size of the image a pointer file describes (sum of its sections), 0 if
 * the file doesn't look right. */
uint64_t scanner_ntfs_size(const unsigned char *buf, size_t len);
/* Do one directory's worth of work. Returns 1 once everything is scanned. */
int   scanner_step(Scanner *s, Library *lib, FsListFn list, void *ctx);
/* Platform currently being scanned (for "Scanning PS2 games…"). */
int   scanner_platform(const Scanner *s);
float scanner_progress(const Scanner *s);

/* 1.3.0: an installed game's PARAM.SFO title made ready for title_clean (in place) */
void scanner_tidy_title(char *t);

#endif
