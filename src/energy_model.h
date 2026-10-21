#ifndef energy_model_h
#define energy_model_h

// Supercap energy model, pure C (runs on PC too).

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// 0.5*C*(V^2 - Vmin^2) in uJ, clamped >= 0
float em_store_uJ(uint32_t cap_mF, float v_mV, float vmin_mV);

#ifdef __cplusplus
}
#endif

#endif
