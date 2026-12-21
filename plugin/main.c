/*
 * legodimensions_toypad - plugin GoldHEN: toy pad virtual do LEGO Dimensions (PS4)
 * Alvo: LEGO Dimensions, versão 1.00 do jogo (configurável em config.ini).
 *
 * Pasta de trabalho no PS4: /data/GoldHEN/legodimensions/
 *   config.ini    configurações
 *   tags.txt      uma tag por linha:  arquivo.bin [center|left|right]
 *   tags/ARQ.bin   tags de 180 bytes (gere com tools/gen_tag)
 *   control.txt   comandos em tempo de execução (o plugin apaga o arquivo depois de ler)
 *   status.txt    estado atual (escrito pelo plugin)
 *   log.txt       log
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <orbis/libkernel.h>
#include "ld_plugin.h"
#include "GoldHEN.h"

/* Declaração própria: o OpenOrbis não expõe o tipo ScePthread nos headers.
 * O __asm__ liga ao símbolo real scePthreadCreate da libkernel. */
extern int ld_pthread_create(void *thread, const void *attr, void *(*entry)(void *),
                             void *arg, const char *name) __asm__("scePthreadCreate");

#define attr_public __attribute__((visibility("default")))
attr_public const char *g_pluginName = "legodimensions_toypad";
attr_public const char *g_pluginDesc = "Toy pad virtual do LEGO Dimensions";
attr_public const char *g_pluginAuth = "voce";
attr_public uint32_t g_pluginVersion = 0x00000100;

tp_t g_tp;
char g_tag_file[TP_MAX_BOX][96];
ld_config_t g_cfg = { "01.00", 1, 1, 1 };
volatile int g_lock;
static volatile int g_run = 1;

/* ---------------- utilidades ---------------- */
void ld_usleep(unsigned us) { sceKernelUsleep(us); }

void ld_log(const char *fmt, ...)
{
    FILE *f = fopen(LD_BASE_DIR "/log.txt", "a");
    if (!f) return;
    va_list ap; va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

static void trim(char *s)
{
    size_t n = strlen(s);
    while (n && (s[n - 1] == '\n' || s[n - 1] == '\r' || s[n - 1] == ' ' || s[n - 1] == '\t')) s[--n] = 0;
}

static void load_config(void)
{
    FILE *f = fopen(LD_BASE_DIR "/config.ini", "r");
    char line[128];
    if (!f) { ld_log("config.ini ausente: usando padrões"); return; }
    while (fgets(line, sizeof line, f)) {
        char *eq = strchr(line, '=');
        if (!eq || line[0] == '#' || line[0] == ';') continue;
        *eq = 0; trim(line); trim(eq + 1);
        const char *k = line, *v = eq + 1;
        if (!strcmp(k, "game_version")) { strncpy(g_cfg.game_version, v, sizeof g_cfg.game_version - 1); }
        else if (!strcmp(k, "enforce_version")) g_cfg.enforce_version = atoi(v);
        else if (!strcmp(k, "log_usb")) g_cfg.log_usb = atoi(v);
        else if (!strcmp(k, "autoplace")) g_cfg.autoplace = atoi(v);
    }
    fclose(f);
}

static int parse_pad(const char *s)
{
    if (!strcmp(s, "center") || !strcmp(s, "1")) return TP_PAD_CENTER;
    if (!strcmp(s, "left")   || !strcmp(s, "2")) return TP_PAD_LEFT;
    if (!strcmp(s, "right")  || !strcmp(s, "3")) return TP_PAD_RIGHT;
    return -1;
}

static int find_by_name(const char *name)
{
    for (int i = 0; i < TP_MAX_BOX; i++)
        if (g_tp.box[i].used && !strcmp(g_tp.box[i].name, name)) return i;
    return -1;
}

/* ---------------- tags ---------------- */
static int load_tag(const char *file)
{
    char path[160];
    uint8_t d[TP_TAG_SIZE];
    snprintf(path, sizeof path, LD_TAGS_DIR "/%s", file);
    FILE *f = fopen(path, "rb");
    if (!f) { ld_log("tag não encontrada: %s", path); return -1; }
    size_t n = fread(d, 1, TP_TAG_SIZE, f);
    fclose(f);
    if (n != TP_TAG_SIZE) { ld_log("tag inválida (%u bytes, esperado %d): %s", (unsigned)n, TP_TAG_SIZE, path); return -1; }
    int id = tp_add_tag(&g_tp, file, d);
    if (id >= 0) strncpy(g_tag_file[id], path, sizeof g_tag_file[id] - 1);
    return id;
}

static void load_tags_txt(void)
{
    FILE *f = fopen(LD_BASE_DIR "/tags.txt", "r");
    char line[160];
    if (!f) { ld_log("tags.txt ausente"); return; }
    while (fgets(line, sizeof line, f)) {
        trim(line);
        if (!line[0] || line[0] == '#') continue;
        char name[96], pad[16] = "";
        if (sscanf(line, "%95s %15s", name, pad) < 1) continue;
        int id = load_tag(name);
        if (id < 0) continue;
        int p = pad[0] ? parse_pad(pad) : 0;
        ld_log("tag %s carregada (id %d)%s", name, id, p > 0 ? " e colocada no pad" : "");
        if (p > 0 && g_cfg.autoplace) { ld_lock(&g_lock); tp_place(&g_tp, id, p); ld_unlock(&g_lock); }
    }
    fclose(f);
}

static void save_dirty_tags(void)
{
    for (int i = 0; i < TP_MAX_BOX; i++) {
        uint8_t copy[TP_TAG_SIZE]; int dirty = 0;
        ld_lock(&g_lock);
        if (g_tp.box[i].used && g_tp.box[i].dirty) { memcpy(copy, g_tp.box[i].data, TP_TAG_SIZE); g_tp.box[i].dirty = 0; dirty = 1; }
        ld_unlock(&g_lock);
        if (!dirty) continue;
        FILE *f = fopen(g_tag_file[i], "wb");
        if (f) { fwrite(copy, 1, TP_TAG_SIZE, f); fclose(f); ld_log("tag %d gravada em %s", i, g_tag_file[i]); }
    }
}

/* ---------------- controle em tempo de execução ---------------- */
static void write_status(void)
{
    FILE *f = fopen(LD_BASE_DIR "/status.txt", "w");
    if (!f) return;
    ld_lock(&g_lock);
    fprintf(f, "legodimensions_toypad %s\n", LD_VERSION);
    fprintf(f, "pad acordado: %d | quadros jogo->pad: %u | pad->jogo: %u | cmds desconhecidos: %u (último %02X) | checksum ruim: %u\n",
            g_tp.awake, g_tp.rx_frames, g_tp.tx_frames, g_tp.unknown_cmds, g_tp.last_unknown_cmd, g_tp.bad_checksum);
    for (int i = 0; i < TP_MAX_BOX; i++) {
        if (!g_tp.box[i].used) continue;
        uint32_t mid = 0; int veh = 0;
        int ok = tp_tag_model_id(g_tp.box[i].data, &mid, &veh) == 0;
        const char *where = g_tp.box[i].pad == 1 ? "centro" : g_tp.box[i].pad == 2 ? "esquerda" : g_tp.box[i].pad == 3 ? "direita" : "caixa";
        fprintf(f, "[%d] %s  %s  %s %u\n", i, g_tp.box[i].name, where, ok ? (veh ? "veiculo" : "personagem") : "sem-id", mid);
    }
    ld_unlock(&g_lock);
    fclose(f);
}

static void run_control(void)
{
    FILE *f = fopen(LD_BASE_DIR "/control.txt", "r");
    char line[160];
    if (!f) return;
    char lines[16][160]; int n = 0;
    while (n < 16 && fgets(line, sizeof line, f)) { trim(line); if (line[0]) strcpy(lines[n++], line); }
    fclose(f);
    f = fopen(LD_BASE_DIR "/control.txt", "w");      /* esvazia */
    if (f) fclose(f);
    for (int i = 0; i < n; i++) {
        char op[16], name[96] = "", arg[16] = "";
        sscanf(lines[i], "%15s %95s %15s", op, name, arg);
        if (!strcmp(op, "load")) {
            int id = find_by_name(name); if (id < 0) id = load_tag(name);
            ld_log("control: load %s -> %d", name, id);
        } else if (!strcmp(op, "place")) {
            int id = find_by_name(name); if (id < 0) id = load_tag(name);
            int p = parse_pad(arg), r = -1;
            if (id >= 0 && p > 0) { ld_lock(&g_lock); r = tp_place(&g_tp, id, p); ld_unlock(&g_lock); }
            ld_log("control: place %s %s -> %d", name, arg, r);
        } else if (!strcmp(op, "remove")) {
            int id = find_by_name(name), r = -1;
            if (id >= 0) { ld_lock(&g_lock); r = tp_remove(&g_tp, id); ld_unlock(&g_lock); }
            ld_log("control: remove %s -> %d", name, r);
        } else if (!strcmp(op, "clearlog")) {
            f = fopen(LD_BASE_DIR "/log.txt", "w"); if (f) fclose(f);
        }
    }
}

static void *control_thread(void *arg)
{
    (void)arg;
    int tick = 0;
    while (g_run) {
        sceKernelUsleep(250 * 1000);
        run_control();
        if ((tick++ % 4) == 0) { save_dirty_tags(); write_status(); }
    }
    return NULL;
}

/* ---------------- entrada do módulo ---------------- */
int attr_public module_start(size_t argc, const void *args)
{
    struct proc_info pi;
    (void)argc; (void)args;
    memset(&pi, 0, sizeof pi);
    ld_log("==== legodimensions_toypad %s ====", LD_VERSION);
    load_config();
    if (sys_sdk_proc_info(&pi) == 0)
        ld_log("processo: %s | titleid %s | versão %s", pi.name, pi.titleid, pi.version);
    else
        ld_log("não consegui ler proc_info");
    if (g_cfg.enforce_version && strncmp(pi.version, g_cfg.game_version, sizeof pi.version) != 0) {
        ld_log("versão do jogo (%s) diferente da exigida (%s). Plugin inativo. "
               "Ajuste game_version/enforce_version em config.ini.", pi.version, g_cfg.game_version);
        return 0;
    }
    tp_init(&g_tp);
    load_tags_txt();
    int n = ld_usb_install();
    ld_log("%d funções da libSceUsbd interceptadas", n);
    if (n == 0) ld_log("ERRO: nada interceptado: o jogo pode usar outra API USB.");
    void *th = NULL;
    ld_pthread_create(&th, NULL, control_thread, NULL, "ld_control");
    return 0;
}

int attr_public module_stop(size_t argc, const void *args)
{
    (void)argc; (void)args;
    g_run = 0;
    save_dirty_tags();
    ld_usb_remove();
    return 0;
}
