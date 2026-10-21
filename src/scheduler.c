#include "scheduler.h"

static Decision mk(bool send, uint32_t sleep_s, uint8_t state) {
  Decision d = { send, sleep_s, state };
  return d;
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

Decision scheduler_decide(const AppConfig *cfg, const SchedMeas *m, SchedCtx *ctx) {
  Decision d;
  if (cfg->mode == 0) d = mk(true, cfg->period_s, 15);
  else d = mode_threshold(cfg, m);  // shortcut: MODE 2 (ENO-AP) not implemented yet, runs MODE 1
  ctx->t_prev_s = d.sleep_s;
  return d;
}
