/*
 * usb_hooks.c - apresenta um toy pad (0E6F:0241) virtual para o jogo via libSceUsbd.
 *
 * PREMISSA (a confirmar no console com o log): libSceUsbd do PS4 segue a API e as
 * estruturas do libusb-1.0 (nomes sceUsbdXxx). O plugin intercepta as funções que o
 * jogo usa para enumerar/abrir/ler/escrever o dispositivo e responde por ele; as
 * chamadas para outros dispositivos USB passam para a função original.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <orbis/libkernel.h>
#include "Detour.h"
#include "ld_plugin.h"

#define TOY_VID 0x0E6F
#define TOY_PID 0x0241
#define EP_IN   0x81
#define EP_OUT  0x01

#define E_TIMEOUT   (-7)
#define E_NO_DEVICE (-4)

/* ---- estruturas no formato libusb-1.0 (ABI x86-64) ---- */
struct ld_endpoint_desc {
    uint8_t bLength, bDescriptorType, bEndpointAddress, bmAttributes;
    uint16_t wMaxPacketSize;
    uint8_t bInterval, bRefresh, bSynchAddress;
    const unsigned char *extra; int extra_length;
};
struct ld_interface_desc {
    uint8_t bLength, bDescriptorType, bInterfaceNumber, bAlternateSetting, bNumEndpoints,
            bInterfaceClass, bInterfaceSubClass, bInterfaceProtocol, iInterface;
    const struct ld_endpoint_desc *endpoint;
    const unsigned char *extra; int extra_length;
};
struct ld_interface { const struct ld_interface_desc *altsetting; int num_altsetting; };
struct ld_config_desc {
    uint8_t bLength, bDescriptorType; uint16_t wTotalLength;
    uint8_t bNumInterfaces, bConfigurationValue, iConfiguration, bmAttributes, MaxPower;
    const struct ld_interface *interface;
    const unsigned char *extra; int extra_length;
};
struct ld_transfer {
    void *dev_handle; uint8_t flags; unsigned char endpoint; unsigned char type;
    unsigned int timeout; int status; int length; int actual_length;
    void (*callback)(struct ld_transfer *); void *user_data; unsigned char *buffer;
    int num_iso_packets;
};

static const struct ld_endpoint_desc k_eps[2] = {
    { 7, 5, EP_IN,  3, 32, 1, 0, 0, NULL, 0 },
    { 7, 5, EP_OUT, 3, 32, 1, 0, 0, NULL, 0 },
};
static const struct ld_interface_desc k_if = { 9, 4, 0, 0, 2, 3, 0, 0, 0, k_eps, NULL, 0 };
static const struct ld_interface k_ifs = { &k_if, 1 };
static const struct ld_config_desc k_cfg = { 9, 2, 41, 1, 1, 0, 0x80, 250, &k_ifs, NULL, 0 };

static char fake_dev_obj[64], fake_handle_obj[64];
#define FAKE_DEV ((void *)fake_dev_obj)
#define FAKE_H   ((void *)fake_handle_obj)

/* ---- detours ---- */
#define HOOKS(X) \
    X(GetDeviceList) X(FreeDeviceList) X(GetDeviceDescriptor) X(GetActiveConfigDescriptor) \
    X(GetConfigDescriptor) X(FreeConfigDescriptor) X(Open) X(OpenDeviceWithVidPid) X(Close) \
    X(GetDevice) X(ClaimInterface) X(ReleaseInterface) X(SetConfiguration) X(GetConfiguration) \
    X(SetInterfaceAltSetting) X(ClearHalt) X(ResetDevice) X(KernelDriverActive) \
    X(DetachKernelDriver) X(AttachKernelDriver) X(ControlTransfer) X(InterruptTransfer) \
    X(BulkTransfer) X(SubmitTransfer) X(CancelTransfer) X(HandleEvents) X(HandleEventsTimeout)

#define DECL(n) static Detour d_##n; static int ok_##n;
HOOKS(DECL)

static int g_log_budget = 400;   /* limite de linhas de log de tráfego */
#define TLOG(...) do { if (g_cfg.log_usb && g_log_budget > 0) { g_log_budget--; ld_log(__VA_ARGS__); } } while (0)

static void dump32(const char *tag, const uint8_t *b, size_t n)
{
    if (!g_cfg.log_usb || g_log_budget <= 0) return;
    char s[3 * 32 + 1]; size_t i;
    for (i = 0; i < n && i < 32; i++) sprintf(s + 3 * i, "%02X ", b[i]);
    s[3 * i] = 0;
    g_log_budget--;
    ld_log("%s %s", tag, s);
}

/* ---- lista de dispositivos (anexa o pad virtual) ---- */
static struct { void **mine; void **orig; } g_lists[8];

static int64_t h_GetDeviceList(void *ctx, void ***list)
{
    typedef int64_t (*fn)(void *, void ***);
    void **orig = NULL;
    int64_t n = ok_GetDeviceList ? Detour_Stub(&d_GetDeviceList, fn, ctx, &orig) : -1;
    if (n < 0 || !orig) { orig = NULL; n = 0; }
    void **mine = (void **)malloc(sizeof(void *) * (size_t)(n + 2));
    if (!mine) return n;
    for (int64_t i = 0; i < n; i++) mine[i] = orig[i];
    mine[n] = FAKE_DEV; mine[n + 1] = NULL;
    for (int i = 0; i < 8; i++) if (!g_lists[i].mine) { g_lists[i].mine = mine; g_lists[i].orig = orig; break; }
    *list = mine;
    TLOG("GetDeviceList: %lld reais + pad virtual", (long long)n);
    return n + 1;
}

static void h_FreeDeviceList(void **list, int unref)
{
    typedef void (*fn)(void **, int);
    for (int i = 0; i < 8; i++) if (g_lists[i].mine == list) {
        if (g_lists[i].orig) Detour_Stub(&d_FreeDeviceList, fn, g_lists[i].orig, unref);
        free(list);
        g_lists[i].mine = g_lists[i].orig = NULL;
        return;
    }
    Detour_Stub(&d_FreeDeviceList, fn, list, unref);
}

static int h_GetDeviceDescriptor(void *dev, uint8_t *d)
{
    typedef int (*fn)(void *, uint8_t *);
    if (dev != FAKE_DEV) return Detour_Stub(&d_GetDeviceDescriptor, fn, dev, d);
    static const uint8_t desc[18] = { 18, 1, 0x00, 0x02, 0, 0, 0, 32, 0x6F, 0x0E, 0x41, 0x02, 0x10, 0x02, 1, 2, 3, 1 };
    memcpy(d, desc, 18);
    TLOG("GetDeviceDescriptor -> 0E6F:0241");
    return 0;
}

static int h_GetActiveConfigDescriptor(void *dev, const void **cfg)
{
    typedef int (*fn)(void *, const void **);
    if (dev != FAKE_DEV) return Detour_Stub(&d_GetActiveConfigDescriptor, fn, dev, cfg);
    *cfg = &k_cfg; return 0;
}
static int h_GetConfigDescriptor(void *dev, uint8_t idx, const void **cfg)
{
    typedef int (*fn)(void *, uint8_t, const void **);
    if (dev != FAKE_DEV) return Detour_Stub(&d_GetConfigDescriptor, fn, dev, idx, cfg);
    *cfg = &k_cfg; return 0;
}
static void h_FreeConfigDescriptor(const void *cfg)
{
    typedef void (*fn)(const void *);
    if (cfg == &k_cfg) return;
    Detour_Stub(&d_FreeConfigDescriptor, fn, cfg);
}

static int h_Open(void *dev, void **h)
{
    typedef int (*fn)(void *, void **);
    if (dev != FAKE_DEV) return Detour_Stub(&d_Open, fn, dev, h);
    *h = FAKE_H; TLOG("Open: pad virtual"); return 0;
}
static void *h_OpenDeviceWithVidPid(void *ctx, uint16_t vid, uint16_t pid)
{
    typedef void *(*fn)(void *, uint16_t, uint16_t);
    if (vid == TOY_VID && pid == TOY_PID) { TLOG("OpenDeviceWithVidPid: pad virtual"); return FAKE_H; }
    return Detour_Stub(&d_OpenDeviceWithVidPid, fn, ctx, vid, pid);
}
static void h_Close(void *h)
{
    typedef void (*fn)(void *);
    if (h == FAKE_H) { TLOG("Close"); return; }
    Detour_Stub(&d_Close, fn, h);
}
static void *h_GetDevice(void *h)
{
    typedef void *(*fn)(void *);
    return h == FAKE_H ? FAKE_DEV : Detour_Stub(&d_GetDevice, fn, h);
}

/* funções simples (h, a, b): só repassa os registradores */
typedef int (*fn_h3)(void *, int64_t, int64_t);
#define SIMPLE(n) static int h_##n(void *h, int64_t a, int64_t b) { \
    if (h == FAKE_H) { TLOG(#n " (virtual)"); return 0; } \
    return Detour_Stub(&d_##n, fn_h3, h, a, b); }
SIMPLE(ClaimInterface) SIMPLE(ReleaseInterface) SIMPLE(SetConfiguration)
SIMPLE(SetInterfaceAltSetting) SIMPLE(ClearHalt) SIMPLE(ResetDevice)
SIMPLE(KernelDriverActive) SIMPLE(DetachKernelDriver) SIMPLE(AttachKernelDriver)

static int h_GetConfiguration(void *h, int *cfg)
{
    typedef int (*fn)(void *, int *);
    if (h != FAKE_H) return Detour_Stub(&d_GetConfiguration, fn, h, cfg);
    *cfg = 1; return 0;
}

/* ---- transferências síncronas ---- */
static int do_sync(uint8_t ep, uint8_t *data, int len, int *done, unsigned timeout_ms)
{
    if (ep & 0x80) {
        unsigned waited = 0;
        uint8_t f[TP_FRAME_SIZE];
        for (;;) {
            int got;
            ld_lock(&g_lock); got = tp_host_read(&g_tp, f); ld_unlock(&g_lock);
            if (got) {
                int n = len < TP_FRAME_SIZE ? len : TP_FRAME_SIZE;
                memcpy(data, f, (size_t)n);
                if (done) *done = n;
                dump32("pad->jogo", f, TP_FRAME_SIZE);
                return 0;
            }
            if (timeout_ms && waited >= timeout_ms) { if (done) *done = 0; return E_TIMEOUT; }
            ld_usleep(1000); waited++;
            if (!timeout_ms && waited > 2000) { if (done) *done = 0; return E_TIMEOUT; }
        }
    }
    dump32("jogo->pad", data, (size_t)len);
    ld_lock(&g_lock); tp_host_write(&g_tp, data, (size_t)len); ld_unlock(&g_lock);
    if (done) *done = len;
    return 0;
}

static int h_InterruptTransfer(void *h, uint8_t ep, uint8_t *data, int len, int *done, unsigned to)
{
    typedef int (*fn)(void *, uint8_t, uint8_t *, int, int *, unsigned);
    if (h != FAKE_H) return Detour_Stub(&d_InterruptTransfer, fn, h, ep, data, len, done, to);
    return do_sync(ep, data, len, done, to);
}
static int h_BulkTransfer(void *h, uint8_t ep, uint8_t *data, int len, int *done, unsigned to)
{
    typedef int (*fn)(void *, uint8_t, uint8_t *, int, int *, unsigned);
    if (h != FAKE_H) return Detour_Stub(&d_BulkTransfer, fn, h, ep, data, len, done, to);
    return do_sync(ep, data, len, done, to);
}
static int h_ControlTransfer(void *h, uint8_t bm, uint8_t br, uint16_t wv, uint16_t wi, uint8_t *data, uint16_t wl, unsigned to)
{
    typedef int (*fn)(void *, uint8_t, uint8_t, uint16_t, uint16_t, uint8_t *, uint16_t, unsigned);
    if (h != FAKE_H) return Detour_Stub(&d_ControlTransfer, fn, h, bm, br, wv, wi, data, wl, to);
    TLOG("ControlTransfer bm=%02X br=%02X wv=%04X wi=%04X wl=%u (virtual)", bm, br, wv, wi, wl);
    if ((bm & 0x80) && data) memset(data, 0, wl);
    return wl;
}

/* ---- transferências assíncronas ---- */
#define MAXPEND 16
static struct ld_transfer *g_pend[MAXPEND];
static int g_cancel[MAXPEND];

static int h_SubmitTransfer(struct ld_transfer *t)
{
    typedef int (*fn)(struct ld_transfer *);
    if (t->dev_handle != FAKE_H) return Detour_Stub(&d_SubmitTransfer, fn, t);
    int ok = -1;
    ld_lock(&g_lock);
    for (int i = 0; i < MAXPEND; i++) if (!g_pend[i]) { g_pend[i] = t; g_cancel[i] = 0; ok = 0; break; }
    ld_unlock(&g_lock);
    TLOG("SubmitTransfer ep=%02X len=%d -> %s", t->endpoint, t->length, ok ? "FILA CHEIA" : "ok");
    return ok ? -99 : 0;
}

static int h_CancelTransfer(struct ld_transfer *t)
{
    typedef int (*fn)(struct ld_transfer *);
    if (t->dev_handle != FAKE_H) return Detour_Stub(&d_CancelTransfer, fn, t);
    ld_lock(&g_lock);
    for (int i = 0; i < MAXPEND; i++) if (g_pend[i] == t) g_cancel[i] = 1;
    ld_unlock(&g_lock);
    return 0;
}

/* completa o que for possível; devolve quantos callbacks foram chamados */
static int service_pending(void)
{
    struct ld_transfer *done[MAXPEND]; int n = 0;
    ld_lock(&g_lock);
    for (int i = 0; i < MAXPEND; i++) {
        struct ld_transfer *t = g_pend[i];
        if (!t) continue;
        if (g_cancel[i]) { t->status = 3; t->actual_length = 0; }
        else if (t->endpoint & 0x80) {
            uint8_t f[TP_FRAME_SIZE];
            if (!tp_host_read(&g_tp, f)) continue;
            int m = t->length < TP_FRAME_SIZE ? t->length : TP_FRAME_SIZE;
            memcpy(t->buffer, f, (size_t)m);
            t->actual_length = m; t->status = 0;
            dump32("pad->jogo", f, TP_FRAME_SIZE);
        } else {
            dump32("jogo->pad", t->buffer, (size_t)t->length);
            tp_host_write(&g_tp, t->buffer, (size_t)t->length);
            t->actual_length = t->length; t->status = 0;
        }
        g_pend[i] = NULL;
        done[n++] = t;
    }
    ld_unlock(&g_lock);
    for (int i = 0; i < n; i++) if (done[i]->callback) done[i]->callback(done[i]);
    return n;
}

static int pump(void *ctx, int timeout_ms)
{
    typedef int (*fn)(void *, const void *);
    static const struct { int64_t s, us; } zero = { 0, 0 };
    int waited = 0;
    for (;;) {
        int n = service_pending();
        if (ok_HandleEventsTimeout) Detour_Stub(&d_HandleEventsTimeout, fn, ctx, &zero); /* dispositivos reais */
        if (n > 0 || waited >= timeout_ms) return 0;
        ld_usleep(1000); waited++;
    }
}

static int h_HandleEventsTimeout(void *ctx, const int64_t *tv)
{
    int ms = tv ? (int)(tv[0] * 1000 + tv[1] / 1000) : 100;
    return pump(ctx, ms);
}
static int h_HandleEvents(void *ctx) { return pump(ctx, 100); }

/* ---- instalação ---- */
static void *find_sym(int mod, const char *name)
{
    void *p = NULL;
    if (mod >= 0 && sceKernelDlsym(mod, name, &p) == 0) return p;
    return NULL;
}

static int install_one(int mod, const char *sym, Detour *d, void *hook, int *ok)
{
    void *addr = find_sym(mod, sym);
    if (!addr) { ld_log("  [--] %s não encontrado na libSceUsbd", sym); *ok = 0; return 0; }
    Detour_Construct(d, DetourMode_x64);
    Detour_DetourFunction(d, (uint64_t)addr, hook);
    *ok = 1;
    ld_log("  [ok] %s @ %p", sym, addr);
    return 1;
}

int ld_usb_install(void)
{
    int mod = sceKernelLoadStartModule("libSceUsbd.sprx", 0, NULL, 0, NULL, NULL);
    if (mod < 0) mod = sceKernelLoadStartModule("/system/common/lib/libSceUsbd.sprx", 0, NULL, 0, NULL, NULL);
    ld_log("libSceUsbd: handle=%d", mod);
    if (mod < 0) return 0;
    int n = 0;
#define INST(name) n += install_one(mod, "sceUsbd" #name, &d_##name, (void *)h_##name, &ok_##name);
    HOOKS(INST)
    return n;
}

void ld_usb_remove(void)
{
#define REST(name) if (ok_##name) Detour_RestoreFunction(&d_##name);
    HOOKS(REST)
}
