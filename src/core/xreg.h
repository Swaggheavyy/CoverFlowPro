/* xreg.h - reading a text value from the PS3's settings file,
 * /dev_flash2/etc/xRegistry.sys (1.4.1: the web browser's home page, pinned
 * in the Web tab's Saved Sites). Read only: the file is never written.
 *
 * Layout (big-endian):
 *   0x00000  16-byte header
 *   0x00010  the names: [2 hash][2 length][1 type][name][0], one after another
 *   0x10000  the values: [2 flags][2 name offset from 0x10][2 ?][2 length][1 type]
 *            [value][0], up to the end mark AA BB CC DD EE. Type 2 = text. */
#ifndef SF_XREG_H
#define SF_XREG_H

#include <stddef.h>
#include <stdint.h>

#define XREG_PATH "/dev_flash2/etc/xRegistry.sys"
#define XREG_SIZE (256u * 1024u)

/* The first text value whose name ends with `suffix` (e.g. "/browser/homeUri",
 * found under /setting/user/<id>/browser/) and isn't empty. 0 = found. */
int xreg_get_str(const uint8_t *buf, size_t len, const char *suffix, char *out, size_t cap);

#endif
