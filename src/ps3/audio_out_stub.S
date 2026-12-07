/* audio_out_stub.S - 1.6.1: imports of the system's audio output functions
 * (cellSysutil's cellAudioOutGetState, cellAudioOutGetConfiguration and
 * cellAudioOutConfigure), which PSL1GHT's libsysutil doesn't have.
 *
 * Laid out exactly like PSL1GHT's own import stubs (libsysutil.a sprx.o): a
 * .lib.stub entry naming the library, its function IDs (.rodata.sceFNID: the
 * first 4 bytes, little-endian, of SHA-1(name + the PS3 suffix)), a table the
 * loader fills with the functions' addresses (.data.sceFStub), a trampoline
 * per function and its descriptor in .opd. sprxlinker fills in the count.
 *
 * Why: the video set-up at start (Tiny3D's videoConfigure) restarts the HDMI
 * output; the audio output has to be configured again after it (games do so
 * at start), or some TVs and monitors get static instead of sound. */

	.section ".rodata.sceResident","a"
	.align 2
	.long 0
cfp_ao_libname:
	.string "cellSysutil"

	.section ".rodata.sceFNID","a"
	.align 2
cfp_ao_fnid:
	.long 0xf4e3caa0            /* cellAudioOutGetState */
	.long 0xed5d96af            /* cellAudioOutGetConfiguration */
	.long 0x4692ab35            /* cellAudioOutConfigure */

	.section ".data.sceFStub.cellSysutil","aw"
	.align 2
cfp_ao_stub:
cfpAudioOutGetState_stub:
	.long __cfpAudioOutGetState
cfpAudioOutGetConfiguration_stub:
	.long __cfpAudioOutGetConfiguration
cfpAudioOutConfigure_stub:
	.long __cfpAudioOutConfigure

	.section ".lib.stub","aw"
	.byte 0x2c, 0x00            /* this entry's size, reserved */
	.short 0x0001               /* version */
	.short 0x0009, 0x0000       /* attributes, functions (sprxlinker) */
	.short 0x0000, 0x0000       /* variables, TLS variables */
	.long 0
	.long cfp_ao_libname
	.long cfp_ao_fnid
	.long cfp_ao_stub
	.long 0, 0, 0, 0

#define TRAMPOLINE(name)                         \
	.section ".sceStub.text","ax";           \
	.align 3;                                \
__##name:                                        \
	mflr 0;                                  \
	std 0,16(1);                             \
	std 2,40(1);                             \
	stdu 1,-128(1);                          \
	lis 12,name##_stub@ha;                   \
	lwz 12,name##_stub@l(12);                \
	lwz 0,0(12);                             \
	lwz 2,4(12);                             \
	mtctr 0;                                 \
	bctrl;                                   \
	addi 1,1,128;                            \
	ld 2,40(1);                              \
	ld 0,16(1);                              \
	mtlr 0;                                  \
	blr;                                     \
	.section ".opd","aw";                    \
	.align 3;                                \
	.globl name;                             \
	.type name,@function;                    \
name:                                            \
	.quad __##name, .TOC.@tocbase, 0;        \
	.size name,24

TRAMPOLINE(cfpAudioOutGetState)
TRAMPOLINE(cfpAudioOutGetConfiguration)
TRAMPOLINE(cfpAudioOutConfigure)
