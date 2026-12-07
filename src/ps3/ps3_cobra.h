/* ps3_cobra.h - 1.6.6: games mounted by Cover Flow Pro itself, without
 * webMAN MOD, through the Cobra API (syscall 8) that HEN's payload (and
 * Cobra / Mamba CFW) provides: the same calls webMAN and IRISMAN make.
 *
 * After a mount the app exits to the XMB: the game is in the disc slot at
 * the top of the Game column, where the user presses X (starting it from
 * here, exitspawn, hung HEN in 1.3.x tests, so it isn't used). */
#ifndef PS3_COBRA_H
#define PS3_COBRA_H

/* 0 if the Cobra API answers; *ver its version (e.g. 0x0850), 0 if unknown */
int ps3_cobra_version(unsigned *ver);

/* mount a PS3 disc image: "Name.iso", or "Name.iso.0" with its parts
 * .1, .2 ... beside it (FAT32 drives). Ejects what is mounted first, then
 * sends the XMB a disc-inserted event. 0 = mounted. */
int ps3_cobra_mount_ps3_iso(const char *path);

#endif
