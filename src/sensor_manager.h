#ifndef sensor_manager_h
#define sensor_manager_h

#include <Arduino.h>
#include "Adafruit_SHTC3.h"
#include "Adafruit_LTR329_LTR303.h"
#include "config.h"

#define LTR_WAIT_MS     250   // Max wait for first LTR303 sample after enable (~10 ms wake-up + 100 ms integration)
#define LTR_GAIN        4.0f  // must match setGain() in begin()
#define LTR_INT_100MS   1.0f  // integration 100 ms, must match setIntegrationTime()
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
  float luxNow();   // enable LTR303, one reading, back to standby (ATC+LUX)

private:
  Adafruit_SHTC3 shtc3;
  Adafruit_LTR303 ltr;
  uint32_t vbat_release_ms = 0;
  bool sht_ok = false;  // SHTC3 ACKed the last wake-up; the library's read loop hangs forever if it is absent
  bool ltr_ok = false;  // LTR303 found at boot

  float readLux();
  void ltrOn();
  bool shtWake();
};

#endif