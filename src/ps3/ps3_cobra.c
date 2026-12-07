/* ps3_cobra.c - 1.6.6: mounting games without webMAN (see ps3_cobra.h).
 *
 * The calls, from the open-source code that makes them (webMAN MOD's
 * cobra/syscall8.h, storage_ext.h, cobra.c, include/mount/mount.h and
 * eject_insert.h; Mamba's stage2/storage_ext.c; IRISMAN's cobra.c):
 *   syscall 8, opcode 0x7001  GET_VERSION2        (u16 *version)
 *                     0x7020  GET_DISC_TYPE       (u32 *real, u32 *effective, u32 *image)
 *                     0x7022  FAKE_STORAGE_EVENT  (event, param, device)
 *                     0x7024  MOUNT_PS3_DISCFILE  (count, u32 files[])
 *                     0x702C  UMOUNT_DISCFILE     ()
 * The kernel reads the file list as 32-bit user pointers (Mamba's
 * copy_user_pointer_array: u32 *input32); PSL1GHT's pointers are 64-bit,
 * so the list is built as u32 (as IRISMAN does). Every buffer the kernel
 * reads or writes is static (user memory is under 4 GB).
 * Order as webMAN's do_umount_iso + mount: eject (4, 8) if a disc shows,
 * unmount an image, mount, 2.5 ms, insert (7, 3). */
#include <ppu-lv2.h>
#include <ppu-types.h>
#include <sys/systime.h>
#include <sys/thread.h>
#include <sys/file.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "ps3_cobra.h"
#include "log.h"
#include "util.h"

#define SC_COBRA                 8
#define OP_GET_VERSION2          0x7001
#define OP_GET_DISC_TYPE         0x7020
#define OP_FAKE_STORAGE_EVENT    0x7022
#define OP_MOUNT_PS3_DISCFILE    0x7024
#define OP_UMOUNT_DISCFILE       0x702C
#define BDVD_DRIVE               0x101000000000006ULL
#define MAX_PARTS                32

static u64 uptr(const void *p) { return (u64)(u32)(u64)p; }

static s32 sc8_1(u64 op) { lv2syscall1(SC_COBRA, op); return_to_user_prog(s32); }
static s32 sc8_2(u64 op, u64 a) { lv2syscall2(SC_COBRA, op, a); return_to_user_prog(s32); }
static s32 sc8_3(u64 op, u64 a, u64 b) { lv2syscall3(SC_COBRA, op, a, b); return_to_user_prog(s32); }
static s32 sc8_4(u64 op, u64 a, u64 b, u64 c) { lv2syscall4(SC_COBRA, op, a, b, c); return_to_user_prog(s32); }

int ps3_cobra_version(unsigned *ver)
{
    static u16 v;
    s32 rc;
    v = 0;
    rc = sc8_2(OP_GET_VERSION2, uptr(&v));
    if (ver) *ver = rc == 0 ? v : 0;
    return rc == 0 ? 0 : -1;
}

static void disc_types(u32 *real, u32 *eff, u32 *img)
{
    static u32 r, e, i;
    r = e = i = 0;
    sc8_4(OP_GET_DISC_TYPE, uptr(&r), uptr(&e), uptr(&i));
    *real = r; *eff = e; *img = i;
}

static s32 fake_event(u64 ev, u64 param) { return sc8_4(OP_FAKE_STORAGE_EVENT, ev, param, BDVD_DRIVE); }

static int bdvd_there(void)
{
    sysFSStat st;
    return sysFsStat("/dev_bdvd", &st) == 0;
}

static u32 g_ejected_real;                       /* a real disc's type, kept across eject / insert */

int ps3_cobra_mount_ps3_iso(const char *path)
{
    static char names[MAX_PARTS][512];
    static u32 files32[MAX_PARTS];
    u32 real, eff, img;
    unsigned ver = 0;
    size_t len = path ? strlen(path) : 0;
    int n = 0, i;
    s32 rc;
    if (len < 5 || len + 4 >= sizeof(names[0])) return -1;
    if (ps3_cobra_version(&ver) != 0) {
        log_printf("mount: the Cobra API doesn't answer (not HEN or Cobra?): not mounted");
        return -2;
    }
    if (len > 6 && strcasecmp(path + len - 6, ".iso.0") == 0) {   /* a split image: .iso.0, .iso.1 ... */
        for (i = 0; i < MAX_PARTS; i++) {
            sysFSStat st;
            memcpy(names[i], path, len - 1);
            snprintf(names[i] + len - 1, sizeof(names[i]) - (len - 1), "%d", i);
            if (sysFsStat(names[i], &st) != 0) break;
            n++;
        }
    } else {
        sf_strlcpy(names[0], path, sizeof(names[0]));
        n = 1;
    }
    if (n == 0) { log_printf("mount: %s not found", path); return -3; }
    disc_types(&real, &eff, &img);
    log_printf("mount: Cobra API %x.%02x; the disc slot: real %u, shown %u, image %u", ver >> 8, ver & 0xFFu,
               (unsigned)real, (unsigned)eff, (unsigned)img);
    if (eff != 0) {                                  /* something shows in the disc slot: eject it */
        u32 r2, e2, i2;
        disc_types(&r2, &e2, &i2);
        g_ejected_real = r2;
        fake_event(4, 0);
        fake_event(8, 0);
        for (i = 0; i < 20 && bdvd_there(); i++) sysUsleep(50 * 1000);
        log_printf("mount: ejected (%s)", bdvd_there() ? "/dev_bdvd still there" : "/dev_bdvd gone");
    }
    if (img != 0) {
        rc = sc8_1(OP_UMOUNT_DISCFILE);
        log_printf("mount: the image mounted before unmounted (%d)", (int)rc);
    }
    for (i = 0; i < n; i++) files32[i] = (u32)uptr(names[i]);
    rc = sc8_3(OP_MOUNT_PS3_DISCFILE, (u64)n, uptr(files32));
    log_printf("mount: PS3 image %s (%d part%s): %d", path, n, n == 1 ? "" : "s", (int)rc);
    if (rc != 0) return (int)rc;
    sysUsleep(2500);
    {
        u64 param = (u64)g_ejected_real << 32;
        u32 r2, e2, i2;
        disc_types(&r2, &e2, &i2);
        g_ejected_real = r2;
        fake_event(7, 0);
        rc = fake_event(3, param);
        disc_types(&real, &eff, &img);
        log_printf("mount: disc inserted (%d); the disc slot: real %u, shown %u, image %u", (int)rc,
                   (unsigned)real, (unsigned)eff, (unsigned)img);
    }
    return 0;
}
