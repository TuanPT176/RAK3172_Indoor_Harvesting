#ifndef energy_model_h
#define energy_model_h

// Supercap energy model + harvest estimators for ENO-AP, pure C (runs on PC too).
// Units: mF, mV, s, uW, uJ.

#include <stdint.h>
#include "app_config.h"

#ifdef __cplusplus
extern "C" {
#endif

#define EM_NOISE_UW   5.0f   // below this a power estimate is noise (k_cal update gate)
#define EM_DARK_UW    2.0f   // H[k] below this counts as night for E_night
#define EM_NO_DATA    (-1.0f)

// 0.5*C*(V^2 - Vmin^2) in uJ, clamped >= 0
float em_store_uJ(uint32_t cap_mF, float v_mV, float vmin_mV);

// Ring buffer of the last W samples for the voltage-trend estimator
typedef struct {
  uint32_t t_s;
  float    v_mV;
  float    e_uJ;   // energy spent by the active cycle right after this sample
} EmSample;

typedef struct {
  EmSample s[CFG_MAX_EIN_W];
  uint8_t  w, n, head;   // capacity, count, next write index
} EmTrend;

void em_trend_reset(EmTrend *b, uint8_t w);
void em_trend_add(EmTrend *b, uint32_t t_s, float v_mV);
void em_trend_set_last_e(EmTrend *b, float e_uJ);
// P_in_trend = C*mean(V)*dV/dt + P_sleep + sum(E_cycle)/dt + P_leak, samples >= V_full-50 mV skipped.
// Returns 1 and writes *p_uW when >= 3 usable samples.
int  em_trend_power(const EmTrend *b, const AppConfig *c, float *p_uW);

// k_cal <- (1-l)*k_cal + l*P_trend/(I_h*V), clamped [0.5, 2]; caller gates on trend valid / not clipped
float em_kcal_update(float k_cal, const AppConfig *c, float p_trend_uW, float p_raw_uW);

// Daily harvest profile H[N] (EWMA per slot), slot = (t mod 86400) / (86400/N)
typedef struct {
  float    h[CFG_MAX_SLOTS];   // EM_NO_DATA until the slot has been seen
  uint16_t n;
  uint8_t  cur;                // slot being accumulated, 0xFF = none
  uint8_t  acc_clip;
  float    acc_e, acc_t;       // uJ, s accumulated in slot cur
} EmHist;

void     em_hist_reset(EmHist *h, uint16_t n);
uint16_t em_slot(const AppConfig *c, uint32_t t_s);
// Power p (measured at t_now) held over [t_prev, t_now], split across slot boundaries.
// Clipped samples may only raise H[k].
void     em_hist_add(EmHist *h, const AppConfig *c, uint32_t t_prev, uint32_t t_now, float p_uW, int clipped);
// Mean over `horizon` slots from k; slot k uses 0.5*p_in + 0.5*H[k]; slots without data use p_in
float    em_forecast_uW(const EmHist *h, const AppConfig *c, uint16_t k, float p_in_uW);
// Next run of slots with H < EM_DARK_UW (from k, unknown counts as dark) * slot_s * (P_sleep + E_cycle/T_max)
float    em_night_uJ(const EmHist *h, const AppConfig *c, uint16_t k);

#ifdef __cplusplus
}
#endif

#endif
