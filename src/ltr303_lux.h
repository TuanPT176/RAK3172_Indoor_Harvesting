#ifndef ltr303_lux_h
#define ltr303_lux_h

// LTR-303ALS-01 lux formula (datasheet Appendix A), pure C so the PC unit tests can use it.
// ch0 = visible+IR, ch1 = IR; gain = ALS gain (1..96); int_100ms = integration time / 100 ms.

#include <stdint.h>

static inline float ltr303_lux(uint16_t ch0, uint16_t ch1, float gain, float int_100ms) {
  if (ch0 + ch1 == 0) return 0.0f;
  float ratio = (float)ch1 / ((float)ch0 + ch1);
  float lux;
  if (ratio < 0.45f) lux = 1.7743f * ch0 + 1.1059f * ch1;
  else if (ratio < 0.64f) lux = 4.2785f * ch0 - 1.9548f * ch1;
  else if (ratio < 0.85f) lux = 0.5926f * ch0 + 0.1185f * ch1;
  else return 0.0f;  // IR-dominated: outside the datasheet model
  return lux / gain / int_100ms;
}

#endif
