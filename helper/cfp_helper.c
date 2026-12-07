/*
 * cfp_helper.c - Cover Flow Pro's own VSH plugin (Stage 2 of running
 * without webMAN MOD). It lives in the XMB (VSH) after Cover Flow Pro
 * closes, so it can finish what the app asked for: start a game, PKGi or
 * a Classic. The rule: when webMAN MOD is installed Cover Flow Pro uses
 * webMAN's tools; this helper is the backup when it isn't.
 *
 * 0.1 proved the plugin runs (start / stop in HELPER_LOG). 0.2: once a
 * second it looks for a request file from the app (HELPER_REQ): a list of
 * steps (waitxmb, wait <ms>, xmb <command>) it runs through the XMB's own
 * command interface, as webMAN MOD does, then logs and removes it.
 *
 * Built with the open-source PS3DK toolchain (helper/build_helper.sh).
 * The start / stop handling follows PS3DK's samples/sprx/vsh-plugin
 * (MIT licence): a plugin loader may call module_start and module_stop
 * on a thread with no TLS and no caller (the "bare" path), so they only
 * start and join a worker thread, end with system call 41 on that path,
 * and module_stop sends the final stop report (system call 482) itself.
 * Nothing here reads TLS or calls newlib.
 */

#include <stddef.h>
#include <stdint.h>

#include <sys/file.h>
#include <sys/lv2_syscall.h>
#include <sys/moduleexport.h>
#include <sys/ppu_thread.h>
#include <sys/prx.h>
#include <sys/timer.h>

SYS_MODULE_INFO(cfp_helper, 0, 1, 0);
SYS_MODULE_START(helper_start);
SYS_MODULE_STOP(helper_stop);

#define HELPER_VERSION  "0.3.1"
#define HELPER_DIR      "/dev_hdd0/tmp/coverflowpro"
#define HELPER_LOG      HELPER_DIR "/helper.log"
#define HELPER_REQ      HELPER_DIR "/helper.req"

#define CALLER_LOADER   1u
#define CALLER_BARE     2u
#define POISON_RETURN   0xBADADD00u
#define TLS_POINTER_MIN 0x7000ull

static volatile uint32_t g_anchor = 0x43465048u;   /* .data: any address in the module, for its id */
static uint32_t g_stop;
static uint32_t g_start_caller;
static sys_ppu_thread_t g_worker;
static int32_t g_log_fd = -1;

/* --- the bare path (see the comment at the top) -------------------------------- */

static uint32_t entry_caller(uint64_t return_address)
{
	uint64_t tp;
	__asm__ __volatile__("mr %0, 13" : "=r"(tp));
	if (return_address == 0 || (return_address & 3) != 0 || (uint32_t)return_address == POISON_RETURN)
		return CALLER_BARE;
	if (tp < TLS_POINTER_MIN || tp > 0xffffffffull)
		return CALLER_BARE;
	return CALLER_LOADER;
}

static void __attribute__((noreturn)) bare_thread_exit(uint64_t code)
{
	lv2syscall1(41, code);
	__builtin_unreachable();
}

struct stop_option { uint64_t size, cmd, entry, res, entry2; };

static int32_t report_stopped(void)
{
	struct stop_option opt = { sizeof(opt), 2, 0, 0, 0 };
	int32_t id;
	{
		lv2syscall1(461, (uint64_t)(uintptr_t)&g_anchor);   /* _sys_prx_get_module_id_by_address */
		id = (int32_t)p1;
	}
	if (id < 0) return id;
	{
		lv2syscall3(482, (uint64_t)(uint32_t)id, 0, (uint64_t)(uintptr_t)&opt);   /* _sys_prx_stop_module */
		return (int32_t)p1;
	}
}

/* --- the log --------------------------------------------------------------------- */

struct line { char text[200]; uint32_t len; };

static void line_char(struct line *l, char c) { if (l->len < sizeof(l->text) - 1) l->text[l->len++] = c; }
static void line_str(struct line *l, const char *s) { while (*s) line_char(l, *s++); }
static void line_dec(struct line *l, uint32_t v)
{
	char d[10];
	int n = 0;
	do { d[n++] = (char)('0' + v % 10); v /= 10; } while (v);
	while (n > 0) line_char(l, d[--n]);
}

static void log_line(struct line *l)
{
	u64 written = 0;
	line_char(l, '\n');
	if (g_log_fd < 0) return;
	sysLv2FsWrite(g_log_fd, l->text, l->len, &written);
	sysLv2FsFsync(g_log_fd);
}

static void log_msg(const char *a, const char *b)
{
	struct line l;
	l.len = 0;
	line_str(&l, "cfp-helper: ");
	line_str(&l, a);
	if (b) line_str(&l, b);
	log_line(&l);
}

/* --- the XMB (0.2) ------------------------------------------------------------------ */

/* Imported from the XMB's "paf" library by NID (helper/paf_stub.yaml):
 * View_Find gives a loaded plugin (0 if none), plugin_GetInterface one of
 * its interfaces. explore_plugin's interface 1 runs XMB commands (its 7th
 * function, as webMAN MOD's vsh/explore_plugin.h lays it out). This is an
 * ILP32 module, like the XMB: its pointers, and the interface's function
 * pointers, are 32-bit. */
/* 0.3: helper 0.2's first call through these imports never came back (on
 * the PS3, 2026-12-07: the log stopped at "request", the XMB carried on).
 * So the helper no longer calls an import blindly. The loader fills each
 * import's stub word (paf_..._stub) with the address of the XMB function's
 * descriptor; until it does, the word holds the address of the stub's own
 * code (nidgen's layout), and calling it jumps to garbage. Each function is
 * also looked up the way webMAN MOD's getNIDfunc does (include/init/vsh.h):
 * the XMB's table of export records at *(u32 *)0x1008C + 0x984, each record
 * a library (name at +0x10, NID table at +0x14, descriptor table at +0x18,
 * count at +6). A descriptor is used only if it looks right (both words in
 * the XMB's memory). Request step "diag" logs all of it, calling nothing. */
extern uint32_t paf_F21655F3_stub, paf_23AFB290_stub;
extern char __paf_F21655F3[], __paf_23AFB290[];

typedef uint32_t (*view_find_fn)(const char *plugin_name);
typedef uint32_t *(*get_interface_fn)(uint32_t plugin, uint32_t id);

typedef struct {
	int (*unk0)(int);
	int (*unk1)(void);
	int (*unk2)(void);
	int (*unk3)(void);
	int (*unk4)(void);
	int (*unk5)(void *, int);
	int (*exec_xmb_command)(const char *, void *, int);
} explore_iface;

static int same_name(const char *a, const char *b)
{
	while (*a && *a == *b) { a++; b++; }
	return *a == *b;
}

static int in_vsh(uint32_t a) { return a >= 0x10000u && a < 0x40000000u; }

/* the descriptor of library lib's export nid, from the XMB's own table; 0 if none */
static uint32_t vsh_export(const char *lib, uint32_t nid)
{
	uint32_t table = *(volatile uint32_t *)(uintptr_t)0x1008Cu, n;
	if (!in_vsh(table)) return 0;
	table += 0x984;
	for (n = 0; n < 512; n++, table += 4) {
		uint32_t rec = *(volatile uint32_t *)(uintptr_t)table, name, nids, funcs, i;
		uint16_t count;
		if (rec == 0) break;
		if (!in_vsh(rec)) return 0;
		name = *(volatile uint32_t *)(uintptr_t)(rec + 0x10);
		if (!in_vsh(name) || !same_name((const char *)(uintptr_t)name, lib)) continue;
		nids = *(volatile uint32_t *)(uintptr_t)(rec + 0x14);
		funcs = *(volatile uint32_t *)(uintptr_t)(rec + 0x18);
		count = *(volatile uint16_t *)(uintptr_t)(rec + 6);
		if (!in_vsh(nids) || !in_vsh(funcs) || count > 4096) return 0;
		for (i = 0; i < count; i++)
			if (*(volatile uint32_t *)(uintptr_t)(nids + i * 4) == nid)
				return *(volatile uint32_t *)(uintptr_t)(funcs + i * 4);
	}
	return 0;
}

/* a descriptor worth calling: in the XMB's memory, its code address and TOC too */
static int good_opd(uint32_t opd)
{
	return in_vsh(opd) && in_vsh(((volatile uint32_t *)(uintptr_t)opd)[0]) && in_vsh(((volatile uint32_t *)(uintptr_t)opd)[1]);
}

static view_find_fn g_view_find;
static get_interface_fn g_get_interface;

static void line_hex(struct line *l, uint32_t v)
{
	int s;
	line_str(l, "0x");
	for (s = 28; s >= 0; s -= 4) line_char(l, "0123456789abcdef"[(v >> s) & 0xf]);
}

static void log_import(const char *what, uint32_t stub, uint32_t self, uint32_t table)
{
	struct line l;
	l.len = 0;
	line_str(&l, "cfp-helper: ");
	line_str(&l, what);
	line_str(&l, ": stub ");
	line_hex(&l, stub);
	line_str(&l, stub == self ? " (not filled in)" : good_opd(stub) ? " (filled in)" : " (odd)");
	line_str(&l, ", XMB table ");
	line_hex(&l, table);
	if (good_opd(table)) {
		line_str(&l, " -> code ");
		line_hex(&l, ((volatile uint32_t *)(uintptr_t)table)[0]);
		line_str(&l, " toc ");
		line_hex(&l, ((volatile uint32_t *)(uintptr_t)table)[1]);
	} else line_str(&l, " (none)");
	log_line(&l);
}

/* Pick the two functions: the filled-in import, else the XMB table's. */
static int resolve(int verbose)
{
	uint32_t s1 = paf_F21655F3_stub, s2 = paf_23AFB290_stub;
	uint32_t t1 = vsh_export("paf", 0xF21655F3u), t2 = vsh_export("paf", 0x23AFB290u);
	uint32_t o1 = good_opd(s1) && s1 != (uint32_t)(uintptr_t)__paf_F21655F3 ? s1 : good_opd(t1) ? t1 : 0;
	uint32_t o2 = good_opd(s2) && s2 != (uint32_t)(uintptr_t)__paf_23AFB290 ? s2 : good_opd(t2) ? t2 : 0;
	if (verbose) {
		log_import("View_Find", s1, (uint32_t)(uintptr_t)__paf_F21655F3, t1);
		log_import("GetInterface", s2, (uint32_t)(uintptr_t)__paf_23AFB290, t2);
	}
	g_view_find = o1 ? (view_find_fn)(uintptr_t)o1 : NULL;
	g_get_interface = o2 ? (get_interface_fn)(uintptr_t)o2 : NULL;
	return g_view_find && g_get_interface;
}

static explore_iface *explore(void)
{
	uint32_t view;
	if (!g_view_find || !g_get_interface) return NULL;
	view = g_view_find("explore_plugin");
	return view ? (explore_iface *)g_get_interface(view, 1) : NULL;
}

static void sleep_ms(uint32_t ms)
{
	while (ms > 0 && !__atomic_load_n(&g_stop, __ATOMIC_ACQUIRE)) {
		uint32_t s = ms > 50 ? 50 : ms;
		sys_timer_usleep(s * 1000);
		ms -= s;
	}
}

/* Up to a minute for the XMB to be back (its explore_plugin loaded), then
 * the same three seconds webMAN gives it to settle. */
static int wait_xmb(void)
{
	uint32_t i;
	for (i = 0; i < 120 && !__atomic_load_n(&g_stop, __ATOMIC_ACQUIRE); i++) {
		if (explore()) { sleep_ms(3000); return 1; }
		sleep_ms(500);
	}
	return 0;
}

/* --- requests from the app -------------------------------------------------------- */

static uint32_t dec(const char *s)
{
	uint32_t v = 0;
	while (*s >= '0' && *s <= '9') v = v * 10 + (uint32_t)(*s++ - '0');
	return v;
}

static int starts(const char *s, const char *p)
{
	while (*p) if (*s++ != *p++) return 0;
	return 1;
}

/* One step of a request:
 *   diag             log how the XMB functions were found (calls nothing)
 *   find <plugin>    one View_Find call, logged before and after
 *   waitxmb          wait for the XMB (after the app closes)
 *   wait <ms>        sleep
 *   xmb <command>    an XMB command, e.g. "focus_category game", "exec_push"
 * Returns 0 to go on, -1 to stop the request. */
static int run_step(const char *s)
{
	if (s[0] == '\0' || s[0] == '#') return 0;
	if (starts(s, "diag")) {
		log_msg(resolve(1) ? "diag: both functions usable" : "diag: not both functions usable: XMB steps will be skipped", NULL);
		return 0;
	}
	if (!resolve(0)) {                          /* every other step may call the XMB */
		log_msg("XMB functions not found: request dropped at ", s);
		return -1;
	}
	if (starts(s, "find ")) {
		struct line l;
		uint32_t v;
		log_msg("calling View_Find ", s + 5);
		v = g_view_find(s + 5);
		l.len = 0;
		line_str(&l, "cfp-helper: View_Find returned ");
		line_hex(&l, v);
		log_line(&l);
		return 0;
	}
	if (starts(s, "waitxmb")) {
		if (wait_xmb()) { log_msg("the XMB is back", NULL); return 0; }
		log_msg("no XMB after a minute: request dropped", NULL);
		return -1;
	}
	if (starts(s, "wait ")) { sleep_ms(dec(s + 5)); return 0; }
	if (starts(s, "xmb ")) {
		explore_iface *x = explore();
		int rc;
		if (!x || !x->exec_xmb_command) { log_msg("no XMB to send: ", s + 4); return -1; }
		rc = x->exec_xmb_command(s + 4, 0, 0);
		{
			struct line l;
			l.len = 0;
			line_str(&l, "cfp-helper: xmb ");
			line_str(&l, s + 4);
			/* 0.3.1: the XMB answers non-zero even when the command works (on the PS3
			 * focus_category game moved the XMB and returned non-zero): log the value */
			line_str(&l, " -> ");
			line_hex(&l, (uint32_t)rc);
			log_line(&l);
		}
		return 0;
	}
	log_msg("unknown step: ", s);
	return 0;
}

/* The request file: read whole, removed, then its lines run in order. */
static void check_request(void)
{
	static char buf[1024];
	int32_t fd = -1;
	u64 got = 0;
	uint32_t i, start = 0;
	if (sysLv2FsOpen(HELPER_REQ, SYS_O_RDONLY, &fd, 0, NULL, 0) != 0) return;
	if (sysLv2FsRead(fd, buf, sizeof(buf) - 1, &got) != 0) got = 0;
	sysLv2FsClose(fd);
	sysLv2FsUnlink(HELPER_REQ);                   /* first: a bad request never runs twice */
	buf[got] = '\0';
	log_msg("request", NULL);
	for (i = 0; i <= got; i++) {
		if (buf[i] == '\n' || buf[i] == '\r' || buf[i] == '\0') {
			buf[i] = '\0';
			if (run_step(buf + start) != 0) break;
			if (__atomic_load_n(&g_stop, __ATOMIC_ACQUIRE)) break;
			start = i + 1;
		}
	}
	log_msg("request done", NULL);
}

/* --- the worker ------------------------------------------------------------------ */

static void worker_main(uint64_t arg)
{
	uint32_t seconds = 0;
	int32_t fd = -1;
	struct line l;
	(void)arg;
	sysLv2FsMkdir(HELPER_DIR, 0777);
	if (sysLv2FsOpen(HELPER_LOG, SYS_O_WRONLY | SYS_O_CREAT | SYS_O_APPEND, &fd, 0666, NULL, 0) == 0)
		g_log_fd = fd;
	log_msg("start " HELPER_VERSION, g_start_caller == CALLER_BARE ? " (bare)" : " (loader)");

	while (!__atomic_load_n(&g_stop, __ATOMIC_ACQUIRE)) {
		uint32_t i;
		for (i = 0; i < 20 && !__atomic_load_n(&g_stop, __ATOMIC_ACQUIRE); i++)
			sys_timer_usleep(50 * 1000);            /* one second, in slices: a stop is seen promptly */
		if (__atomic_load_n(&g_stop, __ATOMIC_ACQUIRE)) break;
		seconds++;
		check_request();
		if (seconds % 60 == 0) {
			l.len = 0;
			line_str(&l, "cfp-helper: alive, minute ");
			line_dec(&l, seconds / 60);
			log_line(&l);
		}
	}
	log_msg("stop", NULL);
	if (g_log_fd >= 0) { sysLv2FsClose(g_log_fd); g_log_fd = -1; }
	sys_ppu_thread_exit(0);
}

/* --- module_start / module_stop ---------------------------------------------------- */

int helper_start(size_t args, void *argp)
{
	uint32_t caller = entry_caller((uint64_t)(uintptr_t)__builtin_return_address(0));
	int rc;
	(void)args; (void)argp;
	g_start_caller = caller;
	__atomic_store_n(&g_stop, 0, __ATOMIC_RELEASE);
	rc = sys_ppu_thread_create(&g_worker, worker_main, 0, 2000, 0x4000, SYS_PPU_THREAD_CREATE_JOINABLE, "cfp_helper");
	if (caller == CALLER_BARE)
		bare_thread_exit(rc == 0 ? SYS_PRX_RESIDENT : SYS_PRX_NO_RESIDENT);
	return rc == 0 ? SYS_PRX_RESIDENT : SYS_PRX_NO_RESIDENT;
}

int helper_stop(size_t args, void *argp)
{
	uint32_t caller = entry_caller((uint64_t)(uintptr_t)__builtin_return_address(0));
	uint64_t worker_exit = 0;
	(void)args; (void)argp;
	__atomic_store_n(&g_stop, 1, __ATOMIC_RELEASE);
	sys_ppu_thread_join(g_worker, &worker_exit);
	if (caller == CALLER_BARE) {
		(void)report_stopped();
		bare_thread_exit(SYS_PRX_STOP_OK);
	}
	return SYS_PRX_STOP_OK;
}
