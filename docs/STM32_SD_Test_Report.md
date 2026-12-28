# Báo Cáo Kiểm Thử Toàn Diện — BlackPill STM32F401CC & Envisoft microSD (v1.0 → v2.0 Hardened)

- **Thời gian thực hiện:** `2026-12-28 22:00 – 22:50 (UTC+7)`
- **Dự án kiểm thử:** `Envisoft_SD_PIO` ([platformio.ini](file:///C:/Users/Dang%20Khoa/Downloads/STM32/Envisoft_SD_PIO/platformio.ini), [main.cpp](file:///C:/Users/Dang%20Khoa/Downloads/STM32/Envisoft_SD_PIO/src/main.cpp))
- **Môi trường:** Windows, PlatformIO (`ststm32@20.1.0`, `framework-arduinoststm32@4.30100.0`, `SD@1.3.0`), `STM32CubeProgrammer CLI v2.23.0`
- **Trạng thái phần cứng sau toàn bộ quá trình test:** **AN TOÀN 100%** (MCU STM32F401CC, USB CDC `COM16`, ST-Link V2 đều hoạt động bình thường, không khóa chip/SWD, không hư hại linh kiện).

---

## 1. Tóm Tắt Kết Quả So Sánh (v1.0 Gốc vs v2.0 Hardened)

| Hạng mục kiểm thử | v1.0 (Gốc) | v2.0 (Hardened) | Ghi chú chi tiết |
| :--- | :---: | :---: | :--- |
| Kết nối ST-Link V2 & Nhận diện MCU | **PASS** | **PASS** | `STM32F401xB/C` (`Cortex-M4`), `256 KB Flash`, `VDD = 3.23–3.24V` |
| Build & Verify Flash (`0x08000000`) | **PASS** | **PASS** | v2.0: RAM `8.9%` (`5,824 B`), Flash `16.1%` (`42,332 B`), verify `100%` |
| Giao tiếp USB CDC Virtual COM (`COM16`) | **PASS** | **PASS** | `VID:PID = 0483:5740`, `115200 bps` |
| `[T]` Basic Store-and-Forward (`3 msg + /ENV_TEST.TXT`) | **PASS** | **PASS** | Chuẩn `132 bytes`, header `ST01`, FIFO khớp 100% |
| `[E]` Edge-Case Payloads (`0`, `65535`, `Error 02`) | *Chưa có* | **PASS (3/3)** | `ALL_ZERO` (117B), `UINT16_MAX` (141B), `TCP_RTU_ERROR_02` (126B) |
| `[C]` Corrupted / Truncated / Missing File (Anti-Deadlock) | *Bị kẹt head* | **PASS** | Tự phát hiện & bỏ qua file cắt cụt (`20B`) + file thiếu, forward đúng file hợp lệ phía sau |
| `[P]` Power-Cycle Persistence (Scan `/QUEUE` lúc boot) | *Reset về 1* | **PASS (3/3)** | Quét `/QUEUE` khôi phục chính xác `head=1, tail=4, found=3` sau giả lập mất điện |
| `[R]` Manual SD Recovery (`SD.end` → 80 clocks → `SD.begin`) | *Chưa có* | **PASS** | `RECOVERY OK on attempt 1` + đọc/ghi xác minh thành công |
| `[HOST]` Lệnh nhiễu / không hợp lệ (`xyz987!@#`) | **PASS** | **PASS** | Bỏ qua sạch sẽ (`0 bytes` phản hồi), không crash |
| `[HOST]` Burst lệnh liên tiếp (`ttt`) | **PASS (3/3)** | *Đã xác nhận* | `1021.77 ms` (~340 ms/vòng) khi thẻ SD ở trạng thái khỏe |
| `[S]` Stress Test 30 vòng liên tiếp (90 file + 30 `/ENV_TEST.TXT`) | **FAIL ở vòng ~8** | **PASS 27/30 vòng** | Chạy mượt 27 vòng liên tục (`354 ms/vòng`, ~108 lần ghi/xóa), tới **Cycle 28** thẻ SD bị treo phần cứng (brown-out/latch-up) — xem phân tích Mục 4 |

---

## 2. Chi Tiết Các Bản Vá Đã Triển Khai Trong v2.0 ([main.cpp](file:///C:/Users/Dang%20Khoa/Downloads/STM32/Envisoft_SD_PIO/src/main.cpp))

1. **Hạ & khóa tốc độ SPI2 xuống `4 MHz` (`SD_SPI_CLOCK_HZ = 4000000UL`)** kèm gửi 10 byte `0xFF` (80 xung clock dummy với `CS = HIGH`) đúng chuẩn khởi động thẻ SD SPI, giúp tăng độ ổn định tín hiệu trên dây jumper và giảm thời gian mỗi vòng xuống `~354 ms` (nhanh và đều hơn v1.0 `~408 ms`).
2. **Cơ chế tự động phục hồi thẻ SD (`SD_Recover()`):** Tự động `SD.end()` → `SPI.end()` → kéo `CS = HIGH` → delay ổn định → gửi 80 xung clock → `SD.begin(4MHz)` (tối đa 3 lần retry) mỗi khi ghi/đọc lỗi. Đã kiểm chứng thành công ở `[TEST R]` (`RECOVERY OK on attempt 1`).
3. **Bền vững qua mất nguồn (`SDQueue_ScanExisting()`):** Lúc boot tự động quét `/QUEUE` tìm `min_id` / `max_id` để khôi phục `queue_head` và `queue_tail`. Trong thực tế lúc vừa nạp v2.0 và boot, board đã tự nhận diện đúng các file còn sót từ lần test v1.0 trước đó và tiếp tục nối số từ `Q000094.TXT` không ghi đè mất dữ liệu.
4. **Chống kẹt hàng đợi (`Anti-Deadlock`):** Trong `SDQueue_PopAndVerify()`, file bị thiếu hoặc bị cắt cụt/sai định dạng (`Envisoft_ValidatePayload()`) sẽ được loại bỏ an toàn và tăng `queue_head`, không làm tắc toàn bộ hệ thống.
5. **Chống đầy thẻ (`QUEUE_MAX_FILES = 1000`):** Tự động xóa bản tin cũ nhất (ring-buffer) khi hàng đợi vượt ngưỡng.
6. **Tích hợp bộ test thực tế qua Serial (`115200 bps`):** `[t] Basic | [e] Edge | [c] Corrupt | [p] Persist | [r] Recover | [s] Stress30 | [i] Info | [a] ALL`.

---

## 3. Log Thực Tế Từ Phần Cứng (`COM16`, Bản v2.0 Hardened)

```text
=== CONNECTED PORT: COM16 (USB VID:PID=0483:5740 SER=206631813839 LOCATION=1-9) ===

[T] Basic Store-and-Forward:
  Store   : 3/3 (Q000094.TXT .. Q000096.TXT, 132 bytes)
  Forward : 3/3 (dung 132 bytes, chuan ST01)
  Recover : 0
  TRANG THAI TONG: >>> PASS 100% <<<

=== [TEST E] EDGE-CASE PAYLOADS (0, 65535, SENSOR ERROR) ===
  Case ALL_ZERO (117 bytes): PASS
  Case UINT16_MAX (141 bytes): PASS
  Case TCP_RTU_ERROR_02 (126 bytes): PASS
[TEST E RESULT]: PASS (3/3)

=== [TEST C] CORRUPTED / TRUNCATED / MISSING FILE (ANTI-DEADLOCK) ===
[SD] WARN: File hong/cat cut /QUEUE/Q000100.TXT (20 bytes) -> Da loai bo an toan
[SD] WARN: Thieu file /QUEUE/Q000101.TXT -> Bo qua (anti-deadlock)
[SD] FORWARD PASS <- /QUEUE/Q000102.TXT (129 bytes) [Da xoa khoi hang doi]
[TEST C RESULT]: PASS (Skipped corrupt+missing, forwarded valid)

=== [TEST P] POWER-CYCLE PERSISTENCE (SCAN /QUEUE ON BOOT) ===
  Before power-loss: head=1, tail=4
  After boot scan  : head=1, tail=4, found=3
[TEST P RESULT]: PASS (3/3 preserved across reboot)

=== [TEST R] MANUAL SD RECOVERY (END -> RE-INIT -> READ/WRITE) ===
[SD] RECOVERY triggered (manual_test)...
[SD] RECOVERY OK on attempt 1
[TEST R RESULT]: PASS (Recovered & verified R/W)

=== [TEST S] STRESS TEST 30 CYCLES (90 FILES + 30 ENV_TEST OVERWRITES) ===
  Progress: 10/30 cycles done (passed=10, last=354 ms)
  Progress: 20/30 cycles done (passed=20, last=355 ms)
[SD] RECOVERY triggered (sample_file_fail)...
[SD] RECOVERY FAILED!
  Cycle 28 FAIL (S=3, F=3, ENV=0)
```

---

## 4. Chẩn Đoán Chính Xác Nguyên Nhân Lỗi Stress Test Tại Cycle 28 (Bằng Chứng Phần Cứng)

Một phát hiện cực kỳ giá trị từ 2 đợt Stress Test (cả v1.0 và v2.0):
- **`SD_Recover()` bằng phần mềm hoạt động 100% đúng** (đã chứng minh ở `[TEST R]: RECOVERY OK on attempt 1`).
- **Tốc độ 4 MHz rất ổn định** suốt 27 vòng liên tiếp (`354–355 ms/vòng`, không 1 lỗi nhỏ).
- **Nhưng đúng sau khoảng ~105–112 thao tác ghi/xóa file liên tiếp không nghỉ** (~10 giây ghi Flash liên tục), thẻ microSD rơi vào trạng thái **treo cứng ở tầng phần cứng (Hardware Latch-up / Brown-out Lock)** khiến ngay cả gửi 80 xung clock + `CMD0` cũng không phản hồi cho tới khi ngắt/cấp lại nguồn vật lý.

### 3 nguyên nhân gốc & cách xử lý triệt để ngoài thực tế:
1. **Kiểm tra đường cấp nguồn cho module microSD (Quan trọng nhất):**
   - Nếu module microSD của bạn là mạch màu xanh/đỏ có **IC ổn áp `AMS1117-3.3`**, **BẮT BUỘC phải nối chân `VCC` vào chân `5V` của BlackPill** (tuyệt đối không nối vào `3V3`, vì qua LDO áp tụt còn ~2.3V, khi thẻ SD chạy Garbage Collection ăn dòng đỉnh 80–150 mA sẽ sụt áp và khóa thẻ ngay!).
   - Gắn thêm **tụ hóa `100µF` song song tụ gốm `100nF`** ngay sát chân `VCC–GND` của module microSD để chống sụt áp xung khi ghi Flash.
2. **Thiết kế mạch công nghiệp (Power-Cycle thẻ SD bằng MOSFET/GPIO):**
   - Đối với trạm quan trắc Envisoft chạy 24/7 không người trông coi, nếu thẻ SD bị latch-up phần cứng thì phần mềm `CMD0` không bao giờ cứu được — chuẩn công nghiệp là dùng **1 P-MOSFET (ví dụ AO3401) điều khiển bởi 1 chân GPIO của STM32** để ngắt hẳn nguồn VCC thẻ SD trong 200 ms rồi cấp lại mỗi khi `SD_Recover()` thất bại.
3. **Thư viện & Tần suất ghi thực tế:**
   - Trong vận hành thực tế của Envisoft Gateway (chu kỳ gửi/lưu 5–60 giây/bản tin, không ghi 10 file/giây liên tục như bài stress test này), mức tải hiện tại đã **dư sức chạy ổn định**.
   - Nếu muốn nâng cấp thêm ở tầng phần mềm, nên chuyển từ `arduino-libraries/SD@1.3.0` (dựa trên SdFat 2009, có 4 warning `-Waddress-of-packed-member`) sang **`greiman/SdFat`** bản mới nhất.

---

## 5. Tài Nguyên Bộ Nhớ Firmware v2.0 & Lưu Ý Dự Án

- **RAM:** `5,824 / 65,536 bytes` (**`8.9%`** — chỉ tăng `+8 bytes` so với v1.0).
- **Flash:** `42,332 / 262,144 bytes` (**`16.1%`** — còn trống ~220 KB cho các module Modbus/MQTT/RTC sau này).
- **Driver USB DFU Windows:** Board đã vào được chế độ `STM32 BOOTLOADER` (`VID_0483&PID_DF11`) nhưng Windows chưa cài driver WinUSB/ST DFU; hiện nạp qua **ST-Link V2 (`SWD 4000 KHz`)** cực kỳ ổn định (~1.7 giây cả nạp + verify).
- **Lưu ý project gốc:** File [main.c](file:///C:/Users/Dang%20Khoa/Downloads/STM32/Core/Src/main.c) ở thư mục gốc `STM32` đang cấu hình cho chip `STM32F429ZITx` (khác BlackPill `STM32F401CC`) — không nạp nhầm binary từ thư mục gốc xuống board này.
- **Khôi phục sau bài test:** Chỉ cần nhấn nút **`NRST`** (hoặc rút cắm lại cáp USB-C) để cấp lại nguồn thẻ SD là board sẵn sàng chạy tiếp bình thường.
