#include "app_config.h"
#include <string.h>
#include <stddef.h>

AppConfig g_cfg;

void cfg_defaults(AppConfig *c) {
  memset(c, 0, sizeof *c);  // zero padding so the CRC is reproducible
  c->version = APP_CFG_VERSION;
  c->mode = 2;
  c->period_s = 600;
  c->thrv_mV[0] = 2800; c->thrv_mV[1] = 3000; c->thrv_mV[2] = 3300;
  c->thr_ih_x10 = 400;
  c->thrt_s[0] = 600;  c->thrt_s[1] = 900;  c->thrt_s[2] = 1200;
  c->thrt_s[3] = 1200; c->thrt_s[4] = 1800; c->thrt_s[5] = 3600;
  c->cap_mF = 10000;
  c->vlim_mV[VLIM_MIN] = 2600; c->vlim_mV[VLIM_TX_MIN] = 2800;
  c->vlim_mV[VLIM_CRIT] = 2700; c->vlim_mV[VLIM_FULL] = 3700;
  c->tlim_s[TLIM_MIN] = 600; c->tlim_s[TLIM_MAX] = 3600; c->tlim_s[TLIM_HEARTBEAT] = 10800;
  // f_target 0.7: at 0.5 a 62 h dark weekend drops below V_crit with E_cycle 175 mJ (test_eno)
  c->alpha = 0.5f; c->n_slots = 48; c->horizon = 24; c->f_target = 0.7f; c->k_gain = 1.0f;
  c->ein_w = 6; c->ein_lambda = 0.05f; c->k_cal = 1.0f;
  // E_cycle measured (Current_25Sep_fixdelay): ~58 mC per wake+TX, 175 mJ at 3.0 V
  c->e_cycle_uJ = 175000.0f; c->p_sleep_uW = 30.0f; c->p_leak_uW = 5.0f;
  c->neh_write = 1;
  c->neh_reg[0] = 0x48; c->neh_reg[1] = 0x67; c->neh_reg[2] = NEH_REG03_AUTO;
  c->neh_reg[3] = 0x20; c->neh_reg[4] = 0x06;
  c->nehauto_en = 1;
  c->nehauto_x10[0] = 200; c->nehauto_x10[1] = 1000; c->nehauto_x10[2] = 2500;
  c->fport_up = 2; c->fport_dl = 10;
  c->lux_k = 1.0f;
  c->debug = 0;
  c->lograte = 0;
  c->crc16 = cfg_crc(c);
}

uint16_t crc16_ccitt(const void *data, uint32_t len) {
  const uint8_t *p = (const uint8_t *)data;
  uint16_t crc = 0xFFFF;
  while (len--) {
    crc ^= (uint16_t)(*p++) << 8;
    for (int i = 0; i < 8; i++) crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
  }
  return crc;
}

uint16_t cfg_crc(const AppConfig *c) {
  uint32_t skip = offsetof(AppConfig, crc16) + sizeof c->crc16;
  return crc16_ccitt((const uint8_t *)c + skip, sizeof *c - skip);
}

// shortcut: plain decimals only (no sign/exponent), every float param is >= 0; strtof costs 3.4 KB flash
int cfg_parse_float(const char *s, float *out) {
  float v = 0.0f, scale = 1.0f;
  int dot = 0, digits = 0;
  for (; *s; s++) {
    if (*s == '.' && !dot) {
      dot = 1;
    } else if (*s >= '0' && *s <= '9') {
      digits++;
      if (dot) { scale *= 0.1f; v += (float)(*s - '0') * scale; }
      else v = v * 10.0f + (float)(*s - '0');
    } else {
      return 0;
    }
  }
  *out = v;
  return digits > 0;
}

#define IN(x, lo, hi) ((x) >= (lo) && (x) <= (hi))

int cfg_valid(const AppConfig *c) {
  const uint16_t *v = c->vlim_mV;
  const uint32_t *t = c->tlim_s;
  int i;
  if (c->mode > 2 || c->debug > 1) return 0;
  // Periods are reported in a uint16 payload field
  if (!IN(c->period_s, 30, 65535)) return 0;
  for (i = 0; i < 6; i++) if (!IN(c->thrt_s[i], 30, 65535)) return 0;
  if (!IN(c->thrv_mV[0], 2000, 4200) || c->thrv_mV[0] >= c->thrv_mV[1] ||
      c->thrv_mV[1] >= c->thrv_mV[2] || c->thrv_mV[2] > 4200) return 0;
  if (!IN(c->cap_mF, 1, 1000000)) return 0;
  if (!IN(v[VLIM_MIN], 2000, 4200) || v[VLIM_MIN] >= v[VLIM_CRIT] ||
      v[VLIM_CRIT] > v[VLIM_TX_MIN] || v[VLIM_TX_MIN] >= v[VLIM_FULL] || v[VLIM_FULL] > 4200) return 0;
  if (!IN(t[TLIM_MIN], 30, 65535) || t[TLIM_MIN] > t[TLIM_MAX] || t[TLIM_MAX] > 65535 ||
      !IN(t[TLIM_HEARTBEAT], t[TLIM_MIN], 604800)) return 0;
  // Slots must tile the day exactly
  if (!IN(c->n_slots, 1, CFG_MAX_SLOTS) || 86400 % c->n_slots != 0) return 0;
  if (!IN(c->horizon, 1, c->n_slots)) return 0;
  if (!(c->alpha > 0.0f && c->alpha <= 1.0f) || !IN(c->f_target, 0.0f, 1.0f) ||
      !IN(c->k_gain, 0.0f, 10.0f)) return 0;
  if (!IN(c->ein_w, 3, CFG_MAX_EIN_W) || !IN(c->ein_lambda, 0.0f, 1.0f) ||
      !IN(c->k_cal, 0.5f, 2.0f)) return 0;
  if (!(c->e_cycle_uJ > 0.0f && c->e_cycle_uJ <= 1e7f) || !IN(c->p_sleep_uW, 0.0f, 1e4f) ||
      !IN(c->p_leak_uW, 0.0f, 1e4f)) return 0;
  if (c->neh_write > 1 || c->nehauto_en > 1) return 0;
  if (c->nehauto_x10[0] >= c->nehauto_x10[1] || c->nehauto_x10[1] >= c->nehauto_x10[2]) return 0;
  if (!IN(c->fport_up, 1, 223) || !IN(c->fport_dl, 1, 223)) return 0;
  if (!(c->lux_k > 0.0f && c->lux_k <= 100.0f)) return 0;
  return 1;
}
