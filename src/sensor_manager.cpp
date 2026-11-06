#include "sensor_manager.h"
#include "udrv_adc.h"
#include "app_config.h"
#include "ltr303_lux.h"

#define VREFINT_CAL_RAW (*(const uint16_t *)0x1FFF75AAUL)  // STM32WL factory VREFINT_CAL

// PA15 comes out of reset as JTDI with the internal pull-up enabled, which
// holds the VBAT divider node at VDD (raw ~3945). analogRead() switches the
// pin to analog/no-pull; the node then decays back through the divider.
// Call this as early as possible in setup().
void SensorManager::releaseVbatPin() {
  analogReadResolution(12);
  analogRead(VBAT_PIN);
  vbat_release_ms = millis();
}

void SensorManager::begin() {
  Wire.begin();
  shtWake();  // an MCU-only reset (ATZ, flashing) leaves SHTC3 asleep, and asleep it fails begin()'s address probe
  if (!shtc3.begin()) {
    Serial.println("SHTC3 not found");
  } else Serial.println("Found SHTC3 sensor");
  analogReadResolution(12);
  ltr_ok = ltr.begin();
  if (!ltr_ok) {
    Serial.println("LTR303 not found!");
  } else {
    Serial.println("LTR303 OK");

    // Gain 4: 0.25..16k lux. Gain 48 tops out near 1.3k lux and flagged noon samples invalid (sent as 0).
    // Must match LTR_GAIN / LTR_INT_100MS in sensor_manager.h
    ltr.setGain(LTR3XX_GAIN_4);
    ltr.setIntegrationTime(LTR3XX_INTEGTIME_100);
    ltr.setMeasurementRate(LTR3XX_MEASRATE_100);  // first sample ~110 ms after enable
  }
}

SensorData SensorManager::read() {
  SensorData d = {};  // temp and RH stay 0 when SHTC3 is missing
  if (sht_ok) {
    sensors_event_t humidity, temp;
    shtc3.getEvent(&humidity, &temp);
    d.temp = (int16_t)lroundf(temp.temperature * 100);  // 0.01 °C
    d.humi = humidity.relative_humidity;
  } else {
    Serial.println("SHTC3 missing, temp/RH = 0");
  }

  const float ADC_MAX = 4095.0;     // 12-bit ADC
  const float VOLTAGE_DIVIDER = 3.0;

  // Only the first read after boot waits: node still decaying from the pull-up
  uint32_t since_release = millis() - vbat_release_ms;
  if (since_release < VBAT_SETTLE_MS) {
    delay(VBAT_SETTLE_MS - since_release);
  }

  uint32_t adc_sum = 0, vref_sum = 0;
  for (int i = 0; i < 8; i++) {
    adc_sum += analogRead(VBAT_PIN);
    vref_sum += analogRead(UDRV_ADC_CHANNEL_VREFINT);
  }
  float adc_value = adc_sum / 8.0f;
  // STM32WL ADC is ratiometric to VDDA and RUI3's analogReference() is a no-op:
  // VDDA = 3.3 V * VREFINT_CAL / VREFINT_raw (factory value, 12-bit at 3.3 V)
  float vdda = vref_sum ? 3.3f * VREFINT_CAL_RAW / (vref_sum / 8.0f) : 3.3f;

  // Calculate battery voltage: V = (ADC_raw/4095) * VDDA * divider_ratio
  float voltage = (adc_value / ADC_MAX) * vdda * VOLTAGE_DIVIDER;
  
  Serial.print("VBAT_PIN: ");
  Serial.print(VBAT_PIN);
  Serial.print(" - ADC: ");
  Serial.print(adc_value);
  Serial.print(" - VDDA: ");
  Serial.print(vdda, 3);
  Serial.print(" - SupCap: ");
  Serial.print(voltage, 3);
  Serial.print("V - ");
  d.vbat = voltage;
  d.lux = readLux();
  return d;
}

// Waits for a fresh LTR303 sample (sensor enabled), prints it, returns lux_k * datasheet lux (0 if none/invalid)
float SensorManager::readLux() {
  if (!ltr_ok) {
    Serial.println("Lux: no LTR303");
    return 0;
  }
  // LTR303: first sample is ready ~wake-up + integration time after enable
  uint32_t t0 = millis();
  while (!ltr.newDataAvailable() && millis() - t0 < LTR_WAIT_MS) {
    delay(5);
  }
  if (!ltr.newDataAvailable()) {
    Serial.println("Lux: no sample");
    return 0;
  }
  uint16_t ch0, ch1;
  bool valid = ltr.readBothChannels(ch0, ch1);  // invalid flag: e.g. channels saturated at this gain
  float lux_ds = ltr303_lux(ch0, ch1, LTR_GAIN, LTR_INT_100MS);
  float lux = g_cfg.lux_k * lux_ds;
  Serial.printf("Lux: %.1f (ds %.1f, ch0 %u, ch1 %u%s)\r\n", lux, lux_ds, ch0, ch1, valid ? "" : ", INVALID");
  return valid ? lux : 0;
}

// ATC+LUX: one reading on demand, for calibration against a reference lux meter
float SensorManager::luxNow() {
  ltrOn();
  float lux = readLux();
  ltr.enable(false);
  return lux;
}

void SensorManager::ltrOn() {
  ltr.enable(true);
  uint16_t ch0, ch1;
  ltr.readBothChannels(ch0, ch1);  // drop a sample left from before standby so readLux() waits for a fresh one
}

void SensorManager::SensorSleep() {
  // ===== SHTC3 sleep =====
  Wire.beginTransmission(0x70);
  Wire.write(0xB0);
  Wire.write(0x98);
  Wire.endTransmission();
  ltr.enable(false);

  Serial.println("Sensors → Sleep");
}

// SHTC3 wake-up command; its ACK doubles as the presence check before each read
bool SensorManager::shtWake() {
  Wire.beginTransmission(0x70);
  Wire.write(0x35);
  Wire.write(0x17);
  sht_ok = Wire.endTransmission() == 0;
  delay(1);  // SHTC3 wake-up: 240 us max
  return sht_ok;
}

void SensorManager::SensorWake() {
  shtWake();
  if (ltr_ok) ltrOn();  // read() waits for the first LTR303 sample

  Serial.println("Sensors → Wake");
}


