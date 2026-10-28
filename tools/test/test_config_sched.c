// gcc -std=c99 -Wall -I../../src test_config_sched.c ../../src/app_config.c ../../src/scheduler.c ../../src/energy_model.c -o t && ./t
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include "app_config.h"
#include "scheduler.h"
#include "energy_model.h"
#include "ltr303_lux.h"

static Decision run(const AppConfig *c, uint16_t v_mV, uint16_t ih_x10) {
  SchedMeas m = { 0, v_mV, ih_x10, true };
  SchedCtx ctx = { 0 };
  return scheduler_decide(c, &m, &ctx);
}

int main(void) {
  AppConfig c, t;
  cfg_defaults(&c);
  assert(cfg_valid(&c));
  assert(c.crc16 == cfg_crc(&c));
  t = c; t.period_s = 601; assert(cfg_crc(&t) != c.crc16);

  // Range / consistency checks
  t = c; t.mode = 3; assert(!cfg_valid(&t));
  t = c; t.thrv_mV[1] = 2800; assert(!cfg_valid(&t));               // not ascending
  t = c; t.vlim_mV[VLIM_CRIT] = 2900; assert(!cfg_valid(&t));       // V_crit > V_tx_min
  t = c; t.n_slots = 7; assert(!cfg_valid(&t));                     // 86400 % 7 != 0
  t = c; t.horizon = 49; assert(!cfg_valid(&t));
  t = c; t.k_cal = 2.5f; assert(!cfg_valid(&t));
  t = c; t.tlim_s[TLIM_MIN] = 4000; assert(!cfg_valid(&t));         // T_min > T_max
  t = c; t.fport_dl = 0; assert(!cfg_valid(&t));
  t = c; t.nehauto_x10[2] = 100; assert(!cfg_valid(&t));

  t = c; t.lux_k = 0.0f; assert(!cfg_valid(&t));
  t = c; t.lux_k = 101.0f; assert(!cfg_valid(&t));

  // LTR303 datasheet lux: three IR-ratio bands, / gain / (integration / 100 ms), 0 when IR dominates
  assert(ltr303_lux(0, 0, 4, 1) == 0.0f);
  assert(fabsf(ltr303_lux(1000, 200, 4, 1) - (1.7743f * 1000 + 1.1059f * 200) / 4) < 0.01f);  // ratio 0.17
  assert(fabsf(ltr303_lux(1000, 1000, 1, 1) - (4.2785f - 1.9548f) * 1000) < 0.1f);            // ratio 0.50
  assert(fabsf(ltr303_lux(300, 700, 1, 2) - (0.5926f * 300 + 0.1185f * 700) / 2) < 0.01f);    // ratio 0.70
  assert(ltr303_lux(100, 900, 1, 1) == 0.0f);                                                  // ratio 0.90

  // Float parser used by ATC+ (strtof replacement)
  float f;
  assert(cfg_parse_float("0.05", &f) && fabsf(f - 0.05f) < 1e-6f);
  assert(cfg_parse_float("80000", &f) && f == 80000.0f);
  assert(cfg_parse_float(".5", &f) && f == 0.5f && cfg_parse_float("1.", &f) && f == 1.0f);
  assert(!cfg_parse_float("", &f) && !cfg_parse_float(".", &f) && !cfg_parse_float("-1", &f) &&
         !cfg_parse_float("1e3", &f) && !cfg_parse_float("1.2.3", &f) && !cfg_parse_float("1 ", &f));

  // MODE 1: current threshold in 0.1 uA (400 = 40 uA)
  c.mode = 1;
  Decision d = run(&c, 2700, 1000); assert(!d.send && d.state == 13 && d.sleep_s == 3600);
  d = run(&c, 2900, 399);  assert(d.send && d.state == 12 && d.sleep_s == 1800);  // 39.9 uA = dark
  d = run(&c, 2900, 400);  assert(d.send && d.state == 11 && d.sleep_s == 1200);  // 40 uA = light
  d = run(&c, 3100, 50);   assert(d.state == 10 && d.sleep_s == 1200);            // old bug: 5 uA counted as light
  d = run(&c, 3100, 2000); assert(d.state == 9 && d.sleep_s == 900);
  d = run(&c, 3300, 0);    assert(d.state == 8 && d.sleep_s == 600);

  // MODE 0: fixed period, always send
  c.mode = 0;
  d = run(&c, 2000, 0); assert(d.send && d.state == 15 && d.sleep_s == 600);

  // E_store = 0.5*C*(V^2 - Vmin^2): 10 F, 3.7 V, 2.6 V -> 34.65 J
  assert(fabsf(em_store_uJ(10000, 3700, 2600) - 3.465e7f) < 1e3f);
  assert(em_store_uJ(10000, 2500, 2600) == 0.0f);

  puts("test_config_sched: OK");
  return 0;
}
