/* Testes do núcleo. Compilar: make -C tests  (usa gcc/clang do PC) */
#include "../core/toypad_core.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FALHOU %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

static void hex(const char *s, uint8_t *out, size_t *n)
{
    size_t k = 0;
    while (*s) {
        if (*s == '-' || *s == ' ') { s++; continue; }
        unsigned v; sscanf(s, "%2x", &v); out[k++] = (uint8_t)v; s += 2;
    }
    *n = k;
}

static void frame(const char *h, uint8_t f[32])
{
    size_t n; memset(f, 0, 32); hex(h, f, &n);
}

static void cmd_cli(void);

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "cli")) { cmd_cli(); return 0; }

    /* 1. checksum do quadro de despertar (exemplo da documentação: 0xF7) */
    uint8_t f[32], r[32];
    frame("55-0F-B0-01-28-63-29-20-4C-45-47-4F-20-32-30-31-34-F7", f);
    CHECK(tp_checksum(f, 17) == 0xF7);

    /* 2. evento de colocar tag no pad esquerdo: exemplo da documentação */
    tp_t tp; tp_init(&tp);
    uint8_t uid[7] = { 0x04, 0x64, 0x74, 0xFA, 0x00, 0x49, 0x81 };
    uint8_t dump[TP_TAG_SIZE];
    tp_make_character_tag(dump, uid, 1);
    int id = tp_add_tag(&tp, "teste", dump);
    CHECK(id == 0);
    CHECK(tp_place(&tp, id, TP_PAD_LEFT) == 0);
    CHECK(tp_host_read(&tp, r) == 1);
    uint8_t want[32]; frame("56-0B-02-00-00-00-04-64-74-FA-00-49-81-03", want);
    CHECK(memcmp(r, want, 32) == 0);
    CHECK(tp_remove(&tp, id) == 0);
    CHECK(tp_host_read(&tp, r) == 1);
    frame("56-0B-02-00-00-01-04-64-74-FA-00-49-81-04", want);
    CHECK(memcmp(r, want, 32) == 0);

    /* 3. lista de tags (D0) com 1 tag no pad direito: exemplo da documentação */
    tp_init(&tp);
    int a = tp_add_tag(&tp, "a", dump);
    for (int i = 0; i < 2; i++) { /* ocupa os índices 0..? para chegar ao exemplo: só 1 tag, índice 0 */ }
    CHECK(tp_place(&tp, a, TP_PAD_RIGHT) == 0);
    tp_host_read(&tp, r);                                 /* descarta o evento */
    frame("55-02-D0-05-2C", f);
    CHECK(tp_host_write(&tp, f, 32) == 0);
    CHECK(tp_host_read(&tp, r) == 1);
    frame("55-03-05-30-00-8D", want);
    CHECK(memcmp(r, want, 32) == 0);

    /* 4. leitura da página 0x24 devolve os 16 bytes da tag */
    frame("55-04-D2-06-00-24-00", f);
    f[6] = tp_checksum(f, 6);
    CHECK(tp_host_write(&tp, f, 32) == 0);
    CHECK(tp_host_read(&tp, r) == 1);
    CHECK(r[0] == 0x55 && r[1] == 18 && r[2] == 0x06 && r[3] == 0x00);
    CHECK(memcmp(r + 4, dump + 4 * 0x24, 16) == 0);

    /* 5. escrita e leitura de volta */
    uint8_t w[32] = { 0x55, 0x08, 0xD3, 0x07, 0x00, 0x24, 0xDE, 0xAD, 0xBE, 0xEF };
    w[10] = tp_checksum(w, 10);
    CHECK(tp_host_write(&tp, w, 32) == 0);
    CHECK(tp_host_read(&tp, r) == 1 && r[3] == 0x00);
    CHECK(tp.box[a].dirty == 1);
    CHECK(memcmp(tp.box[a].data + 4 * 0x24, "\xDE\xAD\xBE\xEF", 4) == 0);

    /* 6. ID do personagem: cifrar e decifrar */
    uint32_t mid; int veh;
    tp_make_character_tag(dump, uid, 1234);
    CHECK(tp_tag_model_id(dump, &mid, &veh) == 0 && mid == 1234 && veh == 0);
    tp_make_vehicle_tag(dump, uid, 1123);
    CHECK(tp_tag_model_id(dump, &mid, &veh) == 0 && mid == 1123 && veh == 1);
    memset(dump, 0, sizeof dump);
    CHECK(tp_tag_model_id(dump, &mid, &veh) != 0);

    /* 7. limites: centro aceita 1; laterais aceitam 3; máx. 7 no total */
    tp_init(&tp);
    int ids[10];
    for (int i = 0; i < 10; i++) {
        uint8_t u[7] = { 0x04, (uint8_t)i, 2, 3, 4, 5, 0x80 };
        tp_make_character_tag(dump, u, 100 + i);
        ids[i] = tp_add_tag(&tp, "x", dump);
    }
    CHECK(tp_place(&tp, ids[0], TP_PAD_CENTER) >= 0);
    CHECK(tp_place(&tp, ids[1], TP_PAD_CENTER) == -1);
    CHECK(tp_place(&tp, ids[1], TP_PAD_LEFT) >= 0);
    CHECK(tp_place(&tp, ids[2], TP_PAD_LEFT) >= 0);
    CHECK(tp_place(&tp, ids[3], TP_PAD_LEFT) >= 0);
    CHECK(tp_place(&tp, ids[4], TP_PAD_LEFT) == -1);
    CHECK(tp_place(&tp, ids[4], TP_PAD_RIGHT) >= 0);
    CHECK(tp_place(&tp, ids[5], TP_PAD_RIGHT) >= 0);
    CHECK(tp_place(&tp, ids[6], TP_PAD_RIGHT) >= 0);
    CHECK(tp_place(&tp, ids[7], TP_PAD_RIGHT) == -1);
    CHECK(tp_on_pad_count(&tp) == 7);

    /* 8. despertar reemite eventos das tags que já estão no pad */
    while (tp_host_read(&tp, r)) {}
    frame("55-0F-B0-01-28-63-29-20-4C-45-47-4F-20-32-30-31-34-F7", f);
    CHECK(tp_host_write(&tp, f, 32) == 0);
    int n = 0; while (tp_host_read(&tp, r)) n++;
    CHECK(n == 1 + 7);

    printf("%d verificações, %d falhas\n", checks, fails);
    return fails ? 1 : 0;
}

/* Modo "cli": lê linhas de comandos e imprime resultados, para comparar com o node-ld.
 *   key <uid14hex>                 -> 4 palavras da chave
 *   enc <uid14hex> <idDecimal>     -> 8 bytes cifrados (páginas 0x24/0x25)
 *   req <seedHex8> <frameHex>      -> resposta do pad a um quadro (Burtle iniciado pelo B1 se houver) */
static void cmd_cli(void)
{
    char line[512];
    tp_t tp; tp_init(&tp);
    while (fgets(line, sizeof line, stdin)) {
        char op[16], a1[256], a2[256] = "";
        if (sscanf(line, "%15s %255s %255s", op, a1, a2) < 2) continue;
        if (!strcmp(op, "key") || !strcmp(op, "enc")) {
            uint8_t uid[7]; size_t n; hex(a1, uid, &n);
            uint32_t k[4]; tp_tag_key(uid, k);
            if (!strcmp(op, "key")) printf("%08x %08x %08x %08x\n", k[0], k[1], k[2], k[3]);
            else {
                uint32_t v[2] = { (uint32_t)strtoul(a2, 0, 10), (uint32_t)strtoul(a2, 0, 10) };
                tp_tea_encrypt(v, k);
                printf("%08x %08x\n", v[0], v[1]);
            }
        } else if (!strcmp(op, "req")) {
            uint8_t f[32], r[32]; frame(a1, f);
            tp_host_write(&tp, f, 32);
            while (tp_host_read(&tp, r)) { for (int i = 0; i < 32; i++) printf("%02x", r[i]); printf("\n"); }
        }
    }
}
