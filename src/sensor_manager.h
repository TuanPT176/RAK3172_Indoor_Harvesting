#ifndef sensor_manager_h
#define sensor_manager_h

#include <Arduino.h>
#include "Adafruit_SHTC3.h"
#include "Adafruit_LTR329_LTR303.h"
#include "config.h"

#define LTR_WAIT_MS     250   // Max wait for first LTR303 sample after enable (~10 ms wake-up + 100 ms integration)
#define VBAT_SETTLE_MS  1000  // PA15 node settle time after releasing the reset pull-up (RC decay)

struct SensorData {
  int16_t temp;   // 0.01 °C
  uint8_t humi;
  float vbat;
  float lux;
};

class SensorManager {
public:
  void releaseVbatPin();
  void begin();
  SensorData read();
  void SensorWake();
  void SensorSleep();

private:
  Adafruit_SHTC3 shtc3;
  Adafruit_LTR303 ltr;
  uint32_t vbat_release_ms = 0;

  float getLux(uint16_t ch0, uint16_t ch1);
  float calibrateLux(float lux_raw);
};

#endif