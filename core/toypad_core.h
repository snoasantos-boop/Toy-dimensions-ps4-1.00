/*
 * toypad_core - emulador do LEGO Dimensions Toy Pad (PS3/PS4/Wii U, VID 0E6F PID 0241)
 *
 * Código C puro, sem dependência de console: recebe os quadros de 32 bytes que o jogo
 * escreve e devolve os quadros de 32 bytes que o toy pad real devolveria.
 * Roda no PC (tests/) e dentro do plugin do PS4 (plugin/).
 *
 * Protocolo: documentação de Ellerbach/LegoDimensions e implementação ISC do pacote node-ld.
 * Licença deste arquivo: MIT.
 */
#ifndef TOYPAD_CORE_H
#define TOYPAD_CORE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TP_FRAME_SIZE 32
#define TP_TAG_SIZE   180   /* NTAG213: 45 páginas de 4 bytes */
#define TP_MAX_BOX    64    /* tags carregadas ("toy box") */
#define TP_MAX_SLOTS  7     /* máximo de tags no pad ao mesmo tempo */
#define TP_QUEUE      64    /* fila de quadros pad -> jogo */

#define TP_PAD_BOX    0
#define TP_PAD_CENTER 1
#define TP_PAD_LEFT   2
#define TP_PAD_RIGHT  3

typedef struct {
    int      used;
    char     name[48];
    uint8_t  data[TP_TAG_SIZE];
    int      dirty;   /* o jogo gravou algo (upgrade de veículo): salvar o .bin */
    int      pad;     /* 0 = na caixa, 1..3 = no pad */
    int      index;   /* 0..6 quando está no pad */
} tp_tag_t;

typedef struct {
    tp_tag_t box[TP_MAX_BOX];
    uint8_t  queue[TP_QUEUE][TP_FRAME_SIZE];
    int      qhead, qtail;
    uint32_t bs[4];            /* estado do gerador Burtle (comandos B1/B3) */
    uint8_t  color[4][3];      /* última cor por pad (1..3) */
    int      awake;
    uint32_t rx_frames, tx_frames, bad_checksum, unknown_cmds;
    uint8_t  last_unknown_cmd;
} tp_t;

void tp_init(tp_t *tp);

/* Caixa de brinquedos */
int  tp_add_tag(tp_t *tp, const char *name, const uint8_t dump[TP_TAG_SIZE]); /* id ou -1 */
int  tp_place(tp_t *tp, int box_id, int pad);   /* devolve o índice 0..6 ou -1 */
int  tp_remove(tp_t *tp, int box_id);           /* 0 ok, -1 erro */
int  tp_on_pad_count(const tp_t *tp);

/* Transporte: o jogo escreve um quadro / lê um quadro */
int  tp_host_write(tp_t *tp, const uint8_t *buf, size_t len); /* 0 ok */
int  tp_host_read(tp_t *tp, uint8_t out[TP_FRAME_SIZE]);      /* 1 = quadro devolvido */
int  tp_pending(const tp_t *tp);

/* Criptografia / formato de tag (expostos para ferramentas e testes) */
void     tp_tea_encrypt(uint32_t v[2], const uint32_t k[4]);
void     tp_tea_decrypt(uint32_t v[2], const uint32_t k[4]);
uint32_t tp_scramble(const uint8_t uid[7], int cnt);
void     tp_tag_key(const uint8_t uid[7], uint32_t key[4]);
void     tp_make_character_tag(uint8_t dump[TP_TAG_SIZE], const uint8_t uid[7], uint32_t char_id);
void     tp_make_vehicle_tag(uint8_t dump[TP_TAG_SIZE], const uint8_t uid[7], uint16_t veh_id);
int      tp_tag_model_id(const uint8_t dump[TP_TAG_SIZE], uint32_t *id, int *is_vehicle); /* 0 ok */
uint8_t  tp_checksum(const uint8_t *p, size_t n);

#ifdef __cplusplus
}
#endif
#endif
