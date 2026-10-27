#include "sensor_manager.h"
#include "udrv_adc.h"

#define VREFINT_CAL_RAW (*(const uint16_t *)0x1FFF75AAUL)  // STM32WL factory VREFINT_CAL

static float a = 6.35;
static float b = 50;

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
  if (!shtc3.begin()) {
    Serial.println("SHTC3 not found");
  } else Serial.println("Found SHTC3 sensor");
  analogReadResolution(12);
  Wire.begin();
  if (!ltr.begin()) {
    Serial.println("LTR303 not found!");
  } else {
    Serial.println("LTR303 OK");

    ltr.setGain(LTR3XX_GAIN_48);
    ltr.setIntegrationTime(LTR3XX_INTEGTIME_100);
    ltr.setMeasurementRate(LTR3XX_MEASRATE_200);
  }
}

SensorData SensorManager::read() {
  SensorData d;
  sensors_event_t humidity, temp;
  shtc3.getEvent(&humidity, &temp);

  d.temp = (int16_t)lroundf(temp.temperature * 100);  // 0.01 °C
  d.humi = humidity.relative_humidity;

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
  d.lux = 0;
  // LTR303: first sample is ready ~wake-up + integration time after enable
  uint32_t t0 = millis();
  while (!ltr.newDataAvailable() && millis() - t0 < LTR_WAIT_MS) {
    delay(5);
  }
  if (ltr.newDataAvailable()) {
    uint16_t ch0, ch1;

    if (ltr.readBothChannels(ch0, ch1)) {
      float lux_raw = getLux(ch0, ch1);
      // float lux_cal = calibrateLux(lux_raw);
      d.lux = lux_raw;

      Serial.print("Lux: ");
      Serial.println(lux_raw);
    }
  }
  return d;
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

void SensorManager::SensorWake() {
  Wire.beginTransmission(0x70);
  Wire.write(0x35);
  Wire.write(0x17);
  Wire.endTransmission();
  delay(1);  // SHTC3 wake-up: 240 us max
  ltr.enable(true);  // read() waits for the first LTR303 sample

  Serial.println("Sensors → Wake");
}

float SensorManager::getLux(uint16_t ch0, uint16_t ch1) {
  float lux = 0.07f * ch0 - 0.02f * ch1;
  if (lux < 0) lux = 0;
  return lux;
}

float SensorManager::calibrateLux(float lux_raw) {
  float lux = a * lux_raw + b;
  return max(0.0f, lux);
}

