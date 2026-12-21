/* toypad_core - ver toypad_core.h */
#include "toypad_core.h"
#include <string.h>

/* Chave TEA fixa usada pelo toy pad nos comandos B1/B3/D4 (da implementação node-ld) */
static const uint8_t PAD_KEY_BYTES[16] = {
    0x55, 0xFE, 0xF6, 0xB0, 0x62, 0xBF, 0x0B, 0x41,
    0xC9, 0xB3, 0x7C, 0xB4, 0x97, 0x3E, 0x29, 0x7B
};

enum {
    CMD_WAKE = 0xB0, CMD_SEED = 0xB1, CMD_CHAL = 0xB3,
    CMD_COL = 0xC0, CMD_GETCOL = 0xC1, CMD_FADE = 0xC2, CMD_FLASH = 0xC3,
    CMD_FADRD = 0xC4, CMD_FADAL = 0xC6, CMD_FLSAL = 0xC7, CMD_COLAL = 0xC8,
    CMD_TGLST = 0xD0, CMD_READ = 0xD2, CMD_WRITE = 0xD3, CMD_MODEL = 0xD4,
    CMD_PWD = 0xE1, CMD_ACTIVE = 0xE5, CMD_LEDSQ = 0xFF
};

/* ---------- utilidades ---------- */
static uint32_t rd32le(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t rd32be(const uint8_t *p) { return (uint32_t)p[3] | (uint32_t)p[2] << 8 | (uint32_t)p[1] << 16 | (uint32_t)p[0] << 24; }
static void wr32le(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
static void wr32be(uint8_t *p, uint32_t v) { p[3] = v; p[2] = v >> 8; p[1] = v >> 16; p[0] = v >> 24; }
static uint32_t rotl32(uint32_t a, int b) { return (a << b) | (a >> (32 - b)); }
static uint32_t rotr32(uint32_t a, int b) { return (a >> b) | (a << (32 - b)); }

uint8_t tp_checksum(const uint8_t *p, size_t n)
{
    uint32_t s = 0;
    for (size_t i = 0; i < n; i++) s += p[i];
    return (uint8_t)s;
}

/* ---------- TEA (32 rodadas, palavras little-endian) ---------- */
void tp_tea_encrypt(uint32_t v[2], const uint32_t k[4])
{
    uint32_t v0 = v[0], v1 = v[1], sum = 0;
    for (int i = 0; i < 32; i++) {
        sum += 0x9E3779B9u;
        v0 += ((v1 << 4) + k[0]) ^ (v1 + sum) ^ ((v1 >> 5) + k[1]);
        v1 += ((v0 << 4) + k[2]) ^ (v0 + sum) ^ ((v0 >> 5) + k[3]);
    }
    v[0] = v0; v[1] = v1;
}

void tp_tea_decrypt(uint32_t v[2], const uint32_t k[4])
{
    uint32_t v0 = v[0], v1 = v[1], sum = 0xC6EF3720u;
    for (int i = 0; i < 32; i++) {
        v1 -= ((v0 << 4) + k[2]) ^ (v0 + sum) ^ ((v0 >> 5) + k[3]);
        v0 -= ((v1 << 4) + k[0]) ^ (v1 + sum) ^ ((v1 >> 5) + k[1]);
        sum -= 0x9E3779B9u;
    }
    v[0] = v0; v[1] = v1;
}

static void pad_key(uint32_t k[4])
{
    for (int i = 0; i < 4; i++) k[i] = rd32le(PAD_KEY_BYTES + 4 * i);
}

static void pad_encrypt8(uint8_t b[8])
{
    uint32_t k[4], v[2];
    pad_key(k);
    v[0] = rd32le(b); v[1] = rd32le(b + 4);
    tp_tea_encrypt(v, k);
    wr32le(b, v[0]); wr32le(b + 4, v[1]);
}

static void pad_decrypt8(uint8_t b[8])
{
    uint32_t k[4], v[2];
    pad_key(k);
    v[0] = rd32le(b); v[1] = rd32le(b + 4);
    tp_tea_decrypt(v, k);
    wr32le(b, v[0]); wr32le(b + 4, v[1]);
}

/* ---------- Burtle (gerador pseudo-aleatório dos comandos B1/B3) ---------- */
static void burtle_init(uint32_t x[4], uint32_t seed)
{
    x[0] = 0xF1EA5EEDu; x[1] = x[2] = x[3] = seed;
    for (int i = 0; i < 42; i++) {
        uint32_t e = x[0] - rotl32(x[1], 21);
        x[0] = x[1] ^ rotl32(x[2], 19);
        x[1] = x[2] + rotl32(x[3], 6);
        x[2] = x[3] + e;
        x[3] = e + x[0];
    }
}

static uint32_t burtle_rand(uint32_t x[4])
{
    uint32_t e = x[0] - rotl32(x[1], 21);
    x[0] = x[1] ^ rotl32(x[2], 19);
    x[1] = x[2] + rotl32(x[3], 6);
    x[2] = x[3] + e;
    x[3] = e + x[0];
    return x[3];
}

/* ---------- chave da tag a partir do UID ---------- */
uint32_t tp_scramble(const uint8_t uid[7], int cnt)
{
    static const uint8_t base0[32] = {
        0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xB7,
        0xD5, 0xD7, 0xE6, 0xE7, 0xBA, 0x3C, 0xA8, 0xD8,
        0x75, 0x47, 0x68, 0xCF, 0x23, 0xE9, 0xFE, 0xAA,
        0, 0, 0, 0, 0, 0, 0, 0
    };
    uint8_t base[32];
    uint32_t v2 = 0;
    memcpy(base, base0, sizeof base);
    memcpy(base, uid, 7);
    base[cnt * 4 - 1] = 0xAA;
    for (int i = 0; i < cnt; i++) {
        uint32_t v4 = rotr32(v2, 25), v5 = rotr32(v2, 10);
        v2 = rd32le(base + i * 4) + v4 + v5 - v2;
    }
    return v2;
}

void tp_tag_key(const uint8_t uid[7], uint32_t key[4])
{
    for (int i = 0; i < 4; i++) key[i] = tp_scramble(uid, 3 + i);
}

/* ---------- formato das tags (NTAG213, 180 bytes) ---------- */
static void tag_common(uint8_t d[TP_TAG_SIZE], const uint8_t uid[7])
{
    static const uint8_t page04_0A[28] = {
        0x01, 0x03, 0xA0, 0x0C, 0x34, 0x03, 0x13, 0xD1, 0x01, 0x0F, 0x54, 0x02,
        0x65, 0x6E, 0x39, 0x36, 0x30, 0x32, 0x36, 0x30, 0x31, 0x53, 0x32, 0x36,
        0x31, 0x35, 0xFE, 0x00
    };
    static const uint8_t page1A_1D[16] = {
        0x39, 0x36, 0x30, 0x32, 0x36, 0x30, 0x31, 0x53,
        0x32, 0x36, 0x31, 0x35, 0x00, 0x00, 0x00, 0x00
    };
    static const uint8_t page28_2A[12] = {
        0x60, 0x0C, 0x3F, 0xBD, 0x04, 0x00, 0x00, 0x1E, 0xC0, 0x05, 0x00, 0x00
    };
    memset(d, 0, TP_TAG_SIZE);
    d[0] = uid[0]; d[1] = uid[1]; d[2] = uid[2];
    d[3] = 0x88 ^ uid[0] ^ uid[1] ^ uid[2];
    d[4] = uid[3]; d[5] = uid[4]; d[6] = uid[5]; d[7] = uid[6];
    d[8] = uid[3] ^ uid[4] ^ uid[5] ^ uid[6];
    d[9] = 0x48; d[10] = 0x1F; d[11] = 0x00;
    d[12] = 0xE1; d[13] = 0x10; d[14] = 0x12; d[15] = 0x00;
    memcpy(d + 4 * 4, page04_0A, sizeof page04_0A);
    memcpy(d + 4 * 0x1A, page1A_1D, sizeof page1A_1D);
    memcpy(d + 4 * 0x28, page28_2A, sizeof page28_2A);
}

void tp_make_character_tag(uint8_t dump[TP_TAG_SIZE], const uint8_t uid[7], uint32_t char_id)
{
    uint32_t k[4], v[2];
    tag_common(dump, uid);
    tp_tag_key(uid, k);
    v[0] = v[1] = char_id;
    tp_tea_encrypt(v, k);
    wr32le(dump + 4 * 0x24, v[0]);
    wr32le(dump + 4 * 0x25, v[1]);
}

void tp_make_vehicle_tag(uint8_t dump[TP_TAG_SIZE], const uint8_t uid[7], uint16_t veh_id)
{
    tag_common(dump, uid);
    dump[4 * 0x24 + 0] = veh_id & 0xFF;
    dump[4 * 0x24 + 1] = veh_id >> 8;
    dump[4 * 0x26 + 1] = 0x01;
}

int tp_tag_model_id(const uint8_t dump[TP_TAG_SIZE], uint32_t *id, int *is_vehicle)
{
    uint8_t uid[7];
    uint32_t k[4], v[2];
    if (dump[4 * 0x26 + 1] == 0x01) {
        if (is_vehicle) *is_vehicle = 1;
        *id = (uint32_t)dump[4 * 0x24] | (uint32_t)dump[4 * 0x24 + 1] << 8;
        return 0;
    }
    if (is_vehicle) *is_vehicle = 0;
    v[0] = rd32le(dump + 4 * 0x24);
    v[1] = rd32le(dump + 4 * 0x25);
    if (v[0] == 0 && v[1] == 0) return -1;          /* tag vazia/não programada */
    memcpy(uid, dump, 3);
    memcpy(uid + 3, dump + 4, 4);
    tp_tag_key(uid, k);
    tp_tea_decrypt(v, k);
    if (v[0] != v[1]) return -1;
    *id = v[0];
    return 0;
}

/* ---------- fila de quadros ---------- */
static void q_push(tp_t *tp, const uint8_t f[TP_FRAME_SIZE])
{
    int next = (tp->qtail + 1) % TP_QUEUE;
    if (next == tp->qhead) tp->qhead = (tp->qhead + 1) % TP_QUEUE; /* descarta o mais antigo */
    memcpy(tp->queue[tp->qtail], f, TP_FRAME_SIZE);
    tp->qtail = next;
}

int tp_pending(const tp_t *tp) { return tp->qhead != tp->qtail; }

int tp_host_read(tp_t *tp, uint8_t out[TP_FRAME_SIZE])
{
    if (tp->qhead == tp->qtail) return 0;
    memcpy(out, tp->queue[tp->qhead], TP_FRAME_SIZE);
    tp->qhead = (tp->qhead + 1) % TP_QUEUE;
    tp->tx_frames++;
    return 1;
}

static void push_frame(tp_t *tp, uint8_t type, const uint8_t *payload, size_t n)
{
    uint8_t f[TP_FRAME_SIZE];
    memset(f, 0, sizeof f);
    f[0] = type;
    f[1] = (uint8_t)n;
    memcpy(f + 2, payload, n);
    f[2 + n] = tp_checksum(f, 2 + n);
    q_push(tp, f);
}

static void push_event(tp_t *tp, const tp_tag_t *t, int removed)
{
    uint8_t p[11];
    p[0] = (uint8_t)t->pad;
    p[1] = 0;
    p[2] = (uint8_t)t->index;
    p[3] = removed ? 1 : 0;
    memcpy(p + 4, t->data, 3);       /* UID = bytes 0..2 + 4..7 */
    memcpy(p + 7, t->data + 4, 4);
    push_frame(tp, 0x56, p, sizeof p);
}

/* ---------- caixa / pad ---------- */
void tp_init(tp_t *tp)
{
    memset(tp, 0, sizeof *tp);
}

int tp_add_tag(tp_t *tp, const char *name, const uint8_t dump[TP_TAG_SIZE])
{
    for (int i = 0; i < TP_MAX_BOX; i++) {
        if (!tp->box[i].used) {
            memset(&tp->box[i], 0, sizeof tp->box[i]);
            tp->box[i].used = 1;
            strncpy(tp->box[i].name, name, sizeof tp->box[i].name - 1);
            memcpy(tp->box[i].data, dump, TP_TAG_SIZE);
            return i;
        }
    }
    return -1;
}

int tp_on_pad_count(const tp_t *tp)
{
    int n = 0;
    for (int i = 0; i < TP_MAX_BOX; i++) if (tp->box[i].used && tp->box[i].pad) n++;
    return n;
}

static int pad_load(const tp_t *tp, int pad)
{
    int n = 0;
    for (int i = 0; i < TP_MAX_BOX; i++) if (tp->box[i].used && tp->box[i].pad == pad) n++;
    return n;
}

static int free_index(const tp_t *tp)
{
    for (int idx = 0; idx < TP_MAX_SLOTS; idx++) {
        int taken = 0;
        for (int i = 0; i < TP_MAX_BOX; i++)
            if (tp->box[i].used && tp->box[i].pad && tp->box[i].index == idx) taken = 1;
        if (!taken) return idx;
    }
    return -1;
}

int tp_place(tp_t *tp, int box_id, int pad)
{
    if (box_id < 0 || box_id >= TP_MAX_BOX || !tp->box[box_id].used) return -1;
    if (pad < TP_PAD_CENTER || pad > TP_PAD_RIGHT) return -1;
    if (tp->box[box_id].pad) return -1;
    if (pad_load(tp, pad) >= (pad == TP_PAD_CENTER ? 1 : 3)) return -1;
    int idx = free_index(tp);
    if (idx < 0) return -1;
    tp->box[box_id].pad = pad;
    tp->box[box_id].index = idx;
    push_event(tp, &tp->box[box_id], 0);
    return idx;
}

int tp_remove(tp_t *tp, int box_id)
{
    if (box_id < 0 || box_id >= TP_MAX_BOX || !tp->box[box_id].used || !tp->box[box_id].pad) return -1;
    push_event(tp, &tp->box[box_id], 1);
    tp->box[box_id].pad = 0;
    return 0;
}

static tp_tag_t *tag_at_index(tp_t *tp, int idx)
{
    for (int i = 0; i < TP_MAX_BOX; i++)
        if (tp->box[i].used && tp->box[i].pad && tp->box[i].index == idx) return &tp->box[i];
    return NULL;
}

/* ---------- processamento de comandos do jogo ---------- */
int tp_host_write(tp_t *tp, const uint8_t *buf, size_t len)
{
    uint8_t cmd, cid, pl[TP_FRAME_SIZE], res[TP_FRAME_SIZE];
    size_t plen, rlen = 0;
    int wake = 0;

    if (!buf || len < 4 || buf[0] != 0x55) return -1;
    size_t flen = buf[1];
    if (flen < 2 || flen > 29) return -1;
    if (len >= flen + 3u && tp_checksum(buf, flen + 2u) != buf[flen + 2]) tp->bad_checksum++;
    tp->rx_frames++;

    cmd = buf[2];
    cid = buf[3];
    plen = flen - 2;
    memset(pl, 0, sizeof pl);
    memcpy(pl, buf + 4, plen);
    res[0] = cid;
    rlen = 1;

    switch (cmd) {
    case CMD_WAKE: {
        static const uint8_t msg[13] = { 0x28, 0x63, 0x29, 0x20, 0x4C, 0x45, 0x47, 0x4F, 0x20, 0x32, 0x30, 0x31, 0x34 };
        memcpy(res + 1, msg, sizeof msg);
        rlen += sizeof msg;
        tp->awake = 1;
        wake = 1;
        break;
    }
    case CMD_SEED: {
        uint8_t b[8];
        memcpy(b, pl, 8);
        pad_decrypt8(b);
        uint32_t seed = rd32le(b), conf = rd32be(b + 4);
        burtle_init(tp->bs, seed);
        memset(b, 0, 8);
        wr32be(b, conf);
        pad_encrypt8(b);
        memcpy(res + 1, b, 8);
        rlen += 8;
        break;
    }
    case CMD_CHAL: {
        uint8_t b[8];
        memcpy(b, pl, 8);
        pad_decrypt8(b);
        uint32_t conf = rd32be(b);
        uint32_t r = burtle_rand(tp->bs);
        wr32le(b, r);
        wr32be(b + 4, conf);
        pad_encrypt8(b);
        memcpy(res + 1, b, 8);
        rlen += 8;
        break;
    }
    case CMD_TGLST: {
        for (int idx = 0; idx < TP_MAX_SLOTS; idx++) {
            tp_tag_t *t = tag_at_index(tp, idx);
            if (t && rlen + 2 <= 29) {
                res[rlen++] = (uint8_t)((t->pad << 4) | idx);
                res[rlen++] = 0x00;
            }
        }
        break;
    }
    case CMD_READ: {
        tp_tag_t *t = tag_at_index(tp, pl[0]);
        int page = pl[1];
        res[1] = t ? 0x00 : 0xF2;
        memset(res + 2, 0, 16);
        if (t && page * 4 < TP_TAG_SIZE) {
            size_t n = TP_TAG_SIZE - (size_t)page * 4;
            memcpy(res + 2, t->data + page * 4, n > 16 ? 16 : n);
        }
        rlen += 17;
        break;
    }
    case CMD_WRITE: {
        tp_tag_t *t = tag_at_index(tp, pl[0]);
        int page = pl[1];
        res[1] = 0x00;
        if (!t || page * 4 + 4 > TP_TAG_SIZE) res[1] = 0xF2;
        else {
            memcpy(t->data + page * 4, pl + 2, 4);
            t->dirty = 1;
        }
        rlen += 1;
        break;
    }
    case CMD_MODEL: {
        uint8_t b[8];
        memcpy(b, pl, 8);
        pad_decrypt8(b);
        int idx = b[0];
        uint32_t conf = rd32be(b + 4);
        tp_tag_t *t = tag_at_index(tp, idx);
        uint8_t out[8];
        memset(out, 0, sizeof out);
        wr32be(out + 4, conf);
        res[1] = 0x00;
        if (!t) res[1] = 0xF2;
        else {
            uint32_t id = 0; int veh = 0;
            if (tp_tag_model_id(t->data, &id, &veh) != 0) res[1] = 0xF9;
            else wr32le(out, id);
        }
        pad_encrypt8(out);
        memcpy(res + 2, out, 8);
        rlen += 9;
        break;
    }
    case CMD_COL:
        if (pl[0] == 0) for (int p = 1; p <= 3; p++) memcpy(tp->color[p], pl + 1, 3);
        else if (pl[0] <= 3) memcpy(tp->color[pl[0]], pl + 1, 3);
        break;
    case CMD_COLAL: {
        /* ordem do payload: centro, esquerda, direita: [on, r, g, b] */
        for (int p = 0; p < 3; p++)
            if (pl[p * 4]) memcpy(tp->color[p + 1], pl + p * 4 + 1, 3);
        break;
    }
    case CMD_GETCOL:
        if (pl[0] >= 1 && pl[0] <= 3) { memcpy(res + 1, tp->color[pl[0]], 3); rlen += 3; }
        break;
    case CMD_PWD:
        res[1] = 0x00; res[2] = 0xAA; res[3] = 0x55;  /* confirmação observada no pad real */
        rlen += 3;
        break;
    case CMD_ACTIVE: case CMD_FADE: case CMD_FLASH: case CMD_FADRD:
    case CMD_FADAL: case CMD_FLSAL: case CMD_LEDSQ:
        break;                                         /* só confirmação */
    default:
        tp->unknown_cmds++;
        tp->last_unknown_cmd = cmd;
        break;                                         /* confirma mesmo assim */
    }

    push_frame(tp, 0x55, res, rlen);
    if (wake) {
        for (int idx = 0; idx < TP_MAX_SLOTS; idx++) {
            tp_tag_t *t = tag_at_index(tp, idx);
            if (t) push_event(tp, t, 0);
        }
    }
    return 0;
}
