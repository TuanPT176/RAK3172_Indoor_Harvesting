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
├── docs/                           # Documentation
│   └── node-red/
│   |   └── flow.json
|   └──grafana/
│       └── dashboard.json
├── tools/test/                     # gcc unit tests (pure-C config/scheduler)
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

Everything is configured over the RUI3 AT console (115200 8N1). The firmware **never writes
LoRaWAN keys or radio parameters**: they are stored by RUI3 itself through its native AT commands.

**When can I type commands?**
- For **60 s after reset** the node stays awake (config window). Any `ATC+` command restarts the 60 s.
- While sleeping, UART RX does wake `sleep.all()` (RUI3 `HAL_UARTEx_WakeupCallback`), but the first
  character can be lost: send an empty line / `AT` first, then the command. The node re-sleeps for
  the rest of its period, so the schedule is not shifted.
- Remotely: downlink on `FPORT` downlink port (default 10), ASCII, e.g. `MODE=1;PERIOD=900;SAVE`.

### Application commands (`ATC+`)

Read: `ATC+X=?` · write: `ATC+X=a,b,...` (`:` also accepted) → `OK` / `AT_PARAM_ERROR`.
Writes are range- and consistency-checked as a whole and apply immediately; `ATC+SAVE` persists them
(flash, CRC-16 + version; bad CRC/version → defaults).

| Command | Values (default) | Meaning |
|---|---|---|
| `ATC+MODE` | `2` | 0 fixed period, 1 threshold baseline, 2 ENO-AP (*not implemented yet → runs MODE 1*) |
| `ATC+PERIOD` | `600` | MODE 0 period, s (30–65535) |
| `ATC+THRV` | `2800,3000,3300` | MODE 1 V thresholds crit, low, normal (mV, ascending) |
| `ATC+THRI` | `400` | MODE 1 light/dark threshold, **0.1 µA** (400 = 40 µA) |
| `ATC+THRT` | `600,900,1200,1200,1800,3600` | MODE 1 sleep s: high, normal+light, normal+dark, low+light, low+dark, crit |
| `ATC+CAP` | `10000` | supercap, mF |
| `ATC+VLIM` | `2600,2800,2700,3700` | V_min, V_tx_min, V_crit, V_full (mV, V_min < V_crit ≤ V_tx_min < V_full) |
| `ATC+TLIM` | `600,3600,10800` | T_min, T_max, T_heartbeat (s) |
| `ATC+ALG` | `0.5,48,24,0.5,1.0` | α, N slots (≤96, divides 86400), horizon (≤N), f_target, K |
| `ATC+EIN` | `6,0.05,1.0` | W (3–32), λ, k_cal (0.5–2) |
| `ATC+LOAD` | `80000,30,5` | E_cycle µJ, P_sleep µW, P_leak µW |
| `ATC+NEH` | `0x48,0x67,auto,0x20,0x06` | REG00, REG01, REG03 (`auto` = NEHAUTO), REG04, REG05. `ATC+NEH=0`: no I2C writes, current read only |
| `ATC+NEHAUTO` | `1,200,1000,2500` | REG03 auto enable, thresholds 0.1 µA (night/weak/medium/strong) |
| `ATC+FPORT` | `2,10` | uplink port, config-downlink port |
| `ATC+DEBUG` | `0` | 1 = force 30 s sleep |
| `ATC+LOGRATE` | `0` | print `LOG,uptime_s,mode,state,send,V_mV,Ih_x10,lux,T_next_s` every n cycles (0 off) |
| `ATC+SAVE` | – | write config to flash |
| `ATC+DEFAULT` | – | load defaults into RAM (then `ATC+SAVE`) |
| `ATC+CFG` | – | print all `ATC+` values |
| `ATC+STATUS` | – | uptime, mode/state, last V/I_h/lux/T/RH, NEH ok, NJM/joined, join backoff, window left |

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
ATZ
```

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
| 13–14 | P̂_in, uint16 | 0.1 µW (0 until ENO-AP) |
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

Unit tests (gcc, e.g. MSYS2 ucrt64):

```
cd tools/test
gcc -std=c99 -Wall -I../../src test_config_sched.c ../../src/app_config.c ../../src/scheduler.c ../../src/energy_model.c -o t && ./t
```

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
