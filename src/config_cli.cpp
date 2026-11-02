#include "config_cli.h"
#include <stddef.h>
#include "sensor_manager.h"
#include "scheduler.h"
#include "LoRaWAN.h"

#define CFG_FLASH_OFFSET  0
#define HIST_FLASH_OFFSET 0x800  // own 2 KB flash page, rewritten every 6 h
#define HIST_VERSION      1

extern SensorData g_sensor;
extern Decision d;
extern uint16_t current_x10;
extern bool g_neh_ok;
extern LoRaWAN lora;
extern SensorManager sensor;
extern SchedCtx g_sched;

struct HistStore {
  uint16_t version;
  uint16_t crc16;     // over the bytes after this field
  uint16_t n;
  uint16_t pad;
  uint32_t phase_s;   // time of day (s) at save time
  float    k_cal;
  float    h[CFG_MAX_SLOTS];
};

// millis() wraps after 49.7 days; accumulate so H[] slots and heartbeat stay continuous
uint32_t uptimeS() {
  static uint64_t acc_ms = 0;
  static uint32_t last_ms = 0;
  uint32_t now = millis();
  acc_ms += (uint32_t)(now - last_ms);
  last_ms = now;
  return (uint32_t)(acc_ms / 1000);
}

static uint16_t histCrc(const HistStore *s) {
  return crc16_ccitt((const uint8_t *)s + 4, sizeof *s - 4);
}

void histLoad() {
  HistStore s;
  if (api.system.flash.get(HIST_FLASH_OFFSET, (uint8_t *)&s, sizeof s) && s.version == HIST_VERSION &&
      s.crc16 == histCrc(&s) && s.n == g_cfg.n_slots) {
    memcpy(g_sched.hist.h, s.h, sizeof s.h);
    g_sched.k_cal = s.k_cal;
    // shortcut: no RTC, the phase resumes from the last save (error <= 6 h + reset time); re-send ATC+TIME after a reset, or add LoRaWAN DeviceTimeReq for hands-off sync
    g_sched.phase_offset_s = s.phase_s;
    Serial.printf("[HIST] loaded N=%u phase=%lus k_cal=%.3f\r\n", s.n, (unsigned long)s.phase_s, s.k_cal);
  } else {
    Serial.println("[HIST] none / invalid -> empty");
  }
}

bool histSave(uint32_t uptime_s) {
  HistStore s;
  memset(&s, 0, sizeof s);
  s.version = HIST_VERSION;
  s.n = g_sched.hist.n;
  s.phase_s = (uptime_s + g_sched.phase_offset_s) % 86400;
  s.k_cal = g_sched.k_cal;
  memcpy(s.h, g_sched.hist.h, sizeof s.h);
  s.crc16 = histCrc(&s);
  return api.system.flash.set(HIST_FLASH_OFFSET, (uint8_t *)&s, sizeof s);
}

uint32_t g_awake_until_ms = CFG_WINDOW_MS;

enum { U8, U16, U32, F32, H8, H8A };  // H8A: hex byte that also accepts "auto"
struct Field { uint8_t type; uint16_t off; };
struct Param { const char *name; const char *usage; uint8_t n; Field f[6]; };

#define FLD(t, m) { t, (uint16_t)offsetof(AppConfig, m) }

static const Param PARAMS[] = {
  {"MODE",    "0 fixed,1 threshold,2 ENO-AP", 1, {FLD(U8, mode)}},
  {"PERIOD",  "MODE 0 period s", 1, {FLD(U32, period_s)}},
  {"THRV",    "MODE 1 V crit,low,normal mV", 3,
               {FLD(U16, thrv_mV[0]), FLD(U16, thrv_mV[1]), FLD(U16, thrv_mV[2])}},
  {"THRI",    "MODE 1 light threshold 0.1uA", 1, {FLD(U16, thr_ih_x10)}},
  {"THRT",    "MODE 1 sleep s high,norm+light,norm+dark,low+light,low+dark,crit", 6,
               {FLD(U32, thrt_s[0]), FLD(U32, thrt_s[1]), FLD(U32, thrt_s[2]),
                FLD(U32, thrt_s[3]), FLD(U32, thrt_s[4]), FLD(U32, thrt_s[5])}},
  {"CAP",     "capacitance mF", 1, {FLD(U32, cap_mF)}},
  {"VLIM",    "V_min,V_tx_min,V_crit,V_full mV", 4,
               {FLD(U16, vlim_mV[0]), FLD(U16, vlim_mV[1]), FLD(U16, vlim_mV[2]), FLD(U16, vlim_mV[3])}},
  {"TLIM",    "T_min,T_max,T_heartbeat s", 3,
               {FLD(U32, tlim_s[0]), FLD(U32, tlim_s[1]), FLD(U32, tlim_s[2])}},
  {"ALG",     "alpha,N,horizon,f_target,K", 5,
               {FLD(F32, alpha), FLD(U16, n_slots), FLD(U16, horizon), FLD(F32, f_target), FLD(F32, k_gain)}},
  {"EIN",     "W,lambda,k_cal", 3, {FLD(U16, ein_w), FLD(F32, ein_lambda), FLD(F32, k_cal)}},
  {"LOAD",    "E_cycle uJ,P_sleep uW,P_leak uW", 3,
               {FLD(F32, e_cycle_uJ), FLD(F32, p_sleep_uW), FLD(F32, p_leak_uW)}},
  {"NEH",     "0 (no I2C writes) or REG00,REG01,REG03|auto,REG04,REG05", 5,
               {FLD(H8, neh_reg[0]), FLD(H8, neh_reg[1]), FLD(H8A, neh_reg[2]),
                FLD(H8, neh_reg[3]), FLD(H8, neh_reg[4])}},
  {"NEHAUTO", "en,thr1,thr2,thr3 0.1uA", 4,
               {FLD(U8, nehauto_en), FLD(U16, nehauto_x10[0]), FLD(U16, nehauto_x10[1]), FLD(U16, nehauto_x10[2])}},
  {"FPORT",   "uplink,downlink port", 2, {FLD(U8, fport_up), FLD(U8, fport_dl)}},
  {"DEBUG",   "1: force 30 s sleep", 1, {FLD(U8, debug)}},
  {"LOGRATE", "LOG line every n cycles, 0 off", 1, {FLD(U16, lograte)}},
  {"LUXCAL",  "lux = k * LTR303 datasheet lux", 1, {FLD(F32, lux_k)}},
};
static const int N_PARAMS = sizeof PARAMS / sizeof PARAMS[0];

static bool isNeh(const Param *p) { return p->f[0].off == offsetof(AppConfig, neh_reg); }

static const Param *findParam(const char *name) {
  for (int i = 0; i < N_PARAMS; i++)
    if (!strcasecmp(PARAMS[i].name, name)) return &PARAMS[i];
  return NULL;
}

static void printParam(const Param *p) {
  const uint8_t *base = (const uint8_t *)&g_cfg;
  Serial.printf("ATC+%s=", p->name);
  if (isNeh(p) && !g_cfg.neh_write) { Serial.println("0"); return; }
  for (int i = 0; i < p->n; i++) {
    const uint8_t *a = base + p->f[i].off;
    if (i) Serial.print(",");
    switch (p->f[i].type) {
      case U8:  Serial.print(*a); break;
      case U16: Serial.print(*(const uint16_t *)a); break;
      case U32: Serial.print((unsigned long)*(const uint32_t *)a); break;
      case F32: Serial.print(*(const float *)a, 4); break;
      case H8A: if (*a == NEH_REG03_AUTO) { Serial.print("auto"); break; }  // else fall through
      case H8:  Serial.printf("0x%02X", *a); break;
    }
  }
  Serial.println();
}

static bool parseField(const Field *f, const char *s, AppConfig *c) {
  uint8_t *a = (uint8_t *)c + f->off;
  char *end;
  if (f->type == H8A && !strcasecmp(s, "auto")) { *a = NEH_REG03_AUTO; return true; }
  if (f->type == F32) {
    return cfg_parse_float(s, (float *)a);
  }
  if (*s == '-') return false;
  unsigned long v = strtoul(s, &end, f->type >= H8 ? 0 : 10);  // base 0 accepts 0x..
  if (end == s || *end) return false;
  switch (f->type) {
    case U8: case H8: case H8A: if (v > 0xFF) return false; *a = (uint8_t)v; break;
    case U16: if (v > 0xFFFF) return false; *(uint16_t *)a = (uint16_t)v; break;
    case U32: *(uint32_t *)a = (uint32_t)v; break;  // overflow is rejected by cfg_valid
  }
  return true;
}

// Parse "a,b,c" into a copy, commit only if the whole config stays valid
static int setParam(const Param *p, char *csv) {
  AppConfig tmp;
  memcpy(&tmp, &g_cfg, sizeof tmp);
  char *tok[6], *save;
  int n = 0;
  for (char *s = strtok_r(csv, ",", &save); s; s = strtok_r(NULL, ",", &save)) {
    if (n == 6) return AT_PARAM_ERROR;
    tok[n++] = s;
  }
  if (isNeh(p) && n == 1 && !strcmp(tok[0], "0")) {
    tmp.neh_write = 0;
  } else {
    if (n != p->n) return AT_PARAM_ERROR;
    for (int i = 0; i < n; i++)
      if (!parseField(&p->f[i], tok[i], &tmp)) return AT_PARAM_ERROR;
    if (isNeh(p)) tmp.neh_write = 1;
  }
  if (!cfg_valid(&tmp)) return AT_PARAM_ERROR;
  memcpy(&g_cfg, &tmp, sizeof tmp);
  return AT_OK;
}

void cfgLoad() {
  AppConfig c;
  if (api.system.flash.get(CFG_FLASH_OFFSET, (uint8_t *)&c, sizeof c) &&
      c.version == APP_CFG_VERSION && c.crc16 == cfg_crc(&c) && cfg_valid(&c)) {
    memcpy(&g_cfg, &c, sizeof c);
    Serial.println("[CFG] loaded from flash");
  } else {
    cfg_defaults(&g_cfg);
    Serial.println("[CFG] flash empty/invalid -> defaults");
  }
}

bool cfgSave() {
  g_cfg.version = APP_CFG_VERSION;
  g_cfg.crc16 = cfg_crc(&g_cfg);
  return api.system.flash.set(CFG_FLASH_OFFSET, (uint8_t *)&g_cfg, sizeof g_cfg);
}

bool cfgAwake() { return (int32_t)(g_awake_until_ms - millis()) > 0; }

static void printStatus() {
  bool otaa = api.lorawan.njm.get();
  Serial.printf("uptime_s=%lu mode=%u state=%u send=%u T_next=%lu\r\n", uptimeS(), g_cfg.mode,
                d.state, d.send, (unsigned long)d.sleep_s);
  Serial.printf("Vcap_mV=%u Ih_x10=%u neh_ok=%u lux=%u temp_x100=%d RH=%u\r\n",
                (unsigned)(g_sensor.vbat * 1000 + 0.5f), current_x10, g_neh_ok, (unsigned)g_sensor.lux,
                g_sensor.temp, g_sensor.humi);
  Serial.printf("NJM=%s joined=%u join_backoff_s=%lu cfg_window_s=%ld\r\n", otaa ? "OTAA" : "ABP",
                !otaa || api.lorawan.njs.get(), (unsigned long)lora.join_backoff_s,
                cfgAwake() ? (long)(g_awake_until_ms - millis()) / 1000 : 0L);
  const SchedCtx *x = &g_sched;
  Serial.printf("P_in=%.1f P_trend=%.1f(valid=%u) P_hat=%.1f uW k_cal=%.3f E=%.0f%% E_target=%.0f%% clipped=%u\r\n",
                x->p_in_uW, x->p_trend_uW, x->trend_valid, x->p_hat_uW, x->k_cal,
                100.0f * x->e_store_uJ / x->e_usable_uJ, 100.0f * x->e_target_uJ / x->e_usable_uJ, x->clipped);
}

// ATC+HIST=? prints H[] (uW, '-' = no data); ATC+HIST=0 clears H[] and k_cal, in RAM and flash
static int atHist(SERIAL_PORT port, char *cmd, stParam *param) {
  g_awake_until_ms = millis() + CFG_WINDOW_MS;
  if (param->argc == 0 || (param->argc == 1 && !strcmp(param->argv[0], "?"))) {
    const EmHist *h = &g_sched.hist;
    Serial.printf("ATC+HIST=N:%u,slot:%u,phase_s:%lu,k_cal:%.3f\r\n", h->n,
                  em_slot(&g_cfg, uptimeS() + g_sched.phase_offset_s),
                  (unsigned long)((uptimeS() + g_sched.phase_offset_s) % 86400), g_sched.k_cal);
    for (int k = 0; k < h->n; k++) {
      if (h->h[k] < 0) Serial.print("-");
      else Serial.print(h->h[k], 1);
      Serial.print(k % 12 == 11 || k == h->n - 1 ? "\r\n" : ",");
    }
    return AT_OK;
  }
  if (param->argc != 1 || strcmp(param->argv[0], "0")) return AT_PARAM_ERROR;
  em_hist_reset(&g_sched.hist, g_cfg.n_slots);
  g_sched.k_cal = g_cfg.k_cal;
  return histSave(uptimeS()) ? AT_OK : AT_ERROR;
}

// ATC+LUX=? one LTR303 reading now (prints ds = uncalibrated datasheet lux), for ATC+LUXCAL against a lux meter
static int atLux(SERIAL_PORT port, char *cmd, stParam *param) {
  g_awake_until_ms = millis() + CFG_WINDOW_MS;
  sensor.luxNow();
  return AT_OK;
}

static bool parseNum(const char *s, unsigned max, unsigned *v) {
  if (!*s || strlen(s) > 2) return false;
  for (const char *c = s; *c; c++) if (!isdigit((unsigned char)*c)) return false;
  *v = atoi(s);
  return *v <= max;
}

// ATC+TIME=hh:mm sets the time of day so H[] slots follow wall time (rotates learned H[], saves to flash)
static int atTime(SERIAL_PORT port, char *cmd, stParam *param) {
  g_awake_until_ms = millis() + CFG_WINDOW_MS;
  uint32_t up = uptimeS();
  if (param->argc == 0 || (param->argc == 1 && !strcmp(param->argv[0], "?"))) {
    uint32_t tod = (up + g_sched.phase_offset_s) % 86400;
    Serial.printf("ATC+TIME=%02lu:%02lu\r\n", (unsigned long)(tod / 3600), (unsigned long)(tod % 3600 / 60));
    return AT_OK;
  }
  unsigned hh, mm;
  // RUI3 splits arguments on ':', so "hh:mm" arrives as two
  if (param->argc != 2 || !parseNum(param->argv[0], 23, &hh) || !parseNum(param->argv[1], 59, &mm)) return AT_PARAM_ERROR;
  scheduler_set_time_of_day(&g_sched, up, hh * 3600 + mm * 60);
  return histSave(up) ? AT_OK : AT_ERROR;
}

static int atParam(SERIAL_PORT port, char *cmd, stParam *param) {
  const Param *p = findParam(cmd + 4);  // cmd is "ATC+NAME"
  if (!p) return AT_ERROR;
  g_awake_until_ms = millis() + CFG_WINDOW_MS;
  if (param->argc == 0 || (param->argc == 1 && !strcmp(param->argv[0], "?"))) {
    printParam(p);
    return AT_OK;
  }
  // RUI3 splits on ':', we document ',' -> accept both
  char buf[128];
  size_t len = 0;
  for (int i = 0; i < param->argc; i++) {
    len += snprintf(buf + len, sizeof buf - len, i ? ",%s" : "%s", param->argv[i]);
    if (len >= sizeof buf) return AT_PARAM_ERROR;
  }
  return setParam(p, buf);
}

static int runAction(const char *name) {
  if (!strcasecmp(name, "SAVE")) return cfgSave() ? AT_OK : AT_ERROR;
  if (!strcasecmp(name, "DEFAULT")) { cfg_defaults(&g_cfg); return AT_OK; }
  if (!strcasecmp(name, "CFG")) { for (int i = 0; i < N_PARAMS; i++) printParam(&PARAMS[i]); return AT_OK; }
  if (!strcasecmp(name, "STATUS")) { printStatus(); return AT_OK; }
  return AT_ERROR;
}

static int atAction(SERIAL_PORT port, char *cmd, stParam *param) {
  g_awake_until_ms = millis() + CFG_WINDOW_MS;
  return runAction(cmd + 4);
}

// LoRaWAN radio settings by downlink; RUI3 writes them to its own flash at once, so they need no SAVE.
// RX1DL is left out on purpose: a node whose RX1 no longer matches the server misses every downlink.
static int setRadio(const char *name, const char *val) {
  char *end;
  unsigned long v = strtoul(val, &end, 10);
  bool ok = end != val && !*end;
  if (!strcasecmp(name, "ADR")) ok = ok && v <= 1 && api.lorawan.adr.set(v);
  else if (!strcasecmp(name, "DR")) ok = ok && v >= LW_MIN_DR && v <= 5 && api.lorawan.dr.set(v);
  else if (!strcasecmp(name, "TXP")) ok = ok && v <= 7 && api.lorawan.txp.set(v);
  else return AT_ERROR;
  return ok ? AT_OK : AT_PARAM_ERROR;
}

const char *cfgApplyText(char *txt) {
  const char *bad = NULL;
  char *save;
  for (char *item = strtok_r(txt, ";\r\n", &save); item; item = strtok_r(NULL, ";\r\n", &save)) {
    if (!strncasecmp(item, "ATC+", 4)) item += 4;
    char *eq = strchr(item, '=');
    int r;
    if (eq) {
      *eq = 0;
      const Param *p = findParam(item);
      r = p ? setParam(p, eq + 1) : setRadio(item, eq + 1);
    } else {
      r = runAction(item);
    }
    Serial.printf("[DL] %s -> %s\r\n", item, r == AT_OK ? "OK" : "ERROR");
    if (r != AT_OK && !bad) bad = item;
  }
  return bad;
}

void cliRegister() {
  for (int i = 0; i < N_PARAMS; i++)
    api.system.atMode.add((char *)PARAMS[i].name, (char *)PARAMS[i].usage, (char *)PARAMS[i].name, atParam);
  api.system.atMode.add((char *)"SAVE", (char *)"save config to flash", (char *)"SAVE", atAction);
  api.system.atMode.add((char *)"DEFAULT", (char *)"load defaults (ATC+SAVE to keep)", (char *)"DEFAULT", atAction);
  api.system.atMode.add((char *)"CFG", (char *)"print all config", (char *)"CFG", atAction);
  api.system.atMode.add((char *)"STATUS", (char *)"print runtime status", (char *)"STATUS", atAction);
  api.system.atMode.add((char *)"HIST", (char *)"=? print H[] uW, =0 clear H[] and k_cal", (char *)"HIST", atHist);
  api.system.atMode.add((char *)"LUX", (char *)"=? one LTR303 reading (ds = uncalibrated lux)", (char *)"LUX", atLux);
  api.system.atMode.add((char *)"TIME", (char *)"=hh:mm set time of day for H[] slots, =? read", (char *)"TIME", atTime);
}
