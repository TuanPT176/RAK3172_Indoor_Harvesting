#include "energy_model.h"

float em_store_uJ(uint32_t cap_mF, float v_mV, float vmin_mV) {
  // mF * mV^2 = 1e-9 J = 1e-3 uJ
  float e = 0.5f * (float)cap_mF * (v_mV * v_mV - vmin_mV * vmin_mV) * 1e-3f;
  return e > 0.0f ? e : 0.0f;
}

/* ---------------- voltage trend ---------------- */

void em_trend_reset(EmTrend *b, uint8_t w) {
  b->w = w;
  b->n = 0;
  b->head = 0;
}

void em_trend_add(EmTrend *b, uint32_t t_s, float v_mV) {
  EmSample *s = &b->s[b->head];
  s->t_s = t_s;
  s->v_mV = v_mV;
  s->e_uJ = 0.0f;
  b->head = (uint8_t)((b->head + 1) % b->w);
  if (b->n < b->w) b->n++;
}

void em_trend_set_last_e(EmTrend *b, float e_uJ) {
  if (b->n) b->s[(b->head + b->w - 1) % b->w].e_uJ = e_uJ;
}

// i-th sample, oldest first
static const EmSample *at(const EmTrend *b, int i) {
  return &b->s[(b->head + b->w - b->n + i) % b->w];
}

int em_trend_power(const EmTrend *b, const AppConfig *c, float *p_uW) {
  float v_cut = (float)c->vlim_mV[VLIM_FULL] - 50.0f;
  uint32_t t0 = 0, t1 = 0;
  float st = 0.0f, sv = 0.0f;
  int i, n = 0;
  for (i = 0; i < b->n; i++) {
    const EmSample *s = at(b, i);
    if (s->v_mV >= v_cut) continue;
    if (!n) t0 = s->t_s;
    t1 = s->t_s;
    st += (float)(s->t_s - t0);
    sv += s->v_mV;
    n++;
  }
  if (n < 3 || t1 == t0) return 0;

  // Least-squares slope, times relative to t0 to keep float precision
  float mt = st / n, mv = sv / n, sxy = 0.0f, sxx = 0.0f, e_sum = 0.0f;
  for (i = 0; i < b->n; i++) {
    const EmSample *s = at(b, i);
    if (s->t_s >= t0 && s->t_s < t1) e_sum += s->e_uJ;  // energy spent inside [t0, t1)
    if (s->v_mV >= v_cut) continue;
    float dt = (float)(s->t_s - t0) - mt;
    sxy += dt * (s->v_mV - mv);
    sxx += dt * dt;
  }
  float slope = sxy / sxx;  // mV/s
  // mF * mV * mV/s = 1e-9 W = 1e-3 uW
  *p_uW = (float)c->cap_mF * mv * slope * 1e-3f + c->p_sleep_uW + e_sum / (float)(t1 - t0) + c->p_leak_uW;
  return 1;
}

float em_kcal_update(float k_cal, const AppConfig *c, float p_trend_uW, float p_raw_uW) {
  if (p_trend_uW <= EM_NOISE_UW || p_raw_uW <= EM_NOISE_UW) return k_cal;
  k_cal = (1.0f - c->ein_lambda) * k_cal + c->ein_lambda * p_trend_uW / p_raw_uW;
  return k_cal < 0.5f ? 0.5f : (k_cal > 2.0f ? 2.0f : k_cal);
}

/* ---------------- daily profile H[k] ---------------- */

void em_hist_reset(EmHist *h, uint16_t n) {
  for (int i = 0; i < CFG_MAX_SLOTS; i++) h->h[i] = EM_NO_DATA;
  h->n = n;
  h->cur = 0xFF;
  h->acc_clip = 0;
  h->acc_e = h->acc_t = 0.0f;
}

uint16_t em_slot(const AppConfig *c, uint32_t t_s) {
  return (uint16_t)((t_s % 86400u) / (86400u / c->n_slots));
}

static void hist_close(EmHist *h, const AppConfig *c) {
  if (h->cur != 0xFF && h->acc_t > 0.0f) {
    float p = h->acc_e / h->acc_t, old = h->h[h->cur];
    float nw = old < 0.0f ? p : c->alpha * p + (1.0f - c->alpha) * old;
    if (!(h->acc_clip && old >= 0.0f && nw < old)) h->h[h->cur] = nw;
  }
  h->acc_e = h->acc_t = 0.0f;
  h->acc_clip = 0;
}

void em_hist_add(EmHist *h, const AppConfig *c, uint32_t t_prev, uint32_t t_now, float p_uW, int clipped) {
  uint32_t slot_s = 86400u / h->n, t;
  if (t_now - t_prev > 86400u) t_prev = t_now - 86400u;
  for (t = t_prev; t < t_now;) {
    uint8_t k = (uint8_t)em_slot(c, t);
    uint32_t end = t - t % slot_s + slot_s;  // slot_s divides 86400, so slots align with t
    if (end > t_now) end = t_now;
    if (k != h->cur) { hist_close(h, c); h->cur = k; }
    h->acc_e += p_uW * (float)(end - t);
    h->acc_t += (float)(end - t);
    h->acc_clip |= (uint8_t)(clipped != 0);
    t = end;
  }
  if (em_slot(c, t_now) != h->cur) { hist_close(h, c); h->cur = (uint8_t)em_slot(c, t_now); }
}

float em_forecast_uW(const EmHist *h, const AppConfig *c, uint16_t k, float p_in_uW) {
  float sum = 0.0f;
  for (int j = 0; j < c->horizon; j++) {
    float hv = h->h[(k + j) % h->n];
    if (hv < 0.0f) sum += p_in_uW;
    else sum += j == 0 ? 0.5f * p_in_uW + 0.5f * hv : hv;
  }
  return sum / c->horizon;
}

float em_night_uJ(const EmHist *h, const AppConfig *c, uint16_t k) {
  int j = 0, run = 0;
  // EM_NO_DATA (-1) < EM_DARK_UW: unknown slots are treated as night (conservative)
  while (j < h->n && h->h[(k + j) % h->n] >= EM_DARK_UW) j++;
  while (j < h->n && h->h[(k + j) % h->n] < EM_DARK_UW) { run++; j++; }
  return (float)run * (86400.0f / h->n) * (c->p_sleep_uW + c->e_cycle_uJ / (float)c->tlim_s[TLIM_MAX]);
}
