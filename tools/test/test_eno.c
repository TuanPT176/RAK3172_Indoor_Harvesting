// ENO-AP unit tests: energy_model + scheduler MODE 2, with a tiny supercap plant.
// gcc -std=c99 -Wall -I../../src test_eno.c ../../src/app_config.c ../../src/scheduler.c ../../src/energy_model.c -lm -o te && ./te
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "app_config.h"
#include "energy_model.h"
#include "scheduler.h"

#define HW_VMAX_MV 3800.0  // NEH7100 stops charging here

static AppConfig cfg;

typedef double (*Profile)(uint32_t t);  // true harvest power, uW

static double office(uint32_t t) {  // weekdays 08:00-18:00 at 300 uW, day 0 = Monday
  uint32_t day = t / 86400 % 7, h = t % 86400 / 3600;
  return (day < 5 && h >= 8 && h < 18) ? 300.0 : 0.0;
}
static double steady120(uint32_t t) { (void)t; return 120.0; }

typedef struct {
  double v_min, v_end;
  int tx, crit;
  uint32_t max_gap;
  Decision last;
} Res;

static double e_abs(double v_mV) { return 0.5 * cfg.cap_mF * v_mV * v_mV * 1e-3; }
static double v_of(double e_uJ) { return sqrt(e_uJ * 2000.0 / cfg.cap_mF); }

// Run the node from t0 for dur seconds; I_h reads ih_scale * true current
static Res run(SchedCtx *x, Profile p, double v0, uint32_t t0, uint32_t dur, double ih_scale, bool neh_ok) {
  Res r = { 1e9, 0, 0, 0, 0, { 0, 0, 0 } };
  double e = e_abs(v0);
  uint32_t t = t0, last_tx = t0;
  while (t < t0 + dur) {
    double v = v_of(e);
    SchedMeas m = { t, (uint16_t)(v + 0.5), (uint16_t)(p(t) / (v * 1e-3) * 10.0 * ih_scale + 0.5), neh_ok };
    Decision d = scheduler_decide(&cfg, &m, x);
    if (v < r.v_min) r.v_min = v;
    if (d.state == 4) r.crit++;
    if (d.send) {
      e -= cfg.e_cycle_uJ;
      r.tx++;
      if (t - last_tx > r.max_gap) r.max_gap = t - last_tx;
      last_tx = t;
    }
    for (uint32_t s = 0; s < d.sleep_s; s += 60) {
      e += (p(t + s) - cfg.p_sleep_uW - cfg.p_leak_uW) * 60.0;
      if (e > e_abs(HW_VMAX_MV)) e = e_abs(HW_VMAX_MV);
      if (e < 0) e = 0;
    }
    t += d.sleep_s;
    r.last = d;
  }
  r.v_end = v_of(e);
  return r;
}

static Decision once(SchedCtx *x, uint32_t t, uint16_t v_mV, uint16_t ih_x10) {
  SchedMeas m = { t, v_mV, ih_x10, true };
  return scheduler_decide(&cfg, &m, x);
}

int main(void) {
  SchedCtx x;
  Decision d;
  Res r;
  cfg_defaults(&cfg);  // MODE 2, N=48 (30 min slots), horizon 24

  // 1. Full cap (clipped): T_min, trend skips samples near V_full, clipped samples only raise H
  scheduler_init(&x, &cfg);
  d = once(&x, 0, 3750, 100);
  assert(d.send && d.state == 1 && d.sleep_s == cfg.tlim_s[TLIM_MIN] && x.clipped);
  {
    EmTrend b; float p;
    em_trend_reset(&b, 6);
    for (int i = 0; i < 5; i++) em_trend_add(&b, i * 600, 3660 + i);  // >= V_full - 50
    assert(!em_trend_power(&b, &cfg, &p));
    EmHist h;
    em_hist_reset(&h, 48);
    h.h[0] = 100.0f;
    em_hist_add(&h, &cfg, 0, 900, 10.0f, 1);      // lower clipped reading in slot 0
    em_hist_add(&h, &cfg, 900, 1800, 10.0f, 1);   // reaching slot 1 closes slot 0
    assert(h.h[0] == 100.0f);
    em_hist_add(&h, &cfg, 1800, 3600, 300.0f, 1); // higher clipped reading may raise H
    assert(h.cur == 2 && fabsf(h.h[1] - 300.0f) < 1e-3f);
  }

  // 2. 14 h night after learning 3 weekdays: no CRITICAL, keeps sending through the night
  scheduler_init(&x, &cfg);
  r = run(&x, office, 3200, 0, 3 * 86400 + 18 * 3600, 1.0, true);  // Mon..Thu 18:00
  r = run(&x, office, r.v_end, 3 * 86400 + 18 * 3600, 14 * 3600, 1.0, true);
  printf("night14h: v_min=%.0f v_end=%.0f tx=%d crit=%d max_gap=%u\n", r.v_min, r.v_end, r.tx, r.crit, r.max_gap);
  assert(r.crit == 0 && r.v_min > cfg.vlim_mV[VLIM_TX_MIN] && r.tx >= 14);

  // 3. Weekend: Friday 18:00 -> Monday 08:00 = 62 h dark; must stay above V_crit, heartbeat bounds gaps
  scheduler_init(&x, &cfg);
  r = run(&x, office, 3200, 0, 4 * 86400 + 18 * 3600, 1.0, true);  // Mon..Fri 18:00
  double v_fri = r.v_end;
  r = run(&x, office, v_fri, 4 * 86400 + 18 * 3600, 62 * 3600, 1.0, true);
  printf("weekend62h: v_fri=%.0f v_min=%.0f v_end=%.0f tx=%d crit=%d max_gap=%u\n", v_fri, r.v_min, r.v_end, r.tx,
         r.crit, r.max_gap);
  assert(r.v_min > cfg.vlim_mV[VLIM_CRIT] && r.crit == 0);
  assert(r.max_gap <= cfg.tlim_s[TLIM_HEARTBEAT] + cfg.tlim_s[TLIM_MAX]);

  // 4. Steady light (~500 lx -> 120 uW): T settles near E_cycle/(P - P_sleep - P_leak), V stable
  scheduler_init(&x, &cfg);
  r = run(&x, steady120, 3200, 0, 3 * 86400, 1.0, true);
  r = run(&x, steady120, r.v_end, 3 * 86400, 86400, 1.0, true);
  double t_eq = cfg.e_cycle_uJ / (120.0 - cfg.p_sleep_uW - cfg.p_leak_uW);
  printf("steady120: T=%u (eq %.0f) v_end=%.0f tx/day=%d\n", r.last.sleep_s, t_eq, r.v_end, r.tx);
  assert(fabs(r.last.sleep_s - t_eq) <= 120.0 && r.last.state == 0);
  assert(fabs(r.tx - 86400.0 / t_eq) <= 10.0);

  // 5. V below V_crit: no TX, T_max, state 4
  scheduler_init(&x, &cfg);
  d = once(&x, 0, cfg.vlim_mV[VLIM_CRIT] - 1, 500);
  assert(!d.send && d.state == 4 && d.sleep_s == cfg.tlim_s[TLIM_MAX]);
  d = once(&x, 600, cfg.vlim_mV[VLIM_TX_MIN] - 1, 500);  // between V_crit and V_tx_min: skip TX
  assert(!d.send && d.state == 3);

  // 6. Slot wrap 23:30 -> 00:00: slot 47 closes, slot 0 opens, forecast window wraps
  {
    EmHist h;
    em_hist_reset(&h, 48);
    em_hist_add(&h, &cfg, 84600, 84600, 50.0f, 0);   // 23:30, opens slot 47
    assert(h.cur == 47);
    em_hist_add(&h, &cfg, 84600, 86700, 50.0f, 0);   // 00:05 next day
    assert(h.cur == 0 && fabsf(h.h[47] - 50.0f) < 1e-3f && h.h[0] == EM_NO_DATA);
    for (int k = 0; k < 48; k++) h.h[k] = k < 23 ? 10.0f : 0.0f;
    h.h[47] = 20.0f;
    // k=47, horizon 24: slot 47 -> 0.5*40+0.5*20 = 30, slots 0..22 -> 10
    float f = em_forecast_uW(&h, &cfg, 47, 40.0f);
    assert(fabsf(f - (30.0f + 23 * 10.0f) / 24.0f) < 1e-3f);
  }

  // 7. H not initialised: forecast falls back to P_in, E_night counts the whole day (unknown = dark)
  scheduler_init(&x, &cfg);
  d = once(&x, 0, 3200, 333);  // 33.3 uA * 3.2 V = 106.6 uW
  assert(fabsf(x.p_hat_uW - x.p_in_uW) < 1e-3f && fabsf(x.p_in_uW - 106.56f) < 0.1f);
  float e_night_day = 86400.0f * (cfg.p_sleep_uW + cfg.e_cycle_uJ / cfg.tlim_s[TLIM_MAX]);
  assert(fabsf(em_night_uJ(&x.hist, &cfg, 0) - e_night_day) < 1.0f);
  assert(x.e_target_uJ == fmaxf(cfg.f_target * x.e_usable_uJ, e_night_day));
  assert(d.sleep_s >= cfg.tlim_s[TLIM_MIN] && d.sleep_s <= cfg.tlim_s[TLIM_MAX] && d.sleep_s % 60 == 0);

  // 8. NEH read error: P_in comes from the voltage trend, k_cal untouched
  scheduler_init(&x, &cfg);
  run(&x, steady120, 3000, 0, 12 * 3600, 1.0, false);
  printf("neh_fail: p_in=%.1f trend_valid=%d k_cal=%.3f\n", x.p_in_uW, x.trend_valid, x.k_cal);
  assert(x.trend_valid && x.p_in_uW == x.p_trend_uW && fabs(x.p_in_uW - 120.0) < 18.0 && x.k_cal == cfg.k_cal);

  // 9. k_cal converges when I_h reads 30 % low
  scheduler_init(&x, &cfg);
  run(&x, steady120, 3000, 0, 3 * 86400, 1.0 / 1.3, true);
  printf("k_cal: %.3f (expect 1.3)\n", x.k_cal);
  assert(fabsf(x.k_cal - 1.3f) < 0.06f);

  // 10. ATC+TIME: set 12:00 at uptime 1000 s; H[] learned at boot-relative slot 0 moves to slot 24
  scheduler_init(&x, &cfg);
  x.hist.h[0] = 77.0f;
  scheduler_set_time_of_day(&x, 1000, 12 * 3600);
  assert((1000 + x.phase_offset_s) % 86400 == 12 * 3600 && em_slot(&cfg, 1000 + x.phase_offset_s) == 24);
  assert(x.hist.h[24] == 77.0f && x.hist.h[0] == EM_NO_DATA && x.hist.cur == 0xFF);
  // later the clock said 12:43 (slot 25) but it is really 00:00 (slot 0): shift by -25 slots
  scheduler_set_time_of_day(&x, 90000, 0);
  assert((90000 + x.phase_offset_s) % 86400 == 0 && x.hist.h[(24 + 48 - 25) % 48] == 77.0f);

  puts("test_eno: OK");
  return 0;
}
