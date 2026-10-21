#include "scheduler.h"
#include <string.h>

const uint32_t sched_ctx_size = sizeof(SchedCtx);

static Decision mk(bool send, uint32_t sleep_s, uint8_t state) {
  Decision d = { send, sleep_s, state };
  return d;
}

static float clampf(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }

void scheduler_init(SchedCtx *x, const AppConfig *c) {
  memset(x, 0, sizeof *x);
  x->k_cal = c->k_cal;
  em_trend_reset(&x->trend, (uint8_t)c->ein_w);
  em_hist_reset(&x->hist, c->n_slots);
}

// Harvest estimators, run in every mode so H[] and the payload stay comparable
static void estimate(const AppConfig *c, const SchedMeas *m, SchedCtx *x) {
  const uint16_t *vl = c->vlim_mV;
  float v = m->v_mV;
  if (x->trend.w != c->ein_w) em_trend_reset(&x->trend, (uint8_t)c->ein_w);
  if (x->hist.n != c->n_slots) em_hist_reset(&x->hist, c->n_slots);

  x->clipped = v >= vl[VLIM_FULL];
  em_trend_add(&x->trend, m->uptime_s, v);
  x->trend_valid = (uint8_t)em_trend_power(&x->trend, c, &x->p_trend_uW);

  float p_raw = m->ih_x10 * 0.1f * v * 1e-3f;  // uA * V = uW
  if (m->neh_ok) {
    x->p_in_uW = x->k_cal * p_raw;
    if (x->trend_valid && !x->clipped) x->k_cal = em_kcal_update(x->k_cal, c, x->p_trend_uW, p_raw);
  } else {
    x->p_in_uW = x->trend_valid ? x->p_trend_uW : 0.0f;
  }
  if (x->p_in_uW < 0.0f) x->p_in_uW = 0.0f;

  uint32_t t_abs = m->uptime_s + x->phase_offset_s;
  if (x->started) em_hist_add(&x->hist, c, x->last_t_s + x->phase_offset_s, t_abs, x->p_in_uW, x->clipped);
  uint16_t k = em_slot(c, t_abs);
  x->p_hat_uW = em_forecast_uW(&x->hist, c, k, x->p_in_uW);
  x->e_store_uJ = em_store_uJ(c->cap_mF, v, vl[VLIM_MIN]);
  x->e_usable_uJ = em_store_uJ(c->cap_mF, vl[VLIM_FULL], vl[VLIM_MIN]);
  float e_night = em_night_uJ(&x->hist, c, k);
  x->e_target_uJ = c->f_target * x->e_usable_uJ;
  if (e_night > x->e_target_uJ) x->e_target_uJ = e_night;
}

// Baseline threshold scheduler (old makeDecision), current compared in 0.1 uA
static Decision mode_threshold(const AppConfig *c, const SchedMeas *m) {
  const uint16_t *v = c->thrv_mV;
  const uint32_t *t = c->thrt_s;
  bool light = m->ih_x10 >= c->thr_ih_x10;
  if (m->v_mV < v[0]) return mk(false, t[5], 13);                       // CRITICAL
  if (m->v_mV < v[1]) return light ? mk(true, t[3], 11) : mk(true, t[4], 12);  // LOW
  if (m->v_mV < v[2]) return light ? mk(true, t[1], 9) : mk(true, t[2], 10);   // NORMAL
  return mk(true, t[0], 8);                                             // HIGH
}

// ENO-AP: spend the forecast harvest plus a correction toward E_target over the horizon
static Decision mode_eno(const AppConfig *c, const SchedMeas *m, SchedCtx *x) {
  const uint16_t *vl = c->vlim_mV;
  float t_min = (float)c->tlim_s[TLIM_MIN], t_max = (float)c->tlim_s[TLIM_MAX];
  if (m->v_mV < vl[VLIM_CRIT]) return mk(false, c->tlim_s[TLIM_MAX], 4);

  float slot_s = 86400.0f / c->n_slots;
  float p_alloc = x->p_hat_uW + c->k_gain * (x->e_store_uJ - x->e_target_uJ) / (c->horizon * slot_s);
  float p_cycle = p_alloc - c->p_sleep_uW;
  float t = p_cycle > 0.0f ? c->e_cycle_uJ / p_cycle : t_max;
  t = clampf(t, t_min, t_max);
  if (x->t_prev_s) t = clampf(t, 0.5f * x->t_prev_s, 2.0f * x->t_prev_s);
  uint32_t ti = (uint32_t)((t + 30.0f) / 60.0f) * 60u;
  ti = (uint32_t)clampf((float)ti, t_min, t_max);

  // Heartbeat is checked before V_tx_min: above V_tx_min every cycle sends anyway
  if (m->uptime_s - x->last_tx_s >= c->tlim_s[TLIM_HEARTBEAT]) return mk(true, ti, 2);
  if (m->v_mV < vl[VLIM_TX_MIN]) return mk(false, ti, 3);
  if (m->v_mV >= vl[VLIM_FULL]) return mk(true, c->tlim_s[TLIM_MIN], 1);
  return mk(true, ti, 0);
}

void scheduler_set_time_of_day(SchedCtx *x, uint32_t uptime_s, uint32_t tod_s) {
  EmHist *h = &x->hist;
  uint32_t old_tod = (uptime_s + x->phase_offset_s) % 86400u;
  uint32_t slot_s = 86400u / h->n;
  uint32_t shift = (tod_s / slot_s + h->n - old_tod / slot_s) % h->n;  // current slot maps to current slot
  float tmp[CFG_MAX_SLOTS];
  for (int k = 0; k < h->n; k++) tmp[(k + shift) % h->n] = h->h[k];
  for (int k = 0; k < h->n; k++) h->h[k] = tmp[k];
  x->phase_offset_s = (tod_s + 86400u - uptime_s % 86400u) % 86400u;
  h->cur = 0xFF;  // drop the partial slot, it was accumulated under the old phase
  h->acc_e = h->acc_t = 0.0f;
  h->acc_clip = 0;
}

Decision scheduler_decide(const AppConfig *cfg, const SchedMeas *m, SchedCtx *ctx) {
  Decision d;
  if (!ctx->started) ctx->last_tx_s = m->uptime_s;  // heartbeat counts from boot
  estimate(cfg, m, ctx);
  if (cfg->mode == 0) d = mk(true, cfg->period_s, 15);
  else if (cfg->mode == 1) d = mode_threshold(cfg, m);
  else d = mode_eno(cfg, m, ctx);
  // shortcut: a cycle without TX is booked as 0 uJ (wake+measure lumped into P_sleep), add E_meas if it matters
  em_trend_set_last_e(&ctx->trend, d.send ? cfg->e_cycle_uJ : 0.0f);
  if (d.send) ctx->last_tx_s = m->uptime_s;
  ctx->t_prev_s = d.sleep_s;
  ctx->last_t_s = m->uptime_s;
  ctx->started = 1;
  return d;
}
