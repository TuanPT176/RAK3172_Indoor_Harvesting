# Ba chế độ lập lịch và lệnh ATC+

Chọn chế độ bằng `ATC+MODE=0|1|2`; giá trị có hiệu lực từ chu kỳ kế tiếp, `ATC+SAVE` để giữ qua reset.
Bộ ước lượng năng lượng (P_in, k_cal, H[]) chạy ở **cả ba** chế độ, nên trường P̂_in trong payload và bảng
H[] luôn so sánh được. Phạm vi hợp lệ của từng giá trị xem [README](../README.md).

| | MODE 0 | MODE 1 | MODE 2 |
|---|---|---|---|
| Ý tưởng | Chu kỳ cố định | Ngưỡng V × sáng/tối (baseline cũ) | ENO-AP: chi tiêu theo năng lượng dự báo |
| Lệnh chính | `PERIOD` | `THRV`, `THRI`, `THRT` | `VLIM`, `TLIM`, `ALG`, `EIN`, `LOAD`, `CAP`, `TIME` |
| State trong payload | 15 | 8–13 | 0–4 |
| Có ngừng gửi khi tụ yếu? | Không | Có (state 13) | Có (state 3, 4), nhưng heartbeat vẫn gửi |

## Lệnh dùng chung

| Lệnh | Mặc định | Khi nào đổi |
|---|---|---|
| `ATC+FPORT=up,dl` | `2,10` | Đổi port uplink hoặc port downlink cấu hình |
| `ATC+NEH=...` | `0x48,0x67,auto,0x20,0x06` | Đổi cấu hình NEH7100; `ATC+NEH=0` để không ghi I2C |
| `ATC+NEHAUTO=en,t1,t2,t3` | `1,200,1000,2500` | Ngưỡng (0.1 µA) đổi tần số REG03 khi REG03 = `auto` |
| `ATC+DEBUG=1` | `0` | Ép ngủ 30 s để thử nhanh (mọi MODE) |
| `ATC+LOGRATE=n` | `0` | In `LOG,uptime_s,mode,state,send,V_mV,Ih_x10,lux,T_next_s` mỗi n chu kỳ |
| `ATC+STATUS=?`, `ATC+CFG=?` | – | Xem trạng thái và toàn bộ cấu hình |

## MODE 0: chu kỳ cố định

Mỗi chu kỳ đều gửi rồi ngủ đúng `PERIOD` giây, không quan tâm tụ đầy hay cạn. Dùng làm baseline "ngây thơ"
hoặc để thử nhanh đường TX.

```
ATC+MODE=0
ATC+PERIOD=600
ATC+SAVE
```

- **Thử TX nhanh:** `ATC+PERIOD=60` (tối thiểu 30). Nhớ trả lại giá trị cũ sau khi thử.
- **Cảnh báo:** MODE 0 vẫn gửi khi tụ dưới V_crit. Trong simulator (trace văn phòng 3 tuần), MODE 0 600 s làm
  node tắt 39 % thời gian.

## MODE 1: ngưỡng (baseline cũ)

So Vcap với `THRV` và I_h với `THRI` (đơn vị **0.1 µA**, 400 = 40 µA; ≥ ngưỡng là "sáng"), rồi chọn thời gian
ngủ trong `THRT`.

```
ATC+MODE=1
ATC+THRV=2800,3000,3300
ATC+THRI=400
ATC+THRT=600,900,1200,1200,1800,3600
ATC+SAVE
```

| State | Tên | Vcap | I_h | Gửi | Ngủ |
|---:|---|---|---|---|---|
| 8 | HIGH | ≥ THRV[2] | bất kỳ | có | THRT[0] |
| 9 | NORMAL sáng | < THRV[2] | ≥ THRI | có | THRT[1] |
| 10 | NORMAL tối | < THRV[2] | < THRI | có | THRT[2] |
| 11 | LOW sáng | < THRV[1] | ≥ THRI | có | THRT[3] |
| 12 | LOW tối | < THRV[1] | < THRI | có | THRT[4] |
| 13 | CRITICAL | < THRV[0] | bất kỳ | **không** | THRT[5] |

- `THRV` phải tăng dần; mỗi giá trị `THRT` nằm trong 30–65535 s.
- MODE 1 không có heartbeat: khi ở state 13 lâu, node có thể im lặng nhiều giờ (simulator ghi nhận khoảng trống 30.5 h).

## MODE 2: ENO-AP

Mỗi chu kỳ, node ước lượng năng lượng sẽ thu được trong `horizon` slot tới (P̂_in), cộng thêm phần hiệu chỉnh
theo độ lệch giữa năng lượng trong tụ và mục tiêu, rồi chọn T sao cho tiêu thụ khớp với mức đó:
`P_alloc = P̂_in + K·(E_store − E_target)/(horizon·slot_s)`, `T = E_cycle/(P_alloc − P_sleep)`.

```
ATC+MODE=2
ATC+CAP=10000
ATC+VLIM=2600,2800,2700,3700
ATC+TLIM=600,3600,10800
ATC+ALG=0.5,48,24,0.7,1.0
ATC+EIN=6,0.05,1.0
ATC+LOAD=175000,30,5
ATC+TIME=hh:mm
ATC+SAVE
```

| Lệnh | Giá trị | Ảnh hưởng khi tăng |
|---|---|---|
| `CAP` | điện dung tụ, mF | E_store/E_usable lớn hơn; phải khớp tụ thật |
| `VLIM` | V_min, V_tx_min, V_crit, V_full (mV) | V_min < V_crit ≤ V_tx_min < V_full; V_full nên thấp hơn mức NEH ngừng nạp |
| `TLIM` | T_min, T_max, T_heartbeat (s) | T_min là chu kỳ nhanh nhất (khi tụ đầy); heartbeat là khoảng trống tối đa |
| `ALG` α | 0–1 | H[] học nhanh hơn, nhưng nhiễu hơn |
| `ALG` N | số slot/ngày (≤ 96, chia hết 86400) | Profile mịn hơn; **đổi N sẽ xoá H[]** |
| `ALG` horizon | số slot nhìn trước | Phản ứng chậm và êm hơn |
| `ALG` f_target | 0–1 | Giữ tụ đầy hơn, gửi ít hơn |
| `ALG` K | 0–10 | Kéo E_store về mục tiêu mạnh hơn |
| `EIN` W, λ, k_cal | cửa sổ trend, tốc độ hiệu chỉnh, k_cal ban đầu | **Đổi W sẽ xoá bộ đệm trend** |
| `LOAD` | E_cycle µJ, P_sleep µW, P_leak µW | Phải khớp số đo thật của node |

Luật an toàn, xét theo thứ tự trên xuống:

| State | Điều kiện | Gửi | Ngủ |
|---:|---|---|---|
| 4 | V < V_crit | không | T_max |
| 2 | Không có uplink nào trong T_heartbeat | **ép gửi** | T |
| 3 | V < V_tx_min | không | T |
| 1 | V ≥ V_full | có | T_min |
| 0 | còn lại | có | T trong [T_min, T_max], làm tròn 60 s, không đổi quá ×2 / ÷2 so với lần trước |

Theo dõi MODE 2:

- `ATC+STATUS=?`: `P_in`, `P_trend(valid)`, `P_hat`, `k_cal`, `E%`, `E_target%`.
- `ATC+HIST=?`: H[] theo µW (`-` = chưa có dữ liệu). Cần khoảng 1 ngày để có đủ profile.
- `ATC+TIME=hh:mm`: đặt sau mỗi lần reset, vì board không có RTC và H[] chạy theo giờ trong ngày.
- `ATC+HIST=0`: xoá H[] và k_cal, ví dụ khi chuyển node sang chỗ có ánh sáng khác.

## Cấu hình từ xa (downlink)

Gửi downlink trên FPort `10` (`ATC+FPORT`), payload ASCII, các mục cách nhau bằng `;`, ví dụ `MODE=2;SAVE`
= hex `4D4F44453D323B53415645`.

- Nhận mọi tham số `ATC+` trong bảng trên và các lệnh `SAVE`, `DEFAULT`. `TIME`, `HIST`, `LUX` chỉ dùng được qua UART.
- Thông số radio: `ADR=0|1`, `DR=3..5`, `TXP=0..7`, ví dụ `ADR=0;DR=5`. RUI3 lưu chúng ngay, không cần `SAVE`.
  `DR` dưới 3 bị từ chối vì DR2 chỉ chở 11 byte, còn payload là 16 byte. `RX1DL` cố ý không nhận qua downlink:
  đổi RX1 từ xa làm node lệch với server và không nghe được downlink nào nữa.
- Tham số `ATC+` chỉ được giữ qua reset nếu có `SAVE` (trong cùng downlink hoặc một downlink sau).
- Ngay sau khi áp dụng, node gửi một uplink trả lời trên FPort `10`: `OK` (hex `4F4B`), hoặc `ERR <mục>` cho mục
  lỗi đầu tiên. Decoder v2 báo lỗi cho gói này nên Node-RED bỏ qua, InfluxDB không bị ghi sai; đọc nội dung
  dạng ASCII trên TTN hoặc ChirpStack.
- Node là Class A: downlink chỉ đến sau uplink kế tiếp và được áp dụng ngay khi nhận. Nếu server còn lệnh MAC
  phải gửi trước (ví dụ phiên mới trên ChirpStack), RUI3 tự gửi thêm vài uplink rỗng để lấy hết; downlink đến theo
  đường này vẫn được áp dụng ngay, nhưng câu trả lời đi sau gói data của chu kỳ sau. Khi ở state 4 hay 13, node
  không gửi nên cũng không nhận.
- Giữ downlink ngắn: server gửi ở RX1 cùng DR với uplink, và DR thấp chở rất ít byte (DR2 chỉ 11 byte khi bật
  dwell time).
