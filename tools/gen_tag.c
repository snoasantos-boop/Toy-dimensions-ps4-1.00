/*
 * gen_tag - gera arquivos .bin (180 bytes) de tags para o plugin.
 *
 *   gen_tag char <id> <saida.bin> [uid14hex]     personagem (id do personagem, começa em 1)
 *   gen_tag veh  <id> <saida.bin> [uid14hex]     veículo / acessório (id, ex.: 1123 = Ghost Trap)
 *   gen_tag info <arquivo.bin>                   mostra UID e ID da tag
 *
 * Sem UID informado, sorteia um UID válido (04 xx xx xx xx xx 80).
 * IDs de personagens e veículos: https://github.com/Ellerbach/LegoDimensions/wiki
 */
#include "../core/toypad_core.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int parse_uid(const char *s, uint8_t uid[7])
{
    if (strlen(s) != 14) return -1;
    for (int i = 0; i < 7; i++) { unsigned v; if (sscanf(s + 2 * i, "%2x", &v) != 1) return -1; uid[i] = (uint8_t)v; }
    return 0;
}

int main(int argc, char **argv)
{
    uint8_t uid[7], d[TP_TAG_SIZE];
    if (argc >= 3 && !strcmp(argv[1], "info")) {
        FILE *f = fopen(argv[2], "rb");
        if (!f || fread(d, 1, TP_TAG_SIZE, f) != TP_TAG_SIZE) { fprintf(stderr, "não consegui ler 180 bytes de %s\n", argv[2]); return 1; }
        fclose(f);
        uint32_t id; int veh;
        printf("UID %02X%02X%02X%02X%02X%02X%02X\n", d[0], d[1], d[2], d[4], d[5], d[6], d[7]);
        if (tp_tag_model_id(d, &id, &veh) == 0) printf("%s ID %u\n", veh ? "veículo" : "personagem", id);
        else printf("tag sem ID válido (vazia ou UID não bate com a chave)\n");
        return 0;
    }
    if (argc < 4 || (strcmp(argv[1], "char") && strcmp(argv[1], "veh"))) {
        fprintf(stderr, "uso: gen_tag char|veh <id> <saida.bin> [uid14hex]\n       gen_tag info <arquivo.bin>\n");
        return 2;
    }
    srand((unsigned)time(NULL) ^ (unsigned)(size_t)&uid);
    if (argc >= 5) { if (parse_uid(argv[4], uid)) { fprintf(stderr, "UID inválido (14 dígitos hex)\n"); return 2; } }
    else { uid[0] = 0x04; for (int i = 1; i < 6; i++) uid[i] = (uint8_t)(rand() & 0xFF); uid[6] = 0x80; }
    unsigned long id = strtoul(argv[2], NULL, 10);
    if (id == 0) { fprintf(stderr, "id inválido\n"); return 2; }
    if (!strcmp(argv[1], "char")) tp_make_character_tag(d, uid, (uint32_t)id);
    else tp_make_vehicle_tag(d, uid, (uint16_t)id);
    FILE *f = fopen(argv[3], "wb");
    if (!f || fwrite(d, 1, TP_TAG_SIZE, f) != TP_TAG_SIZE) { fprintf(stderr, "erro ao gravar %s\n", argv[3]); return 1; }
    fclose(f);
    printf("%s: UID %02X%02X%02X%02X%02X%02X%02X, ID %lu\n", argv[3], uid[0], uid[1], uid[2], uid[3], uid[4], uid[5], uid[6], id);
    return 0;
}
