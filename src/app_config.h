#ifndef app_config_h
#define app_config_h

// Application config, pure C (shared with PC unit tests / simulator).
// Persisted in RUI3 user flash; LoRaWAN keys/params are NOT here (use native AT+ commands).

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define APP_CFG_VERSION  2   // 2: + lux_k (older flash config falls back to defaults)
#define NEH_REG03_AUTO   0xFF   // REG03 driven by NEHAUTO thresholds
#define CFG_MAX_SLOTS    96
#define CFG_MAX_EIN_W    32

typedef struct {
  uint16_t version;
  uint16_t crc16;          // CRC-16/CCITT over every byte after this field
  uint8_t  mode;           // 0 fixed period, 1 threshold (baseline), 2 ENO-AP
  uint8_t  debug;          // 1: force 30 s sleep
  uint16_t lograte;        // print a LOG line every n cycles, 0 = off
  uint32_t period_s;       // MODE 0
  uint16_t thrv_mV[3];     // MODE 1: crit, low, normal
  uint16_t thr_ih_x10;     // MODE 1: light/dark threshold, 0.1 uA (400 = 40 uA)
  uint32_t thrt_s[6];      // MODE 1 sleep: high, normal+light, normal+dark, low+light, low+dark, crit
  uint32_t cap_mF;
  uint16_t vlim_mV[4];     // V_min, V_tx_min, V_crit, V_full
  uint32_t tlim_s[3];      // T_min, T_max, T_heartbeat
  float    alpha;          // ALG
  uint16_t n_slots;
  uint16_t horizon;
  float    f_target;
  float    k_gain;
  uint16_t ein_w;          // EIN
  float    ein_lambda;
  float    k_cal;
  float    e_cycle_uJ;     // LOAD
  float    p_sleep_uW;
  float    p_leak_uW;
  uint8_t  neh_write;      // 0: never write NEH7100 registers, only read current
  uint8_t  neh_reg[5];     // REG00, REG01, REG03 (or NEH_REG03_AUTO), REG04, REG05
  uint8_t  nehauto_en;
  uint8_t  fport_up;
  uint8_t  fport_dl;
  uint16_t nehauto_x10[3]; // REG03 auto thresholds, 0.1 uA
  float    lux_k;          // lux = lux_k * LTR303 datasheet lux (enclosure/window factor, ATC+LUXCAL)
} AppConfig;

enum { VLIM_MIN, VLIM_TX_MIN, VLIM_CRIT, VLIM_FULL };
enum { TLIM_MIN, TLIM_MAX, TLIM_HEARTBEAT };

extern AppConfig g_cfg;

void     cfg_defaults(AppConfig *c);
uint16_t crc16_ccitt(const void *p, uint32_t len);
uint16_t cfg_crc(const AppConfig *c);
int      cfg_valid(const AppConfig *c);  // 1 if every field is in range and consistent
int      cfg_parse_float(const char *s, float *out);  // "12", "0.05", ".5" -> 1; anything else -> 0

#ifdef __cplusplus
}
#endif

#endif
