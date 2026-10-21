#ifndef scheduler_h
#define scheduler_h

// Scheduling decision, pure C: measurements come in as parameters (runs on PC too).

#include <stdint.h>
#include <stdbool.h>
#include "app_config.h"
#include "energy_model.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
  uint32_t uptime_s;
  uint16_t v_mV;      // supercap voltage
  uint16_t ih_x10;    // harvest current, 0.1 uA
  bool     neh_ok;    // NEH7100 read succeeded
} SchedMeas;

// Keep the output block first: tools/sim/sim.py mirrors it with ctypes.
typedef struct {
  float    p_in_uW;         // harvest power used this cycle
  float    p_trend_uW;      // voltage-trend estimate (valid if trend_valid)
  float    p_hat_uW;        // forecast over the horizon
  float    e_store_uJ;
  float    e_usable_uJ;
  float    e_target_uJ;
  float    k_cal;
  uint8_t  trend_valid;
  uint8_t  clipped;         // V >= V_full
  uint8_t  started;
  uint32_t t_prev_s;        // last sleep decision
  uint32_t last_tx_s;
  uint32_t last_t_s;        // uptime of the previous sample
  uint32_t phase_offset_s;  // uptime + offset = time of day for H[] slots
  EmTrend  trend;
  EmHist   hist;
} SchedCtx;

typedef struct {
  bool     send;
  uint32_t sleep_s;
  uint8_t  state;     // MODE 2: 0-4, MODE 1: 8-13, MODE 0: 15
} Decision;

extern const uint32_t sched_ctx_size;  // sizeof(SchedCtx), checked by the simulator

void     scheduler_init(SchedCtx *ctx, const AppConfig *cfg);
Decision scheduler_decide(const AppConfig *cfg, const SchedMeas *m, SchedCtx *ctx);
// Align H[] slots with wall time: tod_s = seconds since midnight now; learned H[] rotates along
void     scheduler_set_time_of_day(SchedCtx *ctx, uint32_t uptime_s, uint32_t tod_s);

#ifdef __cplusplus
}
#endif

#endif
