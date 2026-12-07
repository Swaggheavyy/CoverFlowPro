/* ps3_osk.c - the system on-screen keyboard for the Web tab (1.3.0).
 *
 * Verified against PSL1GHT ppu/include/sysutil/osk.h: oskLoadAsync(container,
 * oskParam*, oskInputFieldInfo*), oskUnloadAsync(oskCallbackReturnParam*),
 * oskSetInitialInputDevice, oskSetKeyLayoutOption, oskSetLayoutMode,
 * oskAddSupportLanguage; sysutil.h: SYSUTIL_OSK_LOADED / DONE / UNLOADED /
 * INPUT_ENTERED / INPUT_CANCELED, delivered to the registered sysutil callback
 * (main.c forwards them here). The keyboard needs a 4 MB memory container
 * while it is open. Text is UTF-16 both ways. */
#include <string.h>
#include <sys/memory.h>
#include <sysutil/osk.h>
#include <sysutil/sysutil.h>
#include "ps3_platform.h"
#include "log.h"
#include "util.h"

#define OSK_MAX_CHARS 200

static sys_mem_container_t g_cont;
static int g_have_cont;
static volatile int g_open;          /* oskLoadAsync went through, not unloaded yet */
static volatile int g_action;        /* 0 none yet, 1 entered, -1 cancelled */
static volatile int g_unloaded;
static uint16_t g_title[64], g_init[OSK_MAX_CHARS + 1], g_out[OSK_MAX_CHARS + 1];
static oskCallbackReturnParam g_ret;
static oskInputFieldInfo g_field;
static oskParam g_param;

static void to_u16(const char *s, uint16_t *out, int cap)
{
    int n = 0;
    while (s && *s && n + 1 < cap) {
        uint32_t cp = sf_utf8_next(&s);
        out[n++] = (uint16_t)(cp < 0x10000 ? cp : '?');
    }
    out[n] = 0;
}

static void to_utf8(const uint16_t *s, int n, char *out, size_t cap)
{
    size_t o = 0;
    int i;
    for (i = 0; i < n && s[i] && o + 4 < cap; i++) {
        uint32_t c = s[i];
        if (c < 0x80) out[o++] = (char)c;
        else if (c < 0x800) { out[o++] = (char)(0xC0 | (c >> 6)); out[o++] = (char)(0x80 | (c & 0x3F)); }
        else { out[o++] = (char)(0xE0 | (c >> 12)); out[o++] = (char)(0x80 | ((c >> 6) & 0x3F)); out[o++] = (char)(0x80 | (c & 0x3F)); }
    }
    out[o] = '\0';
}

/* from the sysutil callback (main.c) */
void ps3_osk_event(u64 status)
{
    switch (status) {
    case SYSUTIL_OSK_LOADED:
        break;
    case SYSUTIL_OSK_INPUT_CANCELED:
        g_action = -1;
        /* fall through: the keyboard is unloaded the same way */
    case SYSUTIL_OSK_DONE:
        if (status == SYSUTIL_OSK_DONE && g_action == 0) g_action = 1;
        memset(&g_ret, 0, sizeof(g_ret));
        g_ret.res = OSK_NO_TEXT;
        g_ret.len = OSK_MAX_CHARS;
        g_ret.str = g_out;
        oskUnloadAsync(&g_ret);
        break;
    case SYSUTIL_OSK_UNLOADED:
        g_unloaded = 1;
        break;
    default:
        break;
    }
}

int ps3_osk_open(const char *title, const char *initial)
{
    if (g_open) return -1;
    if (!g_have_cont) {
        if (sysMemContainerCreate(&g_cont, 4 * 1024 * 1024) != 0) { log_printf("osk: no memory container"); return -1; }
        g_have_cont = 1;
    }
    memset(g_out, 0, sizeof(g_out));
    to_u16(title, g_title, 64);
    to_u16(initial, g_init, OSK_MAX_CHARS + 1);
    memset(&g_field, 0, sizeof(g_field));
    g_field.message = g_title;
    g_field.startText = g_init;
    g_field.maxLength = OSK_MAX_CHARS;
    memset(&g_param, 0, sizeof(g_param));
    g_param.allowedPanels = OSK_PANEL_TYPE_ALPHABET | OSK_PANEL_TYPE_NUMERAL | OSK_PANEL_TYPE_ENGLISH | OSK_PANEL_TYPE_URL |
                            OSK_PANEL_TYPE_LATIN;
    g_param.firstViewPanel = OSK_PANEL_TYPE_ALPHABET;
    g_param.controlPoint.x = 0.0f;
    g_param.controlPoint.y = 0.0f;
    g_param.prohibitFlags = OSK_PROHIBIT_RETURN;
    oskSetInitialInputDevice(OSK_DEVICE_PAD);
    oskSetKeyLayoutOption(OSK_FULLKEY_PANEL);
    oskSetLayoutMode(OSK_LAYOUTMODE_HORIZONTAL_ALIGN_CENTER | OSK_LAYOUTMODE_VERTICAL_ALIGN_CENTER);
    g_action = 0;
    g_unloaded = 0;
    if (oskLoadAsync(g_cont, &g_param, &g_field) != 0) {
        log_printf("osk: the keyboard couldn't open");
        sysMemContainerDestroy(g_cont);
        g_have_cont = 0;
        return -1;
    }
    g_open = 1;
    log_printf("osk: open (\"%s\")", title ? title : "");
    return 0;
}

/* 0 still open, 1 text entered (out), -1 cancelled */
int ps3_osk_poll(char *out, size_t cap)
{
    if (!g_open) return -1;
    if (!g_unloaded) return 0;
    g_open = 0;
    if (g_have_cont) { sysMemContainerDestroy(g_cont); g_have_cont = 0; }
    if (g_action == 1 && g_ret.res == OSK_OK) {
        to_utf8(g_out, OSK_MAX_CHARS, out, cap);
        log_printf("osk: entered %u characters", (unsigned)strlen(out));
        return 1;
    }
    if (cap) out[0] = '\0';
    log_printf("osk: cancelled");
    return -1;
}
