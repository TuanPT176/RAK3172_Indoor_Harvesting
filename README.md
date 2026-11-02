# RAK3172 Indoor Harvesting Node

This project is an **energy-harvesting LoRaWAN sensor node** for environmental monitoring. It supports ultra-low power operation using a supercapacitor and solar harvesting.

---

# 🔗 Live Dashboard (Grafana)

📊 You can monitor real-time data here:
👉 **[Grafana Dashboard](https://link.uit.edu.vn/GrafanaRaingauge)**

Features:

* Battery voltage (supercapacitor)
* Harvesting current
* Temperature & humidity
* Light intensity (lux)
* Node state (energy mode)

---

# 📂 Project Structure

```id="h4b3f0"
.
├── src/                            # Firmware source code
├── docs/                           # CODE_SUMMARY, SETUP_ABP_OTAA, MODES, SCENARIO_AB_TEST
│   └── node-red/
│   |   └── flow.json
|   └──grafana/
│       └── dashboard.json
├── tools/test/                     # gcc unit tests (config, scheduler, ENO-AP)
├── tools/sim/                      # Python simulator (ctypes on the same C scheduler)
├── tools/decoder/                  # TTN payload v2 decoder
└── RAK3172_Indoor_Harvesting.ino   # Main firmware
└── README.md
```

---

# ⚙️ System Overview

## 🧩 System Architecture

![System Diagram](docs/system_diagram.png)

---

## 🔋 Energy Flow

```id="0t9s6o"
Indoor PV Panel → NEH7100 → Supercapacitor → MCU
                  NEH7100 → MCU
```

* NEH7100 handles MPPT and regulation
* Supercapacitor stores energy (max 3.8V)
* MCU adapts behavior based on energy availability

---

# ⚙️ Firmware Features

* Adaptive scheduling (energy-aware)
* LoRaWAN uplink (TTN compatible)
* Multi-sensor support:

  * SHTC3 (Temp/Humidity)
  * LTR303 (Lux)
* Dynamic sleep control

---

# 🚀 Getting Started

## 1. Hardware Setup

* RAK3172
* NEH7100 PMIC
* Supercapacitor (Low Leakage-current )
* Sensors (SHTC3, LTR303)

---

## 2. Software Setup

* Install Arduino IDE
* Install RAKwireless BSP in Arduino IDE
* Select correct board
* Upload firmware

---

## 3. Configuration (UART, no recompiling)

Step-by-step guides: [docs/SETUP_ABP_OTAA.md](docs/SETUP_ABP_OTAA.md) (first setup, ABP/OTAA flows),
[docs/MODES.md](docs/MODES.md) (MODE 0/1/2 with their ATC+ commands), [docs/SCENARIO_AB_TEST.md](docs/SCENARIO_AB_TEST.md)
(worked example: office node, 7 days MODE 1 vs 7 days MODE 2).

Everything is configured over the RUI3 AT console (115200 8N1). The firmware **never writes
LoRaWAN keys or RX delays**: they are stored by RUI3 itself through its native AT commands. It only writes
ADR/DR/TXP when a config downlink asks for them, and raises DR to 3 when it finds a DR too small for the
16-byte payload (AS923 dwell time: DR2 carries 11 B).

**When can I type commands?**
- For **60 s after reset** the node stays awake (config window). Any `ATC+` command restarts the 60 s.
- While sleeping, UART RX does wake `sleep.all()` (RUI3 `HAL_UARTEx_WakeupCallback`), but the first
  character can be lost: send an empty line / `AT` first, then the command. The node re-sleeps for
  the rest of its period, so the schedule is not shifted.
- Remotely: downlink on `FPORT` downlink port (default 10), ASCII, e.g. `MODE=1;PERIOD=900;SAVE` or
  `ADR=0;DR=5`. It takes any `ATC+` parameter plus `SAVE`/`DEFAULT`, and radio items `ADR=0|1`, `DR=3..5`,
  `TXP=0..7` (stored by RUI3 at once). The node answers right away on the same port with `OK` or
  `ERR <item>`. Details in [docs/MODES.md](docs/MODES.md).

### Application commands (`ATC+`)

Full reference in the RUI3 manual style (help/read/write forms, ranges, return codes, real outputs, downlink
encoding): [docs/AT_COMMAND_MANUAL.md](docs/AT_COMMAND_MANUAL.md).

Read: `ATC+X=?` · write: `ATC+X=a,b,...` (`:` also accepted) → `OK` / `AT_PARAM_ERROR`.
Writes are range- and consistency-checked as a whole and apply immediately; `ATC+SAVE` persists them
(flash, CRC-16 + version; bad CRC/version → defaults).

| Command | Values (default) | Meaning |
|---|---|---|
| `ATC+MODE` | `2` | 0 fixed period, 1 threshold baseline, 2 ENO-AP |
| `ATC+PERIOD` | `600` | MODE 0 period, s (30–65535) |
| `ATC+THRV` | `2800,3000,3300` | MODE 1 V thresholds crit, low, normal (mV, ascending) |
| `ATC+THRI` | `400` | MODE 1 light/dark threshold, **0.1 µA** (400 = 40 µA) |
| `ATC+THRT` | `600,900,1200,1200,1800,3600` | MODE 1 sleep s: high, normal+light, normal+dark, low+light, low+dark, crit |
| `ATC+CAP` | `10000` | supercap, mF |
| `ATC+VLIM` | `2600,2800,2700,3700` | V_min, V_tx_min, V_crit, V_full (mV, V_min < V_crit ≤ V_tx_min < V_full) |
| `ATC+TLIM` | `600,3600,10800` | T_min, T_max, T_heartbeat (s) |
| `ATC+ALG` | `0.5,48,24,0.7,1.0` | α, N slots (≤96, divides 86400), horizon (≤N), f_target, K |
| `ATC+EIN` | `6,0.05,1.0` | W (3–32), λ, k_cal (0.5–2) |
| `ATC+LOAD` | `175000,30,5` | E_cycle µJ, P_sleep µW, P_leak µW |
| `ATC+NEH` | `0x48,0x67,auto,0x20,0x06` | REG00, REG01, REG03 (`auto` = NEHAUTO), REG04, REG05. `ATC+NEH=0`: no I2C writes, current read only |
| `ATC+NEHAUTO` | `1,200,1000,2500` | REG03 auto enable, thresholds 0.1 µA (night/weak/medium/strong) |
| `ATC+FPORT` | `2,10` | uplink port, config-downlink port |
| `ATC+DEBUG` | `0` | 1 = force 30 s sleep |
| `ATC+LOGRATE` | `0` | print `LOG,uptime_s,mode,state,send,V_mV,Ih_x10,lux,T_next_s` every n cycles (0 off) |
| `ATC+LUXCAL` | `1.0` | lux = k × LTR303 datasheet lux (enclosure/window factor, 0 < k ≤ 100) |
| `ATC+LUX` | `=?` | one LTR303 reading now: `Lux: <k·ds> (ds <datasheet lux>, ch0, ch1[, INVALID])` |
| `ATC+SAVE` | – | write config to flash |
| `ATC+DEFAULT` | – | load defaults into RAM (then `ATC+SAVE`) |
| `ATC+CFG` | – | print all `ATC+` values |
| `ATC+STATUS` | – | uptime, mode/state, last V/I_h/lux/T/RH, NEH ok, NJM/joined, join backoff, window left, P_in/P_trend/P̂_in, k_cal, E/E_target % |
| `ATC+TIME` | `=hh:mm` / `=?` | set/read the time of day used for H[] slots (learned H[] rotates along, saved to flash) |
| `ATC+HIST` | `=?` / `=0` | print H[k] (µW, `-` = no data), slot, phase, k_cal / clear H[] + k_cal (RAM and flash) |

### LTR303 lux calibration

The enclosure window attenuates light, so each node gets one factor `k` (lux = k × datasheet lux, gain 4,
up to ~16 klux). Config version 2 adds `k`: after flashing this firmware the stored config falls back to
defaults, so dump `ATC+CFG=?` first and re-send it.

1. Put a reference lux meter next to the sensor window, same direction.
2. At 4–6 light levels (e.g. 50, 200, 500, 1000, 3000 lux, avoid flicker / moving shadows), send `ATC+LUX=?`
   (send `AT` first, the first byte after UART wake can be lost) and note the `ds` value with the meter reading.
3. Write `ds,ref` rows to a CSV and run `python tools/calib/fit_lux.py points.csv`.
4. Send the printed `ATC+LUXCAL=k` and `ATC+SAVE`; check with `ATC+LUX=?` (first number ≈ meter).

If a reading shows `INVALID`, the channels saturated: use less light (or a lower gain in `sensor_manager`).

## 4. LoRaWAN (TTN, AS923-2) with native RUI3 AT

ABP (keys come from the TTN console, never from this repo):

```
AT+NWM=1
AT+NJM=0
AT+BAND=9
AT+DEVADDR=<8 hex>
AT+APPSKEY=<32 hex>
AT+NWKSKEY=<32 hex>
AT+CLASS=A
AT+ADR=1
AT+DR=5
AT+TXP=0
AT+CFM=0
AT+RX1DL=5
ATZ
```

`AT+RX1DL` must equal the network server's RX1 delay (ChirpStack profile `Harvest_v2`: 5 s; on TTN set
Rx1 delay 5 in Advanced MAC settings). If they differ the node misses every downlink, ADR backs off,
and data stops.

OTAA (the firmware joins by itself when a send is due; failed joins back off 30 s → 60 → … → 30 min):

```
AT+NWM=1
AT+NJM=1
AT+BAND=9
AT+DEVEUI=<16 hex>
AT+APPEUI=<16 hex>
AT+APPKEY=<32 hex>
AT+ADR=1
AT+CFM=0
ATZ
```

Confirmed/retry come from `AT+CFM` / `AT+RETY`; join tries from the stored `AT+JOIN` parameters.

# 📦 Payload v2 (FPORT 2, 16 bytes, big-endian)

| Byte | Field | Unit |
|---:|---|---|
| 0 | version = 2 | |
| 1 | `mode << 4 \| state` | |
| 2–3 | temperature, int16 | 0.01 °C |
| 4 | humidity, uint8 | % |
| 5–6 | Vcap, uint16 | mV |
| 7–8 | I_h, uint16 | 0.1 µA |
| 9–10 | lux, uint16 | lx |
| 11–12 | T_next, uint16 | s |
| 13–14 | P̂_in, uint16 | 0.1 µW (forecast, computed in every mode) |
| 15 | E_store/E_usable, uint8 | % (>100 above V_full) |

TTN decoder: [tools/decoder/ttn_decoder_v2.js](tools/decoder/ttn_decoder_v2.js) (test: `node tools/decoder/test_decoder.js`).

# 🧠 Schedulers

`scheduler_decide(&cfg, &meas, &ctx)` (pure C, [src/scheduler.c](src/scheduler.c)).

MODE 0: send every `PERIOD`, state 15. MODE 1 (baseline threshold, current compared in 0.1 µA):

| State | Name | Vcap | I_h | TX | Sleep |
|---:|---|---|---|---|---|
| 13 | CRITICAL | < THRV[0] | any | no | THRT[5] |
| 12 | LOW dark | < THRV[1] | < THRI | yes | THRT[4] |
| 11 | LOW light | < THRV[1] | ≥ THRI | yes | THRT[3] |
| 10 | NORMAL dark | < THRV[2] | < THRI | yes | THRT[2] |
| 9 | NORMAL light | < THRV[2] | ≥ THRI | yes | THRT[1] |
| 8 | HIGH | ≥ THRV[2] | any | yes | THRT[0] |

## MODE 2: ENO-AP

Pure C in [src/energy_model.c](src/energy_model.c) and [src/scheduler.c](src/scheduler.c); measurements come
in through `SchedMeas` (V = mean of 8 ADC samples, I_h = mean of 3 NEH7100 reads, taken before TX).
The estimators run in every mode, so H[] and the payload's P̂_in are comparable across modes.

1. `E_store = 0.5·C·(V² − V_min²)` (≥ 0), `E_usable` = same at V_full.
2. Trend: ring buffer of W samples (t, V, E_cycle spent). `P_trend = C·mean(V)·dV/dt + P_sleep + ΣE_cycle/Δt + P_leak`,
   samples ≥ V_full − 50 mV skipped, valid with ≥ 3 samples.
3. `P_in = k_cal·I_h·V`; NEH read error → `P_trend`. When the trend is valid, V < V_full and both > 5 µW:
   `k_cal ← (1−λ)k_cal + λ·P_trend/(I_h·V)`, clamped [0.5, 2].
4. Daily profile H[N]: power is integrated per slot (`slot = t_day / (86400/N)`); leaving a slot does
   `H[k] = α·P_avg + (1−α)·H[k]` (first value assigned). Samples with V ≥ V_full may only raise H[k].
   H[], k_cal and the slot phase are saved to flash every 6 h (no RTC: after a reset the phase resumes
   from the last save; set wall time with `ATC+TIME=hh:mm`).
5. `P̂_in` = mean H over the next `horizon` slots (current slot `0.5·P_in + 0.5·H[k]`, empty slots → P_in).
6. `E_night` = next run of slots with H < 2 µW (unknown = dark) × slot_s × (P_sleep + E_cycle/T_max);
   `E_target = max(f_target·E_usable, E_night)`.
7. `P_alloc = P̂_in + K·(E_store − E_target)/(horizon·slot_s)`, `T = E_cycle/(P_alloc − P_sleep)` (T_max if ≤ 0),
   clamped [T_min, T_max] and [0.5·T_prev, 2·T_prev], rounded to 60 s.

| State | Rule (priority top-down) | TX | Sleep |
|---:|---|---|---|
| 4 | V < V_crit | no | T_max |
| 2 | no uplink for T_heartbeat | forced | T |
| 3 | V < V_tx_min | no | T |
| 1 | V ≥ V_full | yes | T_min |
| 0 | otherwise | yes | T |

The heartbeat is checked before V_tx_min: above V_tx_min every cycle sends anyway, so the heartbeat is only
useful in the V_crit…V_tx_min band.

## Tests and simulator

Unit tests (gcc, e.g. MSYS2 ucrt64), including full cap / clipping, 14 h night, 62 h dark weekend,
steady 500 lx, V < V_crit, slot wrap 23:30→00:00, empty H, NEH read error and k_cal convergence:

```
cd tools/test
gcc -std=c99 -Wall -I../../src test_config_sched.c ../../src/app_config.c ../../src/scheduler.c ../../src/energy_model.c -lm -o t && ./t
gcc -std=c99 -Wall -I../../src test_eno.c ../../src/app_config.c ../../src/scheduler.c ../../src/energy_model.c -lm -o te && ./te
```

Simulator: runs MODE 0/1/2 on a `time_s,P_in_uW` trace through the same C code (built into
`tools/sim/build/` with gcc on PATH). Plots need `pip install matplotlib`.

```
python tools/sim/sim.py tools/sim/traces/office_week.csv --repeat 3 --plot sim.png
```

Options: `--modes 0,1,2 --v0 3200 --vmax-hw 3800 --v-brownout 1800 --ih-scale 1.0 --cap-mF --e-cycle --p-sleep --p-leak`.
Metrics: uplinks/day, longest gap, % time V < V_crit, % time V ≥ V_full, % time browned out, energy use
efficiency (1 − energy wasted at full cap / harvested), ΔV/day.

Example, office week (weekdays 08–18 h at 300 µW, weekends dark), 3 weeks from 3.2 V, defaults:

| Mode | uplink/day | max gap | crit % | dead % | ΔV/day |
|---:|---:|---:|---:|---:|---:|
| 0 (600 s) | 87.8 | 56.8 h | 84.2 | 39.4 | −68.8 mV |
| 1 | 62.4 | 30.5 h | 1.3 | 0 | −23.6 mV |
| 2 | 60.8 | 3.0 h | 0 | 0 | −19.0 mV (→ −5.7 over 10 weeks: settles near 2.8 V) |

# 🛠️ Hardware (Open Source)

📁 Located in `/Hardware` of the original RainGauge_LoRaWAN_ABP_Lib repo

## Included Files:

* 📐 Schematic (PDF)
* 🧱 PCB Layout (Altium/KiCad)
* 📋 BOM (Bill of Materials)

## Design Highlights:

* NEH7100 energy harvesting PMIC
* Supercapacitor storage
* Low-leakage voltage divider
* Optional LTR303 light sensor

---

# 📊 Hardware Notes

## VBAT Measurement

```id="1h4e3g"
VBAT → Divider → ADC (PA15)
```

---

# 📈 Calibration

## Voltage:

```cpp id="d0c1gh"
V = Vref * (ADC / 4095.0) * scale_factor;
```

## Lux:

```cpp id="drh6j3"
lux = 0.07 * CH0 - 0.02 * CH1;
```

---

# Backend Server Setup

This project uses the following data pipeline:

TTN → Node-RED (MQTT) → InfluxDB v2.7.12 → Grafana Dashboard

## 1. Architecture Overview

- **TTN (The Things Network)**: Receives LoRaWAN uplink data from the device.
- **Node-RED**: Subscribes to TTN via MQTT, decodes payload, and forwards data to InfluxDB.
- **InfluxDB v2.7.12**: Stores time-series data.
- **Grafana**: Visualizes data through dashboards.

---

## 2. Prerequisites

- A registered TTN application and end-device
- MQTT API key from TTN
- Node-RED installed
- InfluxDB v2.7.12 installed
- Grafana installed

---

## 3. TTN Configuration

1. Go to your TTN Console.
2. Create an **Application** and **End Device**.
3. Navigate to:
   - **Integrations → MQTT**
4. Get the following credentials:
   - Broker: `eu1.cloud.thethings.network` (or your region)
   - Port: `1883`
   - Username: `app_id`
   - Password: `NNSXS...` (API Key)

---

## 4. Node-RED Setup

### Import Flow

Import the provided Node-RED flow:

bash
node-red/
└── flow_nodered.json

---

## 4. InfluxDB v2.7.12 Setup

### 1. Requirements

Make sure the following services are already installed and running:

- InfluxDB v2.7.12
- Node-RED (configured separately)

---

### 2. Configuration Files

Example structure:

```bash
influxdb/
├── bucket.json
├── org.json
└── sample_data.lp

```

🚀 *Autonomous IoT powered by ambient energy*
