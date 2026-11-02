# AT Command Manual (ATC+) — RAK3172 Indoor Harvesting

Tài liệu tra cứu các lệnh `ATC+` của firmware, trình bày theo kiểu
[RUI3 AT Command Manual](https://docs.rakwireless.com/product-categories/software-apis-and-libraries/rui3/at-command-manual/).
Lệnh `AT+` gốc của RUI3 (key, band, DR…) xem tài liệu RAK; các lệnh hay dùng được tóm tắt ở
[Lệnh AT+ gốc hay dùng](#lệnh-at-gốc-hay-dùng).

Ví dụ output lấy từ rak3172-harves-2 ngày 2026-11-02 (firmware build `Nov 2 2026 16:17:46`).

## Tổng quan

- UART 115200 8N1, mỗi lệnh kết thúc bằng CR LF.
- `ATC+` là lệnh riêng của firmware, đăng ký qua custom AT của RUI3, dùng chung cổng với lệnh `AT+` gốc.
- Trong **60 s sau reset** node luôn thức. Mỗi lệnh `ATC+` gia hạn thêm 60 s.
- Khi node đang ngủ, UART vẫn đánh thức được nó, nhưng ký tự đầu tiên có thể bị mất: gửi `AT` trước rồi mới gửi lệnh.
- Luôn chờ trả lời `OK` hoặc mã lỗi rồi mới gửi lệnh kế tiếp.
- Lệnh ghi có hiệu lực ngay trong RAM. Muốn giữ qua reset thì gửi [`ATC+SAVE`](#atcsave).
  Riêng [`ATC+TIME`](#atctime) và [`ATC+HIST=0`](#atchist) tự lưu flash.
- Phần lớn tham số cũng đặt được từ xa bằng downlink, xem [Cấu hình qua downlink](#cấu-hình-qua-downlink).

## Định dạng lệnh

| Dạng | Ý nghĩa | Ví dụ |
|---|---|---|
| `ATC+XXX?` | Mô tả ngắn của lệnh | `ATC+MODE?` |
| `ATC+XXX=?` | Đọc giá trị | `ATC+MODE=?` |
| `ATC+XXX=<v1>,<v2>,…` | Ghi giá trị; dấu `:` cũng được nhận thay cho `,` | `ATC+THRV=2800,3000,3300` |
| `ATC+XXX` | Với lệnh hành động: chạy lệnh. Với tham số: đọc giá trị, giống `=?` | `ATC+SAVE` |

Output:

```
ATC+XXX=<value><CR><LF>
<Status><CR><LF>
```

Lệnh `ATC+XXX?` trả về một dòng `ATC+XXX,<quyền>: <mô tả>`, trong đó `<quyền>` thường là `RW`.

**Mã trả về:**

| Mã | Ý nghĩa |
|---|---|
| `OK` | Lệnh chạy đúng |
| `AT_ERROR` | Ghi flash thất bại (`ATC+SAVE`, `ATC+TIME`, `ATC+HIST=0`) |
| `AT_PARAM_ERROR` | Sai số lượng tham số, sai kiểu, ngoài phạm vi, hoặc làm cấu hình mất nhất quán. **Khi đó không giá trị nào bị đổi.** |

**Quy tắc giá trị:**

- Số nguyên: hệ thập phân, không dấu, không có `+`/`-`.
- Số thực: chỉ dạng thập phân không dấu (`12`, `0.05`, `.5`); không nhận số âm hay dạng `1e3`.
- Giá trị hex (chỉ dùng cho [`ATC+NEH`](#atcneh)): viết `0x48`. Số bắt đầu bằng `0` mà không có `x` sẽ bị hiểu là hệ 8.
- Firmware kiểm tra **toàn bộ** cấu hình sau mỗi lần ghi (ví dụ `THRV` phải tăng dần), nên một giá trị hợp lệ
  riêng lẻ vẫn có thể bị từ chối nếu mâu thuẫn với tham số khác.

## Mục lục

- [Lập lịch](#lập-lịch): [ATC+MODE](#atcmode) · [ATC+PERIOD](#atcperiod) · [ATC+THRV](#atcthrv) · [ATC+THRI](#atcthri) · [ATC+THRT](#atcthrt)
- [Mô hình năng lượng (MODE 2)](#mô-hình-năng-lượng-mode-2): [ATC+CAP](#atccap) · [ATC+VLIM](#atcvlim) · [ATC+TLIM](#atctlim) · [ATC+ALG](#atcalg) · [ATC+EIN](#atcein) · [ATC+LOAD](#atcload)
- [NEH7100](#neh7100): [ATC+NEH](#atcneh) · [ATC+NEHAUTO](#atcnehauto)
- [LoRaWAN](#lorawan): [ATC+FPORT](#atcfport)
- [Cảm biến](#cảm-biến): [ATC+LUXCAL](#atcluxcal) · [ATC+LUX](#atclux)
- [Gỡ lỗi](#gỡ-lỗi): [ATC+DEBUG](#atcdebug) · [ATC+LOGRATE](#atclograte)
- [Lưu và xem cấu hình](#lưu-và-xem-cấu-hình): [ATC+SAVE](#atcsave) · [ATC+DEFAULT](#atcdefault) · [ATC+CFG](#atccfg) · [ATC+STATUS](#atcstatus)
- [Thời gian và lịch sử](#thời-gian-và-lịch-sử): [ATC+TIME](#atctime) · [ATC+HIST](#atchist)
- [Cấu hình qua downlink](#cấu-hình-qua-downlink)
- [Lệnh AT+ gốc hay dùng](#lệnh-at-gốc-hay-dùng)
- [Phụ lục: state trong payload](#phụ-lục-state-trong-payload)

---

## Lập lịch

### ATC+MODE

**Mô tả:** Chế độ lập lịch

Chọn cách node quyết định có gửi hay không và ngủ bao lâu. Có hiệu lực từ chu kỳ kế tiếp.

| Lệnh | Tham số | Giá trị trả về | Mã trả về |
|---|---|---|---|
| `ATC+MODE?` | – | `ATC+MODE,RW: 0 fixed,1 threshold,2 ENO-AP` | `OK` |
| `ATC+MODE=?` | – | `ATC+MODE=<0-2>` | `OK` |
| `ATC+MODE=<mode>` | `0`: chu kỳ cố định ([`PERIOD`](#atcperiod))<br>`1`: ngưỡng điện áp × sáng/tối ([`THRV`](#atcthrv), [`THRI`](#atcthri), [`THRT`](#atcthrt))<br>`2`: ENO-AP ([Mô hình năng lượng](#mô-hình-năng-lượng-mode-2)) | – | `OK` / `AT_PARAM_ERROR` |

Mặc định: `2`.

**Ví dụ:**

```
ATC+MODE=?
ATC+MODE=1
OK

ATC+MODE=5
AT_PARAM_ERROR
```

[↑ Mục lục](#mục-lục)

### ATC+PERIOD

**Mô tả:** Chu kỳ gửi của MODE 0

| Lệnh | Tham số | Giá trị trả về | Mã trả về |
|---|---|---|---|
| `ATC+PERIOD?` | – | `ATC+PERIOD,RW: MODE 0 period s` | `OK` |
| `ATC+PERIOD=?` | – | `ATC+PERIOD=<giây>` | `OK` |
| `ATC+PERIOD=<s>` | 30–65535 giây | – | `OK` / `AT_PARAM_ERROR` |

Mặc định: `600`. Chỉ dùng ở MODE 0.

**Ví dụ:**

```
ATC+PERIOD=900
OK
```

[↑ Mục lục](#mục-lục)

### ATC+THRV

**Mô tả:** Ngưỡng điện áp của MODE 1 (mV)

Ba ngưỡng `crit,low,normal` chia Vcap thành 4 mức: từ `normal` trở lên là HIGH, dưới `normal` là NORMAL,
dưới `low` là LOW, dưới `crit` là CRITICAL (không gửi).

| Lệnh | Tham số | Giá trị trả về | Mã trả về |
|---|---|---|---|
| `ATC+THRV?` | – | `ATC+THRV,RW: MODE 1 V crit,low,normal mV` | `OK` |
| `ATC+THRV=?` | – | `ATC+THRV=<crit>,<low>,<normal>` | `OK` |
| `ATC+THRV=<crit>,<low>,<normal>` | 2000 ≤ crit < low < normal ≤ 4200 | – | `OK` / `AT_PARAM_ERROR` |

Mặc định: `2800,3000,3300`.

**Ví dụ:**

```
ATC+THRV=?
ATC+THRV=2800,3000,3300
OK

ATC+THRV=3000,2800,3300
AT_PARAM_ERROR
```

[↑ Mục lục](#mục-lục)

### ATC+THRI

**Mô tả:** Ngưỡng sáng/tối của MODE 1 (đơn vị **0.1 µA**)

Dòng sạc I_h ≥ THRI được tính là "sáng".

| Lệnh | Tham số | Giá trị trả về | Mã trả về |
|---|---|---|---|
| `ATC+THRI?` | – | `ATC+THRI,RW: MODE 1 light threshold 0.1uA` | `OK` |
| `ATC+THRI=?` | – | `ATC+THRI=<0.1 µA>` | `OK` |
| `ATC+THRI=<x10>` | 0–65535 (400 = 40 µA) | – | `OK` / `AT_PARAM_ERROR` |

Mặc định: `400`.

[↑ Mục lục](#mục-lục)

### ATC+THRT

**Mô tả:** Thời gian ngủ theo từng state của MODE 1 (giây)

| Lệnh | Tham số | Giá trị trả về | Mã trả về |
|---|---|---|---|
| `ATC+THRT?` | – | `ATC+THRT,RW: MODE 1 sleep s high,norm+light,norm+dark,low+light,low+dark,crit` | `OK` |
| `ATC+THRT=?` | – | `ATC+THRT=<6 giá trị>` | `OK` |
| `ATC+THRT=<high>,<normal sáng>,<normal tối>,<low sáng>,<low tối>,<crit>` | Mỗi giá trị 30–65535 giây | – | `OK` / `AT_PARAM_ERROR` |

Mặc định: `600,900,1200,1200,1800,3600`, tương ứng state 8 → 13 (xem [Phụ lục](#phụ-lục-state-trong-payload)).

**Ví dụ:**

```
ATC+THRT=600,900,1200,1200,1800,3600
OK
```

[↑ Mục lục](#mục-lục)

---

## Mô hình năng lượng (MODE 2)

Các tham số này dùng cho ENO-AP (MODE 2). Bộ ước lượng năng lượng chạy ở **mọi** MODE, nên `CAP`, `VLIM`, `EIN`,
`LOAD` cũng ảnh hưởng tới `P̂_in` và `E_store` trong payload ở MODE 0 và 1. Giải thích thuật toán xem
[MODES.md](MODES.md).

### ATC+CAP

**Mô tả:** Điện dung siêu tụ (mF)

Phải khớp với tụ thật trên board: tụ 1 F mà khai báo 10 F làm ước lượng năng lượng sai gần 10 lần.

| Lệnh | Tham số | Giá trị trả về | Mã trả về |
|---|---|---|---|
| `ATC+CAP?` | – | `ATC+CAP,RW: capacitance mF` | `OK` |
| `ATC+CAP=?` | – | `ATC+CAP=<mF>` | `OK` |
| `ATC+CAP=<mF>` | 1–1000000 | – | `OK` / `AT_PARAM_ERROR` |

Mặc định: `10000` (10 F).

[↑ Mục lục](#mục-lục)

### ATC+VLIM

**Mô tả:** Các ngưỡng điện áp của MODE 2 (mV)

| Tham số | Ý nghĩa |
|---|---|
| `V_min` | Mức coi như tụ cạn (E_store = 0) |
| `V_tx_min` | Dưới mức này không gửi (state 3), trừ heartbeat |
| `V_crit` | Dưới mức này không gửi, ngủ T_max (state 4) |
| `V_full` | Từ mức này trở lên coi là đầy, ngủ T_min (state 1) |

| Lệnh | Tham số | Giá trị trả về | Mã trả về |
|---|---|---|---|
| `ATC+VLIM?` | – | `ATC+VLIM,RW: V_min,V_tx_min,V_crit,V_full mV` | `OK` |
| `ATC+VLIM=?` | – | `ATC+VLIM=<V_min>,<V_tx_min>,<V_crit>,<V_full>` | `OK` |
| `ATC+VLIM=<V_min>,<V_tx_min>,<V_crit>,<V_full>` | 2000 ≤ V_min < V_crit ≤ V_tx_min < V_full ≤ 4200 | – | `OK` / `AT_PARAM_ERROR` |

Mặc định: `2600,2800,2700,3700`. Lưu ý thứ tự nhập là `V_tx_min` trước `V_crit`.

[↑ Mục lục](#mục-lục)

### ATC+TLIM

**Mô tả:** Giới hạn thời gian ngủ của MODE 2 (giây)

| Lệnh | Tham số | Giá trị trả về | Mã trả về |
|---|---|---|---|
| `ATC+TLIM?` | – | `ATC+TLIM,RW: T_min,T_max,T_heartbeat s` | `OK` |
| `ATC+TLIM=?` | – | `ATC+TLIM=<T_min>,<T_max>,<T_heartbeat>` | `OK` |
| `ATC+TLIM=<T_min>,<T_max>,<T_heartbeat>` | 30 ≤ T_min ≤ T_max ≤ 65535<br>T_min ≤ T_heartbeat ≤ 604800 | – | `OK` / `AT_PARAM_ERROR` |

Mặc định: `600,3600,10800`. Quá `T_heartbeat` không có uplink thì node ép gửi (state 2).

[↑ Mục lục](#mục-lục)

### ATC+ALG

**Mô tả:** Tham số thuật toán ENO-AP

| Tham số | Phạm vi | Ý nghĩa |
|---|---|---|
| `alpha` | 0 < α ≤ 1 | Hệ số làm mượt profile H[] |
| `N` | 1–96 và 86400 chia hết cho N (ví dụ 24, 48, 96) | Số slot trong ngày |
| `horizon` | 1 ≤ horizon ≤ N | Số slot dùng để dự báo P̂_in |
| `f_target` | 0–1 | Mức năng lượng muốn giữ, tính theo phần của E_usable |
| `K` | 0–10 | Hệ số kéo E_store về E_target |

| Lệnh | Tham số | Giá trị trả về | Mã trả về |
|---|---|---|---|
| `ATC+ALG?` | – | `ATC+ALG,RW: alpha,N,horizon,f_target,K` | `OK` |
| `ATC+ALG=?` | – | `ATC+ALG=<alpha>,<N>,<horizon>,<f_target>,<K>` (số thực in 4 chữ số thập phân) | `OK` |
| `ATC+ALG=<alpha>,<N>,<horizon>,<f_target>,<K>` | Xem bảng trên | – | `OK` / `AT_PARAM_ERROR` |

Mặc định: `0.5,48,24,0.7,1.0`. H[] lưu trong flash chỉ được nạp lại lúc khởi động nếu N khớp.

**Ví dụ:**

```
ATC+ALG=?
ATC+ALG=0.5000,48,24,0.6999,1.0000
OK
```

`0.6999` là cách in của số thực `0.7`, không phải lỗi.

[↑ Mục lục](#mục-lục)

### ATC+EIN

**Mô tả:** Tham số ước lượng công suất vào

| Tham số | Phạm vi | Ý nghĩa |
|---|---|---|
| `W` | 3–32 | Số mẫu của bộ đệm trend V(t) |
| `lambda` | 0–1 | Tốc độ học k_cal |
| `k_cal` | 0.5–2 | Giá trị k_cal ban đầu (P_in = k_cal · I_h · V) |

| Lệnh | Tham số | Giá trị trả về | Mã trả về |
|---|---|---|---|
| `ATC+EIN?` | – | `ATC+EIN,RW: W,lambda,k_cal` | `OK` |
| `ATC+EIN=?` | – | `ATC+EIN=<W>,<lambda>,<k_cal>` | `OK` |
| `ATC+EIN=<W>,<lambda>,<k_cal>` | Xem bảng trên | – | `OK` / `AT_PARAM_ERROR` |

Mặc định: `6,0.05,1.0`. k_cal đang chạy (đã học) xem trong [`ATC+STATUS`](#atcstatus) và [`ATC+HIST`](#atchist);
`ATC+HIST=0` đặt nó về giá trị ở đây.

[↑ Mục lục](#mục-lục)

### ATC+LOAD

**Mô tả:** Năng lượng tiêu thụ của node

| Tham số | Phạm vi | Ý nghĩa |
|---|---|---|
| `E_cycle` | 0 < E ≤ 10000000 µJ | Năng lượng một lần thức + gửi |
| `P_sleep` | 0–10000 µW | Công suất lúc ngủ |
| `P_leak` | 0–10000 µW | Rò rỉ của tụ |

| Lệnh | Tham số | Giá trị trả về | Mã trả về |
|---|---|---|---|
| `ATC+LOAD?` | – | `ATC+LOAD,RW: E_cycle uJ,P_sleep uW,P_leak uW` | `OK` |
| `ATC+LOAD=?` | – | `ATC+LOAD=<E_cycle>,<P_sleep>,<P_leak>` | `OK` |
| `ATC+LOAD=<E_cycle>,<P_sleep>,<P_leak>` | Xem bảng trên | – | `OK` / `AT_PARAM_ERROR` |

Mặc định: `175000,30,5`. 175 mJ đo ở 3.0 V; khoảng 71 % là 6.2 s chờ cửa sổ RX (RX1 delay 5 s).
Đổi `AT+RX1DL` thì phải đo lại E_cycle.

[↑ Mục lục](#mục-lục)

---

## NEH7100

### ATC+NEH

**Mô tả:** Cấu hình thanh ghi PMIC NEH7100

Firmware ghi các thanh ghi này lúc khởi động và kiểm tra lại ở mỗi chu kỳ đo.

| Lệnh | Tham số | Giá trị trả về | Mã trả về |
|---|---|---|---|
| `ATC+NEH?` | – | `ATC+NEH,RW: 0 (no I2C writes) or REG00,REG01,REG03\|auto,REG04,REG05` | `OK` |
| `ATC+NEH=?` | – | `ATC+NEH=0x48,0x67,auto,0x20,0x06`, hoặc `ATC+NEH=0` nếu đang tắt ghi | `OK` |
| `ATC+NEH=<R00>,<R01>,<R03\|auto>,<R04>,<R05>` | 5 byte hex, `auto` cho REG03 (chọn theo [`NEHAUTO`](#atcnehauto)) | – | `OK` / `AT_PARAM_ERROR` |
| `ATC+NEH=0` | – | Không ghi I2C nữa, chỉ đọc dòng sạc | `OK` |

Mặc định: `0x48,0x67,auto,0x20,0x06`. REG00 = 0x48 đặt OVP 3.8 V.

**Ví dụ:**

```
ATC+NEH=?
ATC+NEH=0x48,0x67,auto,0x20,0x06
OK
```

[↑ Mục lục](#mục-lục)

### ATC+NEHAUTO

**Mô tả:** Tự chọn REG03 theo dòng sạc

Chỉ có tác dụng khi REG03 trong [`ATC+NEH`](#atcneh) là `auto`.

| Lệnh | Tham số | Giá trị trả về | Mã trả về |
|---|---|---|---|
| `ATC+NEHAUTO?` | – | `ATC+NEHAUTO,RW: en,thr1,thr2,thr3 0.1uA` | `OK` |
| `ATC+NEHAUTO=?` | – | `ATC+NEHAUTO=<en>,<thr1>,<thr2>,<thr3>` | `OK` |
| `ATC+NEHAUTO=<en>,<thr1>,<thr2>,<thr3>` | `en` 0/1; thr1 < thr2 < thr3, đơn vị 0.1 µA | – | `OK` / `AT_PARAM_ERROR` |

Mặc định: `1,200,1000,2500` (20 / 100 / 250 µA: ranh giới tối / yếu / vừa / mạnh).

[↑ Mục lục](#mục-lục)

---

## LoRaWAN

### ATC+FPORT

**Mô tả:** Port uplink dữ liệu và port downlink cấu hình

| Lệnh | Tham số | Giá trị trả về | Mã trả về |
|---|---|---|---|
| `ATC+FPORT?` | – | `ATC+FPORT,RW: uplink,downlink port` | `OK` |
| `ATC+FPORT=?` | – | `ATC+FPORT=<up>,<dl>` | `OK` |
| `ATC+FPORT=<up>,<dl>` | Mỗi port 1–223 | – | `OK` / `AT_PARAM_ERROR` |

Mặc định: `2,10`. Payload v2 đi trên `up`; downlink cấu hình và câu trả lời `OK`/`ERR` đi trên `dl`.
Đổi port thì phải đổi theo decoder trên server và nơi gửi downlink.

[↑ Mục lục](#mục-lục)

---

## Cảm biến

### ATC+LUXCAL

**Mô tả:** Hệ số hiệu chuẩn lux

`lux = k × lux theo datasheet LTR303`, bù cho cửa sổ hộp và vị trí đặt.

| Lệnh | Tham số | Giá trị trả về | Mã trả về |
|---|---|---|---|
| `ATC+LUXCAL?` | – | `ATC+LUXCAL,RW: lux = k * LTR303 datasheet lux` | `OK` |
| `ATC+LUXCAL=?` | – | `ATC+LUXCAL=<k>` | `OK` |
| `ATC+LUXCAL=<k>` | 0 < k ≤ 100 | – | `OK` / `AT_PARAM_ERROR` |

Mặc định: `1.0`. Cách tìm k: đo vài mức sáng bằng [`ATC+LUX`](#atclux) cạnh một lux kế rồi chạy
`tools/calib/fit_lux.py` (xem README).

[↑ Mục lục](#mục-lục)

### ATC+LUX

**Mô tả:** Đo lux một lần

| Lệnh | Tham số | Giá trị trả về | Mã trả về |
|---|---|---|---|
| `ATC+LUX?` | – | `ATC+LUX,RW: =? one LTR303 reading (ds = uncalibrated lux)` | `OK` |
| `ATC+LUX=?` | – | `Lux: <k·ds> (ds <ds>, ch0 <n>, ch1 <n>[, INVALID])`, hoặc `Lux: no sample` | `OK` |

`ds` là lux theo datasheet, chưa nhân k. `INVALID` nghĩa là kênh đo bão hoà; giảm ánh sáng rồi đo lại.

**Ví dụ:**

```
ATC+LUX=?
Lux: 344.5 (ds 344.5, ch0 612, ch1 264)
OK
```

[↑ Mục lục](#mục-lục)

---

## Gỡ lỗi

### ATC+DEBUG

**Mô tả:** Ép ngủ 30 s

| Lệnh | Tham số | Giá trị trả về | Mã trả về |
|---|---|---|---|
| `ATC+DEBUG?` | – | `ATC+DEBUG,RW: 1: force 30 s sleep` | `OK` |
| `ATC+DEBUG=?` | – | `ATC+DEBUG=<0\|1>` | `OK` |
| `ATC+DEBUG=<0\|1>` | `1`: mọi chu kỳ ngủ 30 s, bỏ qua bộ lập lịch | – | `OK` / `AT_PARAM_ERROR` |

Mặc định: `0`. Chỉ dùng khi thử nghiệm: gửi 30 s/lần sẽ rút tụ rất nhanh.

[↑ Mục lục](#mục-lục)

### ATC+LOGRATE

**Mô tả:** In một dòng `LOG` sau mỗi n chu kỳ

| Lệnh | Tham số | Giá trị trả về | Mã trả về |
|---|---|---|---|
| `ATC+LOGRATE?` | – | `ATC+LOGRATE,RW: LOG line every n cycles, 0 off` | `OK` |
| `ATC+LOGRATE=?` | – | `ATC+LOGRATE=<n>` | `OK` |
| `ATC+LOGRATE=<n>` | 0–65535, `0` tắt | – | `OK` / `AT_PARAM_ERROR` |

Mặc định: `0`. Định dạng dòng in ra:

```
LOG,<uptime_s>,<mode>,<state>,<send>,<V_mV>,<Ih_x10>,<lux>,<T_next_s>
```

[↑ Mục lục](#mục-lục)

---

## Lưu và xem cấu hình

### ATC+SAVE

**Mô tả:** Lưu cấu hình `ATC+` vào flash

| Lệnh | Tham số | Giá trị trả về | Mã trả về |
|---|---|---|---|
| `ATC+SAVE?` | – | `ATC+SAVE,RW: save config to flash` | `OK` |
| `ATC+SAVE` | – | – | `OK` / `AT_ERROR` (ghi flash lỗi) |

Cấu hình được lưu kèm CRC-16 và số version. Lúc khởi động, nếu CRC hoặc version không khớp thì node nạp mặc định.
Key và thông số LoRaWAN do RUI3 tự lưu, không cần lệnh này.

[↑ Mục lục](#mục-lục)

### ATC+DEFAULT

**Mô tả:** Nạp cấu hình mặc định vào RAM

| Lệnh | Tham số | Giá trị trả về | Mã trả về |
|---|---|---|---|
| `ATC+DEFAULT?` | – | `ATC+DEFAULT,RW: load defaults (ATC+SAVE to keep)` | `OK` |
| `ATC+DEFAULT` | – | – | `OK` |

Chưa lưu flash: gửi thêm `ATC+SAVE` nếu muốn giữ. Không đụng tới thông số LoRaWAN và H[].

[↑ Mục lục](#mục-lục)

### ATC+CFG

**Mô tả:** In toàn bộ tham số `ATC+`

| Lệnh | Tham số | Giá trị trả về | Mã trả về |
|---|---|---|---|
| `ATC+CFG?` | – | `ATC+CFG,RW: print all config` | `OK` |
| `ATC+CFG` hoặc `ATC+CFG=?` | – | 18 dòng `ATC+XXX=<value>` | `OK` |

Nên chạy lệnh này để sao lưu cấu hình trước khi nạp firmware hoặc chạy `ATC+DEFAULT`.

**Ví dụ:**

```
ATC+CFG=?
ATC+MODE=1
ATC+PERIOD=600
ATC+THRV=2800,3000,3300
ATC+THRI=400
ATC+THRT=600,900,1200,1200,1800,3600
ATC+CAP=10000
ATC+VLIM=2600,2800,2700,3700
ATC+TLIM=600,3600,10800
ATC+ALG=0.5000,48,24,0.6999,1.0000
ATC+EIN=6,0.0500,1.0000
ATC+LOAD=175000.0000,30.0000,5.0000
ATC+NEH=0x48,0x67,auto,0x20,0x06
ATC+NEHAUTO=1,200,1000,2500
ATC+FPORT=2,10
ATC+DEBUG=0
ATC+LOGRATE=0
ATC+LUXCAL=1.0000
OK
```

[↑ Mục lục](#mục-lục)

### ATC+STATUS

**Mô tả:** Trạng thái đang chạy

| Lệnh | Tham số | Giá trị trả về | Mã trả về |
|---|---|---|---|
| `ATC+STATUS?` | – | `ATC+STATUS,RW: print runtime status` | `OK` |
| `ATC+STATUS` hoặc `ATC+STATUS=?` | – | 4 dòng trạng thái (bên dưới) | `OK` |

| Trường | Ý nghĩa |
|---|---|
| `uptime_s` | Thời gian từ lúc khởi động |
| `mode`, `state`, `send`, `T_next` | Quyết định gần nhất của bộ lập lịch (state xem [Phụ lục](#phụ-lục-state-trong-payload)) |
| `Vcap_mV`, `Ih_x10`, `neh_ok`, `lux`, `temp_x100`, `RH` | Số đo gần nhất (dòng sạc tính bằng 0.1 µA, nhiệt độ × 100) |
| `NJM`, `joined`, `join_backoff_s` | Chế độ mạng, đã join chưa (ABP luôn là 1), thời gian chờ join lại |
| `cfg_window_s` | Số giây còn lại của cửa sổ cấu hình |
| `P_in`, `P_trend(valid)`, `P_hat`, `k_cal` | Công suất vào đo được, theo trend, dự báo (µW) và k_cal đang dùng |
| `E`, `E_target`, `clipped` | Năng lượng trong tụ và mục tiêu (% E_usable), cờ mẫu bị kẹp |

Ngay sau reset các số đo còn bằng 0 cho tới chu kỳ đầu tiên.

**Ví dụ:**

```
ATC+STATUS=?
uptime_s=156 mode=1 state=12 send=1 T_next=1800
Vcap_mV=2847 Ih_x10=30 neh_ok=1 lux=339 temp_x100=2746 RH=54
NJM=ABP joined=1 join_backoff_s=30 cfg_window_s=59
P_in=8.3 P_trend=0.0(valid=0) P_hat=37.4 uW k_cal=0.971 E=19% E_target=70% clipped=0
OK
```

[↑ Mục lục](#mục-lục)

---

## Thời gian và lịch sử

### ATC+TIME

**Mô tả:** Giờ trong ngày, dùng để xếp slot H[]

Board không có RTC. Sau mỗi lần reset, giờ chạy tiếp từ lần lưu H[] cuối nên có thể lệch nhiều giờ:
hãy đặt lại bằng lệnh này. Khi đặt, H[] đã học được xoay theo và lưu luôn vào flash. Chỉ dùng được qua UART.

| Lệnh | Tham số | Giá trị trả về | Mã trả về |
|---|---|---|---|
| `ATC+TIME?` | – | `ATC+TIME,RW: =hh:mm set time of day for H[] slots, =? read` | `OK` |
| `ATC+TIME=?` | – | `ATC+TIME=<hh>:<mm>` | `OK` |
| `ATC+TIME=<hh>:<mm>` | hh 0–23, mm 0–59, tối đa 2 chữ số mỗi phần | – | `OK` / `AT_PARAM_ERROR` / `AT_ERROR` (ghi flash lỗi) |

**Ví dụ:**

```
ATC+TIME=?
ATC+TIME=19:37
OK

ATC+TIME=15:36
OK

ATC+TIME=25:00
AT_PARAM_ERROR
```

[↑ Mục lục](#mục-lục)

### ATC+HIST

**Mô tả:** Profile công suất theo slot H[] và k_cal

| Lệnh | Tham số | Giá trị trả về | Mã trả về |
|---|---|---|---|
| `ATC+HIST?` | – | `ATC+HIST,RW: =? print H[] uW, =0 clear H[] and k_cal` | `OK` |
| `ATC+HIST=?` | – | Dòng đầu `ATC+HIST=N:<N>,slot:<k>,phase_s:<s>,k_cal:<k>`, sau đó N giá trị µW, 12 giá trị mỗi dòng (`-` = chưa có dữ liệu) | `OK` |
| `ATC+HIST=0` | – | Xoá H[], đặt k_cal về giá trị trong [`ATC+EIN`](#atcein), lưu flash | `OK` / `AT_ERROR` |

H[] tự lưu flash mỗi 6 h. Cần khoảng 1 ngày để có đủ profile. Chỉ dùng được qua UART.
Xoá H[] khi chuyển node sang chỗ có ánh sáng khác.

**Ví dụ:**

```
ATC+HIST=?
ATC+HIST=N:48,slot:39,phase_s:70658,k_cal:0.971
50.1,238.7,86.7,12.8,5.9,61.1,52.1,11.3,6.5,6.3,6.2,6.2
5.3,5.4,6.4,5.2,5.2,5.2,5.2,5.1,5.1,5.1,5.1,5.0
5.0,60.6,56.3,7.5,3.3,3.6,3.9,28.3,47.2,361.9,647.5,404.4
112.2,133.3,7.5,7.5,7.5,7.5,7.4,7.4,7.3,7.3,165.3,117.9
OK
```

[↑ Mục lục](#mục-lục)

---

## Cấu hình qua downlink

Gửi downlink trên port `dl` của [`ATC+FPORT`](#atcfport) (mặc định **10**). Payload là chuỗi ASCII, các mục cách
nhau bằng `;`, có thể kèm tiền tố `ATC+`:

```
<TÊN>=<giá trị>;<TÊN>=<giá trị>;SAVE
```

| Mục | Tác dụng |
|---|---|
| Mọi tham số ở trên (`MODE`, `PERIOD`, `THRV`, …, `LUXCAL`) | Giống lệnh `ATC+` tương ứng; chỉ giữ qua reset nếu có `SAVE` |
| `SAVE`, `DEFAULT` | Giống [`ATC+SAVE`](#atcsave), [`ATC+DEFAULT`](#atcdefault) |
| `ADR=0\|1`, `DR=3..5`, `TXP=0..7` | Thông số radio của RUI3, được lưu ngay, không cần `SAVE`. `DR` dưới 3 bị từ chối vì DR2 chỉ chở 11 byte, còn payload là 16 byte |
| `TIME`, `HIST`, `LUX` | Không dùng được qua downlink |
| `RX1DL` | **Cố ý không nhận**: RX1 lệch với server thì node không nghe được downlink nào nữa |

Sau khi áp dụng, node gửi một uplink trả lời trên chính port `dl`: `OK` (hex `4F4B`), hoặc `ERR <mục>` cho mục lỗi
đầu tiên (ví dụ `ERR DR` = `455252204452`). Decoder v2 từ chối gói này nên Node-RED không ghi nó vào InfluxDB.

Node là Class A nên downlink chỉ đến sau uplink kế tiếp. Nếu server còn lệnh MAC phải gửi trước, lệnh vẫn được
áp dụng ngay khi nhận, nhưng câu trả lời đi sau gói data của chu kỳ sau. Ở state 4 hay 13 node không gửi nên cũng
không nhận được.

| Ví dụ | Hex | Base64 |
|---|---|---|
| `MODE=2;SAVE` | `4D4F44453D323B53415645` | `TU9ERT0yO1NBVkU=` |
| `MODE=1;PERIOD=900;SAVE` | `4D4F44453D313B504552494F443D3930303B53415645` | `TU9ERT0xO1BFUklPRD05MDA7U0FWRQ==` |
| `ADR=0;DR=5` | `4144523D303B44523D35` | `QURSPTA7RFI9NQ==` |
| `LOGRATE=0` | `4C4F47524154453D30` | `TE9HUkFURT0w` |

Giữ downlink ngắn: server gửi ở RX1 cùng DR với uplink, và DR thấp chở rất ít byte (DR2 chỉ 11 byte khi bật
dwell time).

Log UART khi node nhận downlink:

```
+EVT:RX_1:-76:14:UNICAST:10:4c4f47524154453d30
Something received on port 10: 4c4f47524154453d30
[SM SUCCESS] TX done, preparing to sleep
[DL] config: LOGRATE=0
[DL] LOGRATE -> OK
[DL] ack: OK
```

[↑ Mục lục](#mục-lục)

---

## Lệnh AT+ gốc hay dùng

Chi tiết đầy đủ trong [RUI3 AT Command Manual](https://docs.rakwireless.com/product-categories/software-apis-and-libraries/rui3/at-command-manual/).
Các giá trị này do RUI3 tự lưu flash và giữ nguyên khi nạp lại firmware.

| Lệnh | Giá trị dùng cho node harvest | Ghi chú |
|---|---|---|
| `AT+VER=?` | `RUI_4.2.4_RAK3172-E` | Phiên bản RUI3 |
| `AT+NWM=1` | LoRaWAN | |
| `AT+NJM=0` | ABP | `1` = OTAA |
| `AT+BAND=9` | AS923-2 | |
| `AT+DEVADDR`, `AT+NWKSKEY`, `AT+APPSKEY` | Theo server | Không đưa key vào git |
| `AT+CLASS=A` | Class A | |
| `AT+ADR=1`, `AT+DR=5`, `AT+TXP=0` | | Firmware tự nâng DR dưới 3 lên 3 trước mỗi lần gửi |
| `AT+CFM=0` | Unconfirmed | |
| `AT+RX1DL=5` | **Phải bằng RX1 delay của server** | Profile `Harvest_v2` trên ChirpStack: 5 s. Lệch là mất downlink, ADR tụt DR |
| `ATZ` | | Reset; log khởi động in `FW build <ngày giờ>` |
| `AT+BOOT` | | Vào bootloader để nạp firmware (`arduino-cli upload` tự gửi) |

[↑ Mục lục](#mục-lục)

---

## Phụ lục: state trong payload

| MODE | State | Tên | Gửi | Ngủ |
|---|---:|---|---|---|
| 0 | 15 | Chu kỳ cố định | có | `PERIOD` |
| 1 | 8 | HIGH (≥ THRV normal) | có | THRT[0] |
| 1 | 9 | NORMAL sáng | có | THRT[1] |
| 1 | 10 | NORMAL tối | có | THRT[2] |
| 1 | 11 | LOW sáng | có | THRT[3] |
| 1 | 12 | LOW tối | có | THRT[4] |
| 1 | 13 | CRITICAL (< THRV crit) | **không** | THRT[5] |
| 2 | 0 | Bình thường | có | T theo ENO-AP, trong [T_min, T_max] |
| 2 | 1 | V ≥ V_full | có | T_min |
| 2 | 2 | Quá T_heartbeat | **ép gửi** | T |
| 2 | 3 | V < V_tx_min | không | T |
| 2 | 4 | V < V_crit | không | T_max |

Firmware cũ (harves-3) dùng bảng state khác: 0 HIGH, 10/11 NORMAL tối/sáng, 20/21 LOW tối/sáng, 30 CRITICAL.

[↑ Mục lục](#mục-lục)
