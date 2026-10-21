#ifndef scheduler_h
#define scheduler_h

// Scheduling decision, pure C: measurements come in as parameters (runs on PC too).

#include <stdint.h>
#include <stdbool.h>
#include "app_config.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
  uint32_t uptime_s;
  uint16_t v_mV;      // supercap voltage
  uint16_t ih_x10;    // harvest current, 0.1 uA
  bool     neh_ok;    // NEH7100 read succeeded
} SchedMeas;

typedef struct {
  uint32_t t_prev_s;  // last sleep decision
} SchedCtx;

typedef struct {
  bool     send;
  uint32_t sleep_s;
  uint8_t  state;     // MODE 2: 0-4, MODE 1: 8-13, MODE 0: 15
} Decision;

Decision scheduler_decide(const AppConfig *cfg, const SchedMeas *m, SchedCtx *ctx);

#ifdef __cplusplus
}
#endif

#endif
