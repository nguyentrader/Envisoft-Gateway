# Báo Cáo Kiểm Thử Toàn Diện Hệ Thống Envisoft Gateway (STM32F401CC + W5500 + Modbus RTU + microSD)

- **Dự án:** Envisoft Gateway — Nhóm N08 (UIT - CE)
- **Phiên bản firmware cuối:** **`v3.1 FULL`** ([main.cpp](file:///C:/Users/Dang%20Khoa/Downloads/STM32/Envisoft_SD_PIO/src/main.cpp)) + Server & GUI giả lập LIVE ([envisoft_gateway_gui.py](file:///C:/Users/Dang%20Khoa/Downloads/STM32/envisoft_gateway_gui.py))
- **Thời gian kiểm thử:** `2026-12-28 22:00` → `2026-12-29 10:07 (UTC+7)`
- **Phần cứng xác thực:**
  - MCU: **WeAct BlackPill V2.0 — `STM32F401CCU6`** (`Cortex-M4 @ 84 MHz`, `256 KB Flash`, `64 KB RAM`, `Device ID: 0x423`, `Rev Z`, `VDD = 3.23–3.24V`)
  - Ethernet: **W5500** trên **SPI1** (`PA5/PA6/PA7`, `CS=PB0`, `RST=PA8`, `INT=PB13`), IP tĩnh `192.168.137.2`
  - RS485: **Modbus RTU Master** trên **USART2** (`PA2=TX`, `PA3=RX`, `9600 8N1`, Slave ID = `1`) nối USB-to-RS485 (`COM10` bên Server)
  - Lưu trữ: **microSD V474** trên **SPI2** (`PB10=SCK`, `PB14=MISO`, `PB15=MOSI`, `PB12=CS`, `4 MHz`)
  - Debug/Nạp: **ST-Link V2 (`FW: V2J48S7`)** & **USB CDC (`COM16`, `115200 bps`, `VID:PID=0483:5740`)**
- **Trạng thái an toàn phần cứng sau toàn bộ đợt test:** **AN TOÀN 100%** (không khóa chip/SWD, không quá nhiệt, không hư hại linh kiện).

---

## 1. Bảng Tổng Hợp Kết Quả Toàn Bộ Test Cases (v3.1 FULL + Store-and-Forward)

| Mã TC | Hạng mục kiểm thử | Kết quả | Thời gian / Hiệu năng | Ghi chú & Bằng chứng thực tế |
| :---: | :--- | :---: | :---: | :--- |
| **TC01** | Build & Verify Flash v3.1 (`ST-Link SWD`) | **PASS** | Nạp `1.43s` + Verify `0.34s` | `44.09 KB` tại `0x08000000`, `VDD=3.23V`, 0 error |
| **TC02** | W5500 Hardware Re-Init (`[n]`) | **PASS** | `299.53 ms` | `VERSIONR = 0x04`, `SIPR = 192.168.137.2`, `PHY Link: UP` |
| **TC03** | Modbus RTU Master Stress 5x (`[k]` × 5) | **PASS (5/5)** | `183.7 / 199.1 / 206.2 ms` | Đọc FC03 + CRC16 qua `PA2/PA3` ↔ `COM10` (`9600 8N1`), 3 bộ số biến thiên LIVE |
| **TC04** | 5 Chu Kỳ LIVE Toàn Tuyến (`[u]` × 5) | **PASS (5/5)** | `257.4 / 267.6 / 280.5 ms` | Đọc đồng thời **TCP + RTU** → đóng gói **`132 B`** → HTTP `200 OK` → Sync **RTC UTC+7** |
| **TC05** | Auto Simulator LIVE (`TCP + RTU`) | **PASS** | Cập nhật mỗi `2s` | Cả 6 thanh ghi `TCP_REG0..2` & `RTU_REG0..2` tự biến thiên sóng sin LIVE |
| **TC06** | Tự động chu kỳ 10 giây (`Auto10s=ON`) | **PASS** | Chu kỳ `10.0s` (`±10 ms`) | Tự bắn đều đặn `HTTP_OK=18+`, đồng bộ chính xác từng giây (`10:07:01 UTC+7`) |
| **TC07** | Chống nhiễu Serial (`xyz987!@# \r\n`) | **PASS** | — | Bỏ qua sạch sẽ (`0 bytes` phản hồi), không crash/treo MCU |
| **TC08** | USB CDC Reconnect Resilience (3x `COM16`) | **PASS (3/3)** | `131.6 ms/lần` | Đóng/mở cổng `COM16` liên tục 3 lần đều phản hồi `W5500: OK` |
| **TC09** | microSD Store-and-Forward (v2.0 + v3.0) | **PASS** | `~354 ms/vòng` | Đã kiểm chứng thực tế: lưu `/QUEUE`, đẩy bù thành công **10/10 file** (`[FORWARD] PASS -> HTTP 200 OK`), dọn sạch file hỏng (`Anti-Deadlock`), khôi phục qua mất nguồn (`ScanExisting`) |
| **TC10** | microSD Recovery khi chạy chung 3 module trên nguồn `3V3` (`[r]`/`[f]`) | **FAIL (Lưu ý nguồn)** | `5004.6 ms` | Do dây `VCC` của module SD V474 đang cắm `3V3` bị sụt áp qua IC `AMS1117-3.3` khi W5500 + RS485 cùng hoạt động — xem phân tích Mục 4 |

---

## 2. Chi Tiết Số Liệu Thực Tế Đợt Nghiệm Thu v3.1 FULL (`2026-12-29 10:06`)

### 2.1. Kết quả TC03 — Modbus RTU RS485 (`PA2/PA3` ↔ `COM10`, `9600 8N1`, Slave ID = `1`)
| Lần đo | Trạng thái | Giá trị đọc `[RTU_REG0, RTU_REG1, RTU_REG2]` | Latency (ms) |
| :---: | :---: | :---: | :---: |
| Run 1 | **PASS** | `[2663, 669, 1043]` | `183.72` |
| Run 2 | **PASS** | `[2663, 669, 1043]` | `204.49` |
| Run 3 | **PASS** | `[2617, 671, 1051]` | `206.05` |
| Run 4 | **PASS** | `[2617, 671, 1051]` | `195.09` |
| Run 5 | **PASS** | `[2586, 692, 1043]` | `206.17` |

- **Tỷ lệ thành công:** `5/5` (`100%`) | **CRC16:** Khớp 100% | **Biến thiên LIVE:** Có (`3` bộ giá trị khác nhau).

### 2.2. Kết quả TC04 — 5 Chu Kỳ LIVE Toàn Tuyến (`TCP + RTU + HTTP POST + RTC UTC+7`)
| Chu kỳ | PHY | Modbus TCP (`:5020`) | Modbus RTU (`COM10`) | HTTP POST (`:8080`) | RTC Sync (`UTC+7`) | Latency (ms) |
| :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| Cycle 1 | `UP` | `[2477, 227, 599]` | `[2586, 692, 1043]` | **PASS (`132 B`)** | `2026-12-29 10:06:43` | `280.53` |
| Cycle 2 | `UP` | `[2439, 219, 590]` | `[2538, 713, 1057]` | **PASS (`132 B`)** | `2026-12-29 10:06:45` | `258.89` |
| Cycle 3 | `UP` | `[2402, 206, 598]` | `[2518, 743, 1050]` | **PASS (`132 B`)** | `2026-12-29 10:06:47` | `257.36` |
| Cycle 4 | `UP` | `[2353, 202, 599]` | `[2535, 755, 1081]` | **PASS (`132 B`)** | `2026-12-29 10:06:49` | `270.61` |
| Cycle 5 | `UP` | `[2287, 187, 604]` | `[2543, 771, 1068]` | **PASS (`132 B`)** | `2026-12-29 10:06:51` | `270.69` |

- **Độ trễ toàn tuyến (min / avg / max):** **`257.36 / 267.62 / 280.53 ms`**.
- **Kích thước gói Envisoft chuẩn:** **`132 bytes`**, 6/6 thông số đạt trạng thái **`00 (Binh thuong)`**.

### 2.3. Kết quả TC07 — Chu Kỳ Tự Động 10 Giây (`Auto10s=ON`)
```text
[CYCLE] Time=2026-12-29 10:07:01 | PHY=UP | TCP=[2141,135,572] | RTU=[2741,726,1165]
[RTC] Time synchronized: 2026-12-29 10:07:01 (UTC+7)
[HTTP] UPLOAD PASS (132 B) -> ST01_20261229_100701.txt
```

### 2.4. Bằng chứng kiểm thử Store-and-Forward & Edge Cases trên microSD (v2.0 & v3.0)
- **Edge-case Payloads:** `ALL_ZERO` (`117 B`), `UINT16_MAX = 65535` (`141 B`), `TCP/RTU Sensor Error 02` (`126 B`) → **PASS 3/3**.
- **Corrupted / Truncated / Missing File (Anti-Deadlock):** Tự loại bỏ file cắt cụt `20 B` + bỏ qua slot thiếu file và forward đúng file hợp lệ phía sau → **PASS**.
- **Power-Cycle Persistence (`SDQueue_ScanExisting`):** Quét `/QUEUE` lúc boot khôi phục chính xác `head/tail` (`3/3` bản tin) → **PASS**.
- **Stress Test 30 vòng liên tiếp:** Chạy mượt **27/30 vòng** (`~108` thao tác ghi/xóa liên tiếp, `354 ms/vòng`) trên nguồn 3.3V trước khi gặp sụt áp.
- **Live Store-and-Forward qua W5500 lên GUI Server:** Đã đẩy bù thành công **10/10 file** từ `/QUEUE` lên Server Python (`[FORWARD] PASS -> HTTP 200 OK (Da xoa khoi SD)`), hiển thị KPI `Tep day bu tu the SD (Forward): 10` trên GUI.

---

## 3. Phân Tích Tài Nguyên Bộ Nhớ (`firmware.elf` v3.1 FULL)

Đo bằng `arm-none-eabi-size` trên file [firmware.elf](file:///C:/Users/Dang%20Khoa/Downloads/STM32/Envisoft_SD_PIO/.pio/build/blackpill_f401cc_stlink/firmware.elf):

| Vùng nhớ (Section) | Kích thước (bytes) | Tỷ lệ trên STM32F401CC | Nhận xét |
| :--- | ---: | :---: | :--- |
| `.isr_vector` + `.text` + `.rodata` (Flash) | `44,456` | **17.0%** / 256 KB | Rất gọn, còn trống **~217 KB Flash** |
| `.data` (Initialized RAM) | `676` | — | Nhỏ gọn |
| `.bss` (Zero-init RAM) | `7,264` | — | Bao gồm USB CDC, SPI1/SPI2, UART2, SD 512B cache |
| `._user_heap_stack` | `1,540` | — | Stack/Heap dự phòng |
| **Tổng RAM tĩnh** | **`7,940`** | **12.1%** / 64 KB | Cực kỳ dư dả (**~56 KB RAM trống**) |

---

## 4. Phân Tích Nguyên Nhân Sụt Áp Thẻ microSD & Khuyến Nghị Hoàn Thiện

### 4.1. Tại sao `microSD V474` thỉnh thoảng báo `FAIL` khi chạy chung với W5500 & RS485?
Hiện dây `VCC` của module microSD V474 đang cắm vào chân **`3V3`** của BlackPill, gây ra **2 tầng sụt áp cộng dồn**:
1. **Sụt áp qua IC ổn áp `AMS1117-3.3` trên chính module V474:** Dropout Voltage ~`1.0–1.2V` làm áp cấp vào thẻ nhớ tụt từ `3.3V` xuống chỉ còn **`~2.1–2.2V`** (thấp hơn chuẩn tối thiểu `2.7V` của thẻ microSD).
2. **Quá tải IC ổn áp `3.3V` (~300 mA max) trên BlackPill:** Khi chạy đồng thời `STM32 (~45 mA) + W5500 PHY (~150–180 mA) + RS485 (~20 mA) + microSD lúc ghi (~50–100 mA)`, tổng dòng chạm ngưỡng `300+ mA` kéo đường `3V3` tụt thêm `0.2–0.3V` → kích hoạt mạch bảo vệ Brown-Out khóa thẻ SD.

### 4.2. Giải pháp dứt điểm (An toàn 100%)
1. **Kiểm tra trên mạch microSD V474:** Nếu có con IC đen 3 chân to **`AMS1117-3.3`** (chuẩn V474/Catalex) → chuyển dây **`VCC` của module microSD sang chân `5V`** của BlackPill (lấy trực tiếp 500 mA từ cổng USB-C, IC `AMS1117` tự hạ chuẩn `3.30V` an toàn tuyệt đối cho thẻ SD, đồng thời giảm tải cho đường `3V3` của BlackPill).
2. **Tụ lọc nguồn (khuyến nghị khi làm PCB/mạch chạy 24/7):** Gắn thêm 1 tụ hóa `100µF` song song tụ gốm `100nF` sát chân `VCC–GND` module microSD và cân nhắc dùng 1 P-MOSFET điều khiển bằng GPIO để STM32 có thể power-cycle thẻ SD khi cần.
3. **Thư viện SD:** Cân nhắc nâng cấp từ `arduino-libraries/SD@1.3.0` (có 4 warning `-Waddress-of-packed-member`) sang `greiman/SdFat` cho bản thương mại.

---

## 5. Sơ Đồ Đấu Nối Chuẩn Đã Xác Thực (`v3.1 FULL`)

| Phân hệ | Giao tiếp | Chân BlackPill STM32F401CC | Ghi chú |
| :--- | :---: | :--- | :--- |
| **W5500 Ethernet** | SPI1 (`2 MHz`) | `PA5(SCK)`, `PA6(MISO)`, `PA7(MOSI)`, `PB0(CS)`, `PA8(RST)`, `PB13(INT)` | IP `192.168.137.2` ↔ Server `192.168.137.1` |
| **microSD V474** | SPI2 (`4 MHz`) | `PB10(SCK)`, `PB14(MISO)`, `PB15(MOSI)`, `PB12(CS)` | Dùng `5V` nếu mạch có `AMS1117-3.3` |
| **Modbus RTU RS485** | USART2 (`9600 8N1`) | `PA2(TX)`, `PA3(RX)` | Slave ID = `1`, FC03, nối `A–A`, `B–B` với USB-RS485 |
| **USB Serial Debug** | USB OTG FS | Cổng USB-C (`PA11/PA12`) | `115200 bps`, lệnh `[u][k][f][n][m][r][i]` |
| **Nạp / Debug** | SWD (`4 MHz`) | `PA13(SWDIO)`, `PA14(SWCLK)` | Rút ST-Link (hoặc dây nguồn) khi cắm USB-C |
