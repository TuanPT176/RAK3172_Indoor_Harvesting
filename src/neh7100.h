#ifndef neh7100_h
#define neh7100_h
#define FREQ_32K   0
#define FREQ_64K   1
#define FREQ_128K  2
#define FREQ_256K  3
#define FREQ_512K  4
#define FREQ_1M    5

#include <Arduino.h>
#include <Wire.h>
#include "config.h"
#include "app_config.h"

class NEH7100 {
public:
  void begin();
  bool readAll();                 // false on any I2C error
  void writeAllConfigs();         // REG00/01/03/04/05 from g_cfg, nothing if NEH=0
  uint16_t getCurrent_uA_x10();
  void ensureConfig();            // uses reg[] from the last readAll()
  uint8_t encodeFreq(uint8_t fmax, uint8_t fmin);
  void updateFrequency(uint16_t current_x10);  // 0.1 uA, thresholds from NEHAUTO
  uint8_t reg[REG_COUNT];

private:
  bool readRegister(uint8_t reg, uint8_t *val);
  void writeRegister(uint8_t reg, uint8_t val);

  uint8_t address = NEH7100_ADDR;
};

#endif
