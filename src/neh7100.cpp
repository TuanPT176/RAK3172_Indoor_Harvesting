#include "neh7100.h"

// g_cfg.neh_reg[i] -> NEH7100 register address
static const uint8_t CFG_REG_ADDR[5] = {0x00, 0x01, 0x03, 0x04, 0x05};

static bool regIsAuto(int i) { return CFG_REG_ADDR[i] == 0x03 && g_cfg.neh_reg[i] == NEH_REG03_AUTO; }

void NEH7100::begin() {
  Wire.begin();
}

bool NEH7100::readRegister(uint8_t regAddr, uint8_t *val) {
  Wire.beginTransmission(address);
  Wire.write(regAddr);
  if (Wire.endTransmission() != 0) return false;

  if (Wire.requestFrom(address, (uint8_t)1) != 1 || !Wire.available()) return false;
  *val = Wire.read();
  return true;
}

bool NEH7100::readAll() {
  for (int i = 0; i < REG_COUNT; i++) {
    if (!readRegister(i, &reg[i])) return false;
  }
  return true;
}

void NEH7100::writeRegister(uint8_t reg, uint8_t val) {
  Wire.beginTransmission(address);
  Wire.write(reg);
  Wire.write(val);
  uint8_t status = Wire.endTransmission();
  if (status == 0) {
    Serial.printf("Ghi OK -> Reg 0x%02X = 0x%02X\r\n", reg, val);
  } else {
    Serial.printf("Ghi FAIL tai Reg 0x%02X\r\n", reg);
  }
}

void NEH7100::writeAllConfigs() {
  if (!g_cfg.neh_write) {
    Serial.println("[NEH] NEH=0: no register writes, current read only");
    return;
  }
  for (int i = 0; i < 5; i++) {
    if (regIsAuto(i)) continue;  // REG03 is driven by updateFrequency()
    writeRegister(CFG_REG_ADDR[i], g_cfg.neh_reg[i]);
    delay(10);
  }
}

uint16_t NEH7100::getCurrent_uA_x10() {
  uint8_t i_range = reg[0x09] & 0x03;
  uint8_t val = reg[0x0A];

  uint32_t current = 0;

  switch (i_range) {
    case 0: current = (val * 706) / 1000; break;  // 0.0706 µA
    case 1: current = (val * 478) / 100; break;   // 0.478 µA
    case 2: current = (val * 471) / 10; break;    // 4.71 µA
    case 3: current = val * 675; break;           // 67.5 µA
  }

  return (uint16_t)current;
}

void NEH7100::ensureConfig() {
  if (!g_cfg.neh_write) return;
  for (int i = 0; i < 5; i++) {
    if (regIsAuto(i) || reg[CFG_REG_ADDR[i]] == g_cfg.neh_reg[i]) continue;
    writeRegister(CFG_REG_ADDR[i], g_cfg.neh_reg[i]);
    delay(10);
  }
}

uint8_t NEH7100::encodeFreq(uint8_t fmax, uint8_t fmin) {
  return (fmax << 4) | (fmin);
}

void NEH7100::updateFrequency(uint16_t current_x10) {
  if (!g_cfg.neh_write || !g_cfg.nehauto_en || g_cfg.neh_reg[2] != NEH_REG03_AUTO) return;

  const uint16_t *thr = g_cfg.nehauto_x10;
  uint8_t val;
  if (current_x10 < thr[0]) {
    // Night
    val = encodeFreq(FREQ_64K, FREQ_32K);
  }
  else if (current_x10 < thr[1]) {
    // Weak light
    val = encodeFreq(FREQ_128K, FREQ_32K);
  }
  else if (current_x10 < thr[2]) {
    // Medium
    val = encodeFreq(FREQ_512K, FREQ_64K);
  }
  else {
    // Strong
    val = encodeFreq(FREQ_1M, FREQ_128K);
  }
  if (reg[0x03] != val) {
    writeRegister(0x03, val);
    delay(10);
  }
}
