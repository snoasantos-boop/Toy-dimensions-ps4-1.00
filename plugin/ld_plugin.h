#ifndef LD_PLUGIN_H
#define LD_PLUGIN_H

#include <stdint.h>
#include <stddef.h>
#include "toypad_core.h"

#define LD_BASE_DIR   "/data/GoldHEN/legodimensions"
#define LD_TAGS_DIR   LD_BASE_DIR "/tags"
#define LD_VERSION    "0.1.0"

/* Estado global do pad virtual (protegido por ld_lock/ld_unlock) */
extern tp_t g_tp;
extern char g_tag_file[TP_MAX_BOX][96];

typedef struct {
    char game_version[8];   /* versão exigida do jogo, ex.: "01.00" */
    int  enforce_version;   /* 1 = só ativa se proc.version == game_version */
    int  log_usb;           /* 1 = registra chamadas e quadros no log (limitado) */
    int  autoplace;         /* 1 = coloca no pad as tags que têm pad em tags.txt */
} ld_config_t;
extern ld_config_t g_cfg;

static inline void ld_lock(volatile int *l)   { while (__atomic_exchange_n(l, 1, __ATOMIC_ACQUIRE)) { } }
static inline void ld_unlock(volatile int *l) { __atomic_store_n(l, 0, __ATOMIC_RELEASE); }
extern volatile int g_lock;

/* log.c / main.c */
void ld_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void ld_usleep(unsigned us);

/* usb_hooks.c */
int  ld_usb_install(void);   /* número de funções interceptadas */
void ld_usb_remove(void);

#endif
