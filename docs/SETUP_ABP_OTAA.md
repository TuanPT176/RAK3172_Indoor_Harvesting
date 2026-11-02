# Setup thiết bị: ABP và OTAA

Key và thông số LoRaWAN được nhập bằng **lệnh AT gốc của RUI3**. RUI3 ghi chúng xuống flash ngay khi gõ lệnh,
nên chúng giữ nguyên qua reset, mất nguồn và cả khi nạp lại firmware. Firmware chỉ đọc các giá trị này.
Cấu hình ứng dụng (`ATC+`) là phần riêng, chỉ được giữ sau khi chạy `ATC+SAVE`.
Không đưa key vào source, README hay git.

## Bước chung (cả ABP và OTAA)

1. **Nạp firmware:** Arduino IDE hoặc
   `arduino-cli upload -p COM19 --fqbn rak_rui:stm32:WisDuoRAK3172EvaluationBoard`.
2. **Mở UART:** 115200 8N1, gửi CR LF. Trong 60 s sau reset node luôn thức; mỗi lệnh `ATC+` gia hạn thêm
   60 s. Nếu node đang ngủ, gửi `AT` trước rồi mới gửi lệnh.
3. **Kiểm tra board:** `AT+VER=?` phải ra `RUI_4.2.4_RAK3172-E`. `AT+DEVEUI=?` cho DevEUI in trên nhãn module.
4. **Chọn chế độ mạng:** `AT+NWM=1` (LoRaWAN). Board có thể tự khởi động lại; log in `Current Work Mode: LoRaWAN.`
5. **Làm theo một trong hai flow bên dưới.**
6. **Cấu hình ứng dụng** (xem [MODES.md](MODES.md)), tối thiểu:
   ```
   ATC+TIME=hh:mm
   ATC+MODE=2
   ATC+SAVE
   ```
7. **TTN:** Payload formatters → Uplink → Custom Javascript → dán `tools/decoder/ttn_decoder_v2.js`.

## Flow ABP

```
TTN: tạo end device (ABP) ──► lấy DevAddr, NwkSKey, AppSKey
        │
UART:   AT+NJM=0 → AT+BAND=9 → AT+DEVADDR / AT+NWKSKEY / AT+APPSKEY → thông số radio → ATZ
        │
Boot log: NJM=ABP, Device Address is <DevAddr>
        │
Chu kỳ đầu (sau 60 s): gửi luôn, không cần join
```

1. **Trên TTN:**
   - Register end device → Enter manually.
   - Frequency plan **Asia 920–923 MHz (AS923 Group 2)**.
   - LoRaWAN version 1.0.x, Activation mode **ABP**.
   - Bấm Generate cho DevAddr, NwkSKey, AppSKey.
2. **Trên UART** (thay `<...>` bằng giá trị lấy từ TTN, dạng hex liền, không có dấu cách):
   ```
   AT+NJM=0
   AT+BAND=9
   AT+DEVADDR=<8 hex>
   AT+NWKSKEY=<32 hex>
   AT+APPSKEY=<32 hex>
   AT+CLASS=A
   AT+ADR=1
   AT+DR=5
   AT+TXP=0
   AT+CFM=0
   AT+RX1DL=5
   ATZ
   ```
   `AT+RX1DL` phải bằng RX1 delay của server: profile `Harvest_v2` trên ChirpStack là 5 s; trên TTN đặt Rx1 delay = 5
   trong Advanced MAC settings. Lệch nhau thì node không nhận được downlink nào, ADR tụt DR dần và data dừng
   (sự cố harves-1 ngày 2026-10-30).
3. **Kiểm tra log khởi động:**
   ```
   FW build <ngày giờ build>
   NJM=ABP band=9 DR=5 ADR=1 TXP=0 class=0
   Device Address is 260B7547
   ```
   Kiểm tra thêm `AT+RX1DL=?` (phải ra `5`).
4. **Thử gửi:** đặt `ATC+MODE=0`, `ATC+PERIOD=60` rồi chờ `Successfully sent` + `+EVT:TX_DONE`. Trên TTN Live data
   phải thấy `decoded_payload`. Xong thì trả lại MODE (xem [MODES.md](MODES.md)).

Ghi chú ABP:
- RUI3 lưu và khôi phục bộ đếm khung (FCnt) qua reset, nên TTN không loại gói. Nếu bạn đổi key hoặc xoá flash,
  hãy bật "Reset frame counters" trên TTN, hoặc tạo lại device.
- RUI3 ghi lại page flash mỗi khi FCnt đổi (gần như mỗi uplink). Với chu kỳ rất ngắn, page đó có thể mòn sau vài tháng.

## Flow OTAA

```
TTN: tạo end device (OTAA) với DevEUI của module ──► lấy JoinEUI, AppKey
        │
UART:   AT+NJM=1 → AT+BAND=9 → AT+DEVEUI / AT+APPEUI / AT+APPKEY → thông số radio → ATZ
        │
Boot log: NJM=OTAA, DevEUI is <DevEUI>
        │
Chu kỳ đầu cần gửi ──► firmware tự join() ──► OK: gửi ngay
                                            └► lỗi: ngủ 30 s → 60 → … → 1800 s rồi thử lại
```

1. **Trên TTN:**
   - Register end device → Enter manually.
   - Frequency plan **AS923 Group 2**, LoRaWAN 1.0.x, Activation mode **OTAA**.
   - DevEUI: điền DevEUI của module (lấy bằng `AT+DEVEUI=?`).
   - JoinEUI (AppEUI): điền `0000000000000000` hoặc giá trị bạn chọn.
   - AppKey: bấm Generate.
2. **Trên UART:**
   ```
   AT+NJM=1
   AT+BAND=9
   AT+DEVEUI=<16 hex>
   AT+APPEUI=<16 hex>
   AT+APPKEY=<32 hex>
   AT+CLASS=A
   AT+ADR=1
   AT+CFM=0
   ATZ
   ```
3. **Kiểm tra log khởi động:** `NJM=OTAA ...` và `DevEUI is ...`. Không cần gõ `AT+JOIN`: firmware tự join khi
   đến lượt gửi. Log lúc join:
   ```
   [SM] OTAA not joined, joining...
   Join callback, status 0
   ```
   Nếu join hỏng thì log in `[SM] Join failed, retry in 30s`, và thời gian chờ nhân đôi mỗi lần, tối đa 1800 s.
   `ATC+STATUS=?` cho biết `joined` và `join_backoff_s`.

Ghi chú OTAA:
- Phiên join **không** được lưu, nên sau mỗi lần reset node phải join lại; việc này tự động.
- DevNonce được RUI3 lưu flash trước mỗi lần join, nên TTN không từ chối join sau reset.
- Node chỉ join khi bộ lập lịch quyết định gửi. Khi Vcap dưới V_crit hoặc V_tx_min (MODE 2), hay dưới THRV[0]
  (MODE 1), node sẽ không join cho đến khi tụ nạp lại.
- Số lần thử join trong một lượt lấy từ tham số `AT+JOIN` đã lưu; firmware gọi `join()` không tham số nên không ghi đè các tham số này.

## Đổi ABP ↔ OTAA sau này

Gõ lại `AT+NJM` cùng bộ key tương ứng, rồi `ATZ`. Cấu hình `ATC+` và H[] không bị ảnh hưởng.

## Lỗi hay gặp

| Triệu chứng | Nguyên nhân thường gặp | Cách xử lý |
|---|---|---|
| Không trả lời lệnh | Node đang ngủ, ký tự đầu bị mất | Gửi `AT` trước, hoặc bấm reset rồi gõ trong 60 s |
| `AT_PARAM_ERROR` khi nhập key | Sai độ dài hoặc có dấu cách, `0x` | Hex liền: DevAddr 8, EUI 16, key 32 ký tự |
| Log in `Sending failed` | Chưa join (OTAA) hoặc NWM ≠ 1 | `AT+NWM=1`, kiểm tra `AT+NJS=?` |
| TTN không thấy gói | Sai frequency plan / band, sai key | `AT+BAND=9`, so key với TTN |
| Node không bao giờ gửi | Vcap thấp: state 4/3 (MODE 2) hoặc 13 (MODE 1) | `ATC+STATUS=?`, nạp tụ; thử nhanh với `ATC+MODE=0` |
| Downlink không có tác dụng, SF tăng dần, uplink thiếu `f_port` | RX1 delay của node khác server | So `AT+RX1DL=?` với server; log có `[LW] DR2 cannot carry 16 B` là đã tụt DR |
