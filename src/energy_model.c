#include "energy_model.h"

float em_store_uJ(uint32_t cap_mF, float v_mV, float vmin_mV) {
  // mF * mV^2 = 1e-9 J = 1e-3 uJ
  float e = 0.5f * (float)cap_mF * (v_mV * v_mV - vmin_mV * vmin_mV) * 1e-3f;
  return e > 0.0f ? e : 0.0f;
}
