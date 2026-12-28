# Envisoft-Gateway — Gateway Nhúng Đa Giao Thức Công Nghiệp & Truyền Dữ Liệu Quan Trắc Chuẩn Envisoft

**Đồ án 1 — Học kỳ 1, Năm học 2026–2027**  
**Trường Đại học Công nghệ Thông tin (UIT), ĐHQG-HCM — Ngành Kỹ thuật Máy tính**  
- **Nhóm N08:** Lê Trần Nguyên (`24521181`) & Võ Đăng Khoa (`24520848`)  
- **GVHD:** ThS. Nguyễn Duy Xuân Bách

---

## 1. Tổng quan Kiến trúc Hệ thống

Hệ thống Gateway nhúng thu thập dữ liệu công nghiệp đa nguồn trên nền vi điều khiển **STM32F4** kết hợp bộ điều khiển Ethernet phần cứng **WIZnet W5500**, hệ điều hành thời gian thực **FreeRTOS (CMSIS-V2)**, đồng hồ thời gian thực **RTC (LSE 32.768 Hz)** và phân hệ lưu đệm chống mất dữ liệu **microSD Store-and-Forward (SPI2)**:

1. **Firmware chính (`Core/`, `Envisoft Gateway.ioc` — STM32CubeIDE, `STM32F401RCT6`):**
   - **Modbus RTU Master (`USART2`, 9600 bps, CRC16):** Đọc ổn định thanh ghi thiết bị qua RS-485/UART (`osPriorityAboveNormal`).
   - **Modbus TCP Client (`SPI1` + `W5500` Socket 0, cổng `5020`):** Đọc khung MBAP chuẩn qua Ethernet (`osPriorityNormal`).
   - **HTTP POST & Đồng bộ RTC UTC+7 (`SPI1` + `W5500` Socket 1, cổng `8080`):** Đóng gói bản tin chuẩn Envisoft (`132 bytes`, `UTF-8`, `CRLF`, phân cách Tab `\t`, mã trạng thái theo Thông tư 10/2021/TT-BTNMT), tự động trích xuất HTTP `Date:` Header (GMT) quy đổi sang **UTC+7** (`+25.200 s`) lưu vào **RTC phần cứng (`LSE 32.768 Hz`)** với cờ xác thực `0x5AA5` tại `RTC_BKP_DR0`.
   - **Đồng bộ Dual-Mutex:** Bảo vệ an toàn vùng dữ liệu dùng chung (`GatewayDataMutex`) và bus SPI1/W5500 (`GatewayW5500Mutex`).
   - **Chiếm dụng tài nguyên thực tế (`Envisoft Gateway.elf`):** Flash `50.564 / 262.144 B` (**19,29%**), SRAM `22.976 / 65.536 B` (**35,06%**).

2. **Phân hệ Kiểm chứng microSD Store-and-Forward (`Envisoft_SD_PIO/` — PlatformIO, `BlackPill STM32F401CC`):**
   - Hiện thực hàng đợi FIFO bền vững trên thẻ **microSD FAT32 (`SPI2` @ `4 MHz`)** với cấu trúc tệp chuẩn Envisoft `132 bytes` (`/QUEUE/Q000001.TXT` & `/ENV_TEST.TXT`).
   - Tích hợp đầy đủ cơ chế bảo vệ cấp sản phẩm (**v2.0 Hardened**):
     - Tự động quét khôi phục hàng đợi sau mất nguồn (`SDQueue_ScanExisting()`).
     - Chống kẹt hàng đợi khi gặp tệp hỏng / cắt cụt / thiếu (`Envisoft_ValidatePayload()`, Anti-Deadlock).
     - Tự phục hồi thẻ SD qua phần mềm (`SD_Recover()`: `SD.end()` → `SPI.end()` → 80 dummy clocks → `SD.begin(4 MHz)`).
     - Giới hạn vòng `QUEUE_MAX_FILES = 1000` chống đầy thẻ.
   - Báo cáo kiểm thử thực tế chi tiết: [docs/STM32_SD_Test_Report.md](docs/STM32_SD_Test_Report.md).

---

## 2. Sơ đồ Nối dây Phần cứng

### A. Firmware chính (`STM32F401RCT6` — `Envisoft Gateway.ioc`)
| Module | Chân STM32F401RCT6 | Chân Module | Ghi chú |
|---|---|---|---|
| **Ethernet W5500 (`SPI1`)** | `PA5 / PA6 / PA7` | `SCK / MISO / MOSI` | SPI1 Master `1.3125 Mbps` |
| | `PB0 / PA8 / PB13` | `CS / RST / INT` | `INT` cấu hình EXTI13 cạnh xuống |
| **Modbus RTU (`USART2`)** | `PA2 (TX) / PA3 (RX)` | `RXD / TXD` | `9600 bps`, 8-N-1, RS-485/UART |
| **Debug Log (`USART1`)** | `PA9 (TX) / PA10 (RX)` | `RXD / TXD` | `115200 bps`, xem qua PuTTY |
| **microSD (`SPI2`)** | `PB10 / PC2 / PC3 / PB12` | `SCK / MISO / MOSI / CS` | Kênh lưu đệm dự phòng |
| **Analog 4–20 mA (`ADC1`)** | `PB1` (`ADC1_IN9`) | Tín hiệu `0.6–3.0 V` | Không vượt quá `3.3 V` |
| **RTC LSE** | `PC14 / PC15` | Thạch anh `32.768 Hz` | Đồng hồ thời gian thực |

### B. Phân hệ thử nghiệm microSD Store-and-Forward (`Envisoft_SD_PIO` — `BlackPill STM32F401CC`)
| Chân BlackPill | Chân Module microSD | Ghi chú |
|---|---|---|
| `B13 (PB13)` | `SCK / CLK` | `SPI2` khóa `4 MHz` |
| `B14 (PB14)` | `MISO / DO` | `SPI2_MISO` |
| `B15 (PB15)` | `MOSI / DI` | `SPI2_MOSI` |
| `B12 (PB12)` | `CS` | Chip Select |
| `5V` (hoặc `3V3`) | `VCC` | Module xanh có LDO `AMS1117` **bắt buộc dùng `5V`** |
| `G (GND)` | `GND` | Nối chung mass |

---

## 3. Hướng dẫn Build & Chạy Tái hiện

### A. Chạy Gateway chính (STM32CubeIDE + Windows ICS)
1. Mở thư mục gốc repository trong **STM32CubeIDE**, build và nạp xuống `STM32F401RCT6` qua **ST-Link V2** (hoặc nạp nhanh tệp dựng sẵn `Debug/Envisoft Gateway.elf` bằng **STM32CubeProgrammer**).
2. Cấu hình cổng Ethernet PC ở chế độ **Windows ICS** (`PC: 192.168.137.1`, `Gateway: 192.168.137.2`, Subnet `255.255.255.0`).
3. Chạy máy chủ kiểm thử `gateway_test_server.py` (Modbus TCP `:5020`, Modbus RTU `COM10` `9600 bps`, HTTP POST `:8080`) và mở **PuTTY** ở tốc độ `115200 bps` để quan sát log vận hành và tệp Envisoft trong `uploads/`.

### B. Chạy kiểm thử microSD Store-and-Forward (`Envisoft_SD_PIO` — PlatformIO)
```bash
cd Envisoft_SD_PIO
pio run -e blackpill_f401cc_stlink -t upload
pio device monitor -b 115200
```
Các phím lệnh kiểm thử tương tác trên Serial Monitor (`115200 bps`):
- `t`: Basic Store-and-Forward (`3` bản tin + lưu `/ENV_TEST.TXT`)
- `e`: Edge-case payloads (`0`, `65535`, `Error 02`)
- `c`: Corrupted / Truncated / Missing file (Anti-Deadlock)
- `p`: Power-Cycle Persistence (quét khôi phục `/QUEUE` lúc boot)
- `r`: Manual SD Recovery (`80 dummy clocks` + re-init)
- `s`: Stress test 30 vòng liên tiếp (`90` file + `30` lần ghi đè `/ENV_TEST.TXT`)
- `a`: Chạy toàn bộ bộ kiểm thử tự động

---

## 4. Kết quả Thực nghiệm Nổi bật
- **Thu thập đa giao thức:** `100%` đúng khung CRC16 (Modbus RTU) và MBAP (Modbus TCP).
- **Đồng bộ thời gian thực RTC:** Sai lệch `0 giây` so với máy chủ (`UTC+7`), truyền thành công liên tục **234 tệp** Envisoft (`132 bytes/tệp`).
- **Kiểm thử microSD Store-and-Forward v2.0:** `PASS 100%` các kịch bản Basic `[T]`, Edge `[E]` (3/3), Anti-Deadlock `[C]`, Power-Cycle Persistence `[P]` (3/3), Manual Recovery `[R]` (attempt 1) và `27/30` vòng Stress Test liên tục (`~354 ms/vòng`, ~108 lần ghi/xóa không nghỉ; ghi nhận & phân tích giới hạn phần cứng brown-out LDO tại Cycle 28).
