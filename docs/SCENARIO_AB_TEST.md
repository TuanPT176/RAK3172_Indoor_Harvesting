# Kịch bản mẫu: node văn phòng, ABP trên TTN, so sánh MODE 1 với MODE 2

**Tình huống:** một node RAK3172 mới đặt trên bàn văn phòng (đèn bật 08–18 h các ngày làm việc), gửi lên TTN
bằng ABP. Mục tiêu là so sánh baseline ngưỡng (MODE 1) với ENO-AP (MODE 2) trên cùng phần cứng, mỗi chế độ
chạy 7 ngày.

Thời gian: khoảng 30 phút để setup, cộng 2 tuần đo. Cần có: board đã nạp firmware, cáp UART (COM19, 115200),
một device ABP trên TTN (xem [SETUP_ABP_OTAA.md](SETUP_ABP_OTAA.md)).

## Ngày 0: setup và kiểm tra (khoảng 30 phút)

1. **Nạp tụ trước khi bắt đầu.** Đặt node dưới đèn cho đến khi `ATC+STATUS=?` báo `Vcap_mV` ≥ 3000. Nếu bắt
   đầu ở khoảng 2.17 V như board hiện tại, cả hai MODE sẽ ở state không gửi (4 hoặc 13) và kết quả so sánh
   không có ý nghĩa.

2. **Nhập key ABP** (một lần duy nhất; RUI3 tự lưu):
   ```
   AT+NWM=1
   AT+NJM=0
   AT+BAND=9
   AT+DEVADDR=<8 hex từ TTN>
   AT+NWKSKEY=<32 hex từ TTN>
   AT+APPSKEY=<32 hex từ TTN>
   AT+CLASS=A
   AT+ADR=1
   AT+DR=5
   AT+TXP=0
   AT+CFM=0
   ATZ
   ```
   Log khởi động phải có `NJM=ABP band=9 DR=5 ADR=1 TXP=0 class=0` và `Device Address is <DevAddr>`.

3. **Thử đường TX** (trong 60 s sau reset):
   ```
   ATC+MODE=0
   ATC+PERIOD=60
   ```
   Kỳ vọng sau khoảng 60 s, giống log đo thật trên board:
   ```
   [SM] Decision - State: 15, Send: YES, Sleep: 60, ...
   Data Packet:
   0x02 0x0F 0x0A 0x1A 0x3E 0x08 0x7B ...
   Successfully sent
   +EVT:TX_DONE
   ```
   Trên TTN Live data phải có `decoded_payload` với `mode: 0, state: 15`. Nếu chưa có, dán decoder
   `tools/decoder/ttn_decoder_v2.js` vào Payload formatters.

4. **Bắt đầu lượt A (MODE 1)** (gửi `AT` trước nếu node đang ngủ giữa hai lần TX thử):
   ```
   ATC+DEFAULT
   ATC+TIME=hh:mm
   ATC+HIST=0
   ATC+MODE=1
   ATC+LOGRATE=1
   ATC+SAVE
   ATC+CFG=?
   ```
   - `ATC+DEFAULT` đưa mọi tham số về mặc định, nên cả hai lượt dùng chung `VLIM`, `LOAD`, `CAP`.
   - `ATC+TIME` nhập giờ thật lúc gõ lệnh.
   - `ATC+HIST=0` cho H[] bắt đầu từ rỗng.
   - Kiểm tra `ATC+CFG=?` in `ATC+MODE=1` và `ATC+PERIOD=600`.

5. **Ghi lại điểm xuất phát:** `ATC+STATUS=?` (Vcap, giờ) để cuối lượt so sánh ΔV.

## Ngày 1–7: lượt A (MODE 1)

- **Không cần thao tác gì.** Kiểm tra hằng ngày trên TTN: `mode: 1`, `state` nằm trong 8–13, `t_next_s` thuộc
  `THRT`, `vcap_v` không giảm liên tục.
- **Nếu node bị reset** (mất nguồn, bấm reset): cấu hình vẫn giữ, chỉ cần gõ lại `ATC+TIME=hh:mm` trong 60 s.
- **Nếu node im lặng lâu:** có thể nó đang ở state 13 (Vcap < 2.8 V), là hành vi đúng của MODE 1. Ghi lại
  khoảng trống đó vì đây là một chỉ số so sánh.

## Ngày 7: chuyển sang lượt B (MODE 2)

Cách A, qua UART:
```
AT
ATC+STATUS=?
ATC+TIME=hh:mm
ATC+HIST=0
ATC+MODE=2
ATC+SAVE
```
Ghi lại Vcap cuối lượt A từ `ATC+STATUS=?`. `ATC+HIST=0` xoá phần H[] đã học trong lượt A, để MODE 2 bắt đầu
công bằng từ rỗng. Bỏ lệnh này nếu bạn muốn MODE 2 dùng luôn profile đã học.

Cách B, từ xa qua TTN: gửi downlink FPort `10`, payload hex `4D4F44453D323B53415645` (`MODE=2;SAVE`). Node nhận
sau uplink kế tiếp; UART in `[DL] MODE -> OK` và `[DL] SAVE -> OK`. Cách này không xoá được H[]: `HIST` và
`TIME` chỉ dùng qua UART.

Kỳ vọng ngày đầu của MODE 2:
- H[] còn rỗng, nên P̂_in bám theo P_in hiện tại.
- E_target = 70 % E_usable (f_target 0.7), vì E_night của một ngày toàn slot "chưa biết" vẫn nhỏ hơn mức này.
- T thay đổi dần (không quá ×2 hoặc ÷2 mỗi chu kỳ, bước 60 s), trong khoảng 600–3600 s.
- `ATC+HIST=?` bắt đầu có số ở các slot đã đi qua.

## Ngày 8–14: lượt B (MODE 2)

- **Trên TTN:** `mode: 2`, `state` trong 0–4, `p_in_uw` khác 0 khi có đèn.
- **Ban đêm và cuối tuần:** T tăng dần về 3600 s. Nếu Vcap xuống dưới 2.8 V, node bỏ TX (state 3) nhưng vẫn
  gửi heartbeat sau mỗi 10800 s (state 2). Không bao giờ có khoảng trống quá khoảng 4 h, trừ khi V < V_crit (state 4).
- **Hằng ngày** (tuỳ chọn): `ATC+STATUS=?` để xem `k_cal` (sẽ tự hội tụ), và `ATC+HIST=?` để xem profile ngày.

## Ngày 14: tổng hợp và so sánh

Lấy dữ liệu từ TTN (Live data hoặc storage/MQTT) cho hai khoảng 7 ngày:

| Chỉ số | Cách tính từ payload | Lượt A (MODE 1) | Lượt B (MODE 2) |
|---|---|---|---|
| Uplink/ngày | Số gói / 7 | | |
| Khoảng trống lớn nhất | Khoảng cách lớn nhất giữa hai gói liên tiếp | | |
| % chu kỳ CRITICAL | Số gói state 13 (A) hoặc 4 (B) / tổng số gói | | |
| ΔV/ngày | (`vcap_v` cuối − đầu) / 7 | | |
| Lux trung bình | Trung bình `lux` | | |

So sánh lux trung bình trước khi kết luận: hai tuần đo tuần tự nên ánh sáng có thể khác nhau. Nếu lux lệch
nhiều, có thể ghi trace thật (`time_s,P_in_uW`, lấy từ `p_in_uw` hoặc từ `I_h × V`) rồi chạy cả hai MODE trên
cùng trace:

```
python tools/sim/sim.py <trace>.csv --repeat 2 --modes 1,2
```

Tham khảo: trên trace văn phòng mẫu 3 tuần, simulator cho MODE 1 là 62.4 uplink/ngày, khoảng trống tối đa
30.5 h; MODE 2 là 60.8 uplink/ngày, khoảng trống tối đa 3.0 h, 0 % CRITICAL.

## Kết thúc

Để node chạy tiếp ở MODE 2 (mặc định), hoặc đưa về mặc định:
```
ATC+DEFAULT
ATC+LOGRATE=0
ATC+SAVE
```
Key ABP không bị ảnh hưởng bởi các lệnh `ATC+`.
