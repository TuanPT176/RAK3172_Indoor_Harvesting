# Tóm tắt code — RAK3172 Indoor Harvesting

Cập nhật: 2026-10-28 (sau commit `e831f18`). Firmware Arduino (RAKwireless RUI3 BSP 4.2.4) cho RAK3172
(STM32WLE5) chạy bằng PV trong nhà → NEH7100 → siêu tụ 10 F. Ba chế độ lập lịch chọn lúc chạy qua UART
(MODE 0 chu kỳ cố định, MODE 1 ngưỡng baseline, MODE 2 ENO-AP) để so sánh A/B trên cùng phần cứng.
Bảng lệnh `ATC+` đầy đủ nằm trong [README](../README.md). Hướng dẫn sử dụng: [SETUP_ABP_OTAA.md](SETUP_ABP_OTAA.md),
[MODES.md](MODES.md), [SCENARIO_AB_TEST.md](SCENARIO_AB_TEST.md).

## Cấu trúc

| File | Dòng | Vai trò |
|---|---:|---|
| `RAK3172_Indoor_Harvesting.ino` | 44 | `setup()` khởi tạo, `loop()` gọi state machine; định nghĩa các biến toàn cục |
| `src/config.h` | 13 | Chân `VBAT_PIN` (PA15), địa chỉ NEH7100 `0x3C`, `REG_COUNT` 11 |
| `src/app_config.{h,c}` | 168 | **C thuần.** `AppConfig`, `cfg_defaults`, `cfg_valid` (mọi phạm vi), CRC-16/CCITT, `cfg_parse_float` |
| `src/config_cli.{h,cpp}` | 341 | Lệnh `ATC+` (bảng tham số chung), flash cấu hình và H[], downlink cấu hình, `uptimeS()`, cửa sổ 60 s |
| `src/energy_model.{h,c}` | 195 | **C thuần.** E_store, trend V(t), k_cal, profile H[N], dự báo P̂_in, E_night |
| `src/scheduler.{h,c}` | 171 | **C thuần.** `scheduler_decide()` cho MODE 0/1/2, luật an toàn, `scheduler_set_time_of_day()` |
| `src/state_machine.{h,cpp}` | 336 | INIT → COLLECT_DECIDE → TRANSMIT → SLEEP |
| `src/neh7100.{h,cpp}` | 140 | I2C NEH7100: đọc 11 thanh ghi, ghi REG00/01/03/04/05 từ cấu hình, REG03 tự động theo dòng |
| `src/sensor_manager.{h,cpp}` | 174 | SHTC3 (nhiệt độ, độ ẩm), LTR303 (lux = `lux_k` × lux datasheet, gain 4), ADC Vcap trung bình 8 mẫu |
| `src/ltr303_lux.h` | 20 | **C thuần.** Công thức lux LTR-303 (datasheet Appendix A, 3 dải theo tỉ lệ IR) |
| `src/LoRaWAN.{h,cpp}` | 167 | Chỉ đọc thông số RUI3, join OTAA có backoff, payload v2, nhận downlink |
| `tools/test/*.c` | 244 | Unit test gcc cho cấu hình, MODE 0/1 và ENO-AP |
| `tools/sim/sim.py` + `traces/` | 192 | Simulator Python gọi chính thư viện C qua ctypes |
| `tools/decoder/*.js` | 37 | Decoder TTN cho payload v2 + test bằng node |
| `tools/calib/fit_lux.py` | 49 | Fit hệ số `ATC+LUXCAL` từ cặp (ds, lux kế) |

Ba module C thuần (`app_config`, `energy_model`, `scheduler`) không gọi API RUI3/Arduino, nên được biên dịch
nguyên trạng cho firmware, unit test và simulator.

## Khởi động (`setup()`)

1. `Serial.begin(115200, RAK_AT_MODE)`, rồi `releaseVbatPin()` (bỏ pull-up reset của PA15 để cầu chia ổn định).
2. `cfgLoad()`: đọc `AppConfig` từ flash; sai version, CRC hoặc phạm vi thì nạp mặc định.
3. `cliRegister()`: đăng ký 24 lệnh `ATC+`.
4. `scheduler_init()` rồi `histLoad()`: khôi phục H[], k_cal và pha slot nếu N khớp.
5. `lora.begin()`: in NJM, band, DR, ADR, TXP, DevEUI hoặc DevAddr; đăng ký callback recv/send/join.
6. `pmic.begin()`, `writeAllConfigs()` (bỏ qua nếu `ATC+NEH=0`), `sensor.begin()`.
7. State machine đứng ở INIT cho đến khi hết cửa sổ cấu hình 60 s.

## Một chu kỳ

```
INIT ──(hết cửa sổ 60 s)──► COLLECT_DECIDE ──send──► TRANSMIT ──► SLEEP ──(deadline)──► COLLECT_DECIDE
                                  └──────── không gửi ───────────────────►┘
```

- **COLLECT_DECIDE**:
  1. Đánh thức cảm biến.
  2. Đọc NEH7100 3 lần cách nhau 20 ms, I_h = trung bình các lần đọc thành công. Dòng log `[SM] Sensor` in thêm raw `NEH 08/09/0A` (0x08: b4 OVP, b3 LVD, b2 SDF, b1 OCF, b0 Chip_OK; 0x09 I_RANGE; 0x0A I_MEASURE) để soi khi I_h = 0.
  3. Nếu lần đọc cuối thành công: `ensureConfig()` và `updateFrequency()`.
  4. `sensor.read()`: SHTC3, Vcap = trung bình 8 mẫu ADC (Vref 2.4 V × 3), LTR303: gain 4 (tới ~16 klux), tích phân 100 ms, đo mỗi 100 ms; `ltrOn()` bỏ mẫu cũ còn từ trước standby, chờ mẫu mới tối đa 250 ms; lux = `lux_k` × công thức datasheet; mẫu bị cờ invalid (ví dụ bão hoà) gửi 0 và in `INVALID`.
  5. `SchedMeas{uptime_s, v_mV, ih_x10, neh_ok}` → `scheduler_decide()`.
  6. `DEBUG=1` ép ngủ 30 s.
  7. Lưu H[] nếu đã quá 6 h từ lần lưu trước; in dòng `LOG` theo `LOGRATE`.
- **TRANSMIT**:
  1. OTAA chưa join: gọi `join()` (giữ tham số `AT+JOIN` đã lưu) và chờ callback tối đa 30 s. Join hỏng thì ngủ theo backoff 30 s → 60 → … → 1800 s.
  2. Gửi payload v2 trên `fport_up` (confirm/retry lấy từ `AT+CFM`/`AT+RETY`).
  3. Chờ `tx_done` tối đa 30 s, rồi áp dụng downlink cấu hình đang chờ (nếu có).
- **SLEEP**:
  1. Cho cảm biến ngủ, đặt deadline = bây giờ + T.
  2. Trong cửa sổ cấu hình thì `delay(10)` để AT vẫn được xử lý; ngoài cửa sổ thì `api.system.sleep.all(phần còn lại)`.
  3. UART RX hoặc sự kiện LoRa đánh thức sớm thì lần gọi sau ngủ tiếp phần còn lại, nên chu kỳ không bị lệch.

## Bộ lập lịch (`scheduler.c`)

`estimate()` chạy ở **mọi** MODE (để payload P̂_in và H[] so sánh được giữa các MODE), sau đó MODE chọn T.

| MODE | Quy tắc | State |
|---|---|---|
| 0 | Luôn gửi, T = `PERIOD` | 15 |
| 1 | Ngưỡng V (`THRV`) × sáng/tối (I_h ≥ `THRI`, đơn vị 0.1 µA) → `THRT` | 8 HIGH, 9/10 NORMAL sáng/tối, 11/12 LOW sáng/tối, 13 CRITICAL (không gửi) |
| 2 | ENO-AP (dưới đây) + luật an toàn | 4 V < V_crit (không gửi, T_max) · 2 quá T_heartbeat (ép gửi) · 3 V < V_tx_min (không gửi) · 1 V ≥ V_full (T_min) · 0 bình thường |

Heartbeat được xét trước V_tx_min: trên V_tx_min thì chu kỳ nào cũng gửi, nên heartbeat chỉ có tác dụng ở dải V_crit…V_tx_min.

ENO-AP:

1. `P_in = k_cal·I_h·V`; nếu đọc NEH lỗi thì lấy `P_trend` (hoặc 0 khi trend chưa hợp lệ).
2. `P̂_in` = trung bình H[] của `horizon` slot tới (slot hiện tại = `0.5·P_in + 0.5·H[k]`; slot chưa có dữ liệu dùng `P_in`).
3. `E_target = max(f_target·E_usable, E_night)`.
4. `P_alloc = P̂_in + K·(E_store − E_target)/(horizon·slot_s)`.
5. `T = E_cycle/(P_alloc − P_sleep)`, hoặc T_max khi mẫu số ≤ 0.
6. Kẹp T vào [T_min, T_max], rồi vào [0.5·T_prev, 2·T_prev], làm tròn 60 s.

## Mô hình năng lượng (`energy_model.c`)

- `em_store_uJ = 0.5·C·(V² − V_min²)`, kẹp ≥ 0 (đơn vị mF, mV → µJ).
- **Trend:** bộ đệm vòng W mẫu `(t, V, E_cycle đã tiêu sau mẫu)`, bỏ mẫu ≥ V_full − 50 mV. Hệ số góc tính bằng bình phương tối thiểu. `P_trend = C·mean(V)·dV/dt + P_sleep + ΣE_cycle/Δt + P_leak`, chỉ hợp lệ khi có ≥ 3 mẫu.
- **k_cal:** `(1−λ)·k_cal + λ·P_trend/(I_h·V)` khi trend hợp lệ, V < V_full, NEH đọc được và cả hai > 5 µW. Kẹp vào [0.5, 2].
- **H[N]:**
  - Công suất được giữ nguyên trên khoảng giữa hai mẫu và chia theo ranh giới slot; slot bị nhảy qua cũng được cập nhật.
  - Khi rời slot: `H[k] = α·P_avg + (1−α)·H[k]` (giá trị đầu tiên gán thẳng).
  - Mẫu bị clipped chỉ được làm tăng H[k].
- **E_night:** từ slot hiện tại, bỏ qua các slot sáng rồi đếm chuỗi slot tối kế tiếp (H < 2 µW; slot chưa có dữ liệu tính là tối). Kết quả × slot_s × (P_sleep + E_cycle/T_max).
- **Đặt giờ:** `scheduler_set_time_of_day()` đổi `phase_offset_s` và xoay H[] để slot hiện tại giữ dữ liệu của nó.

## Dữ liệu lưu flash (`api.system.flash`, user partition)

| Offset | Nội dung | Ghi khi |
|---|---|---|
| `0x000` | `AppConfig` (version 2, thêm `lux_k`; CRC-16 trên các byte sau trường crc) | `ATC+SAVE`, downlink `SAVE` |
| `0x800` | `HistStore`: version 1, CRC, N, phase_s, k_cal, H[96] (page 2 KB riêng) | mỗi 6 h, `ATC+HIST=0`, `ATC+TIME` |

Key và thông số LoRaWAN do RUI3 tự lưu qua lệnh `AT+` gốc; code không bao giờ ghi chúng.

## Payload v2 (16 byte, big-endian, port `fport_up`)

`ver=2 | mode<<4|state | temp int16 0.01 °C | RH % | Vcap mV | I_h 0.1 µA | lux | T_next s | P̂_in 0.1 µW | E_store/E_usable %`.
Decoder: `tools/decoder/ttn_decoder_v2.js`.

## Biến toàn cục

| Biến | Nơi định nghĩa | Ý nghĩa |
|---|---|---|
| `g_cfg` | `app_config.c` | Cấu hình đang chạy |
| `g_sched` | `.ino` | `SchedCtx`: đầu ra ước lượng, trend, H[], pha, last_tx |
| `g_sensor`, `current_x10`, `g_neh_ok`, `d` | `.ino` | Số đo và quyết định gần nhất (payload, `ATC+STATUS`) |
| `tx_done` | `.ino` | Cờ do callback send đặt |
| `g_awake_until_ms` | `config_cli.cpp` | Hạn cửa sổ cấu hình (60 s sau reset hoặc sau mỗi lệnh `ATC+`) |

## Build, test, simulator

- **Firmware:** `arduino-cli compile --fqbn rak_rui:stm32:WisDuoRAK3172EvaluationBoard`, nạp bằng `arduino-cli upload -p COM19 …`.
  - ROM thật là **195 888 / 200 704 B (97.6 %)**, còn trống 4 816 B. Con số arduino-cli in ra (88 %) chỉ tính `.text` + `.data`, bỏ qua `.rodata`; muốn đo đúng thì dùng `arm-none-eabi-size -A`.
  - RAM khoảng 73 %.
- **Unit test (gcc, ví dụ MSYS2 ucrt64):** `tools/test/test_config_sched.c` (cấu hình, CRC, parser số thực, công thức lux LTR303, MODE 0/1) và `tools/test/test_eno.c` (10 ca: tụ đầy, đêm 14 h, cuối tuần 62 h, ánh sáng ổn định, V < V_crit, slot quay vòng, H rỗng, NEH lỗi, k_cal hội tụ, đặt giờ). Lệnh chạy có trong README.
- **Simulator:** `python tools/sim/sim.py tools/sim/traces/office_week.csv --repeat 3 [--plot sim.png]`.
  - Tự build `tools/sim/build/libeno.dll` bằng gcc.
  - Mô hình tụ có điện áp tối đa phần cứng (NEH ngừng nạp) và ngưỡng brownout.
  - Xuất uplink/ngày, khoảng trống lớn nhất, % thời gian CRITICAL / tụ đầy / node tắt, hiệu suất, ΔV/ngày.
  - Vẽ đồ thị cần matplotlib (chưa cài trên máy này).

## Giới hạn đã biết

- **Không có RTC:** pha slot chạy tiếp từ lần lưu H[] cuối (lệch ≤ 6 h + thời gian reset); cần gửi lại `ATC+TIME` sau mỗi lần reset.
- **Chu kỳ không gửi được tính tốn 0 µJ** (năng lượng đo được gộp vào P_sleep).
- **Parser số thực** chỉ nhận số thập phân không dấu.
- **3 lần đọc NEH cách nhau 20 ms** có thể ra cùng giá trị, vì chưa rõ tốc độ cập nhật thanh ghi dòng của NEH7100.
- **Ký tự đầu tiên khi UART đánh thức** có thể bị mất; nên gửi `AT` trước rồi mới gửi lệnh.
- **Flash còn khoảng 4.7 KB.**
- **Lux chỉ hiệu chuẩn 1 hệ số** (`lux = k × ds`, qua gốc). Đổi gain/integration thì phải sửa cả `LTR_GAIN`/`LTR_INT_100MS`. Từ 2026-10-28 lux dùng công thức datasheet thay cho `0.07·ch0 − 0.02·ch1`, nên số liệu lux trên dashboard trước và sau ngày này không so trực tiếp được.
- **Chưa kiểm chứng trên board:** TX ở MODE 2, downlink cấu hình, `ATC+NEH=0`, join OTAA. Board thử nghiệm hiện có Vcap ≈ 2.17 V và I_h = 0. Ngày 2026-10-28: Vcap ≈ 3.68–3.78 V (gần OVP 3.8 V của REG00 = 0x48) thì I_h = 0 dù lux > 1000; lúc Vcap 2.86 V đọc được 9.5 µA.
