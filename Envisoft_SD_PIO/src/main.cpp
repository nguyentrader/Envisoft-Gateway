/*
 * main.cpp (PlatformIO - BlackPill STM32F401CC / STM32F411CE)
 * -------------------------------------------------------------------------
 * Production-hardened microSD Store-and-Forward chuan Envisoft (SPI2)
 * dong bo dinh dang voi project Envisoft-Gateway.
 *
 * Cai tien do tin cay:
 *   1. Ep xung SPI2 on dinh 4 MHz (SD_SPI_CLOCK_HZ) cho day jumper & tai ghi cao.
 *   2. Tu dong phuc hoi the SD (SD_Recover: SD.end -> SPI reset -> 80 dummy clocks
 *      -> SD.begin retry) khi gap loi mo/ghi/doc file.
 *   3. Tu dong quet thu muc /QUEUE luc khoi dong (SDQueue_ScanExisting) de bao toan
 *      du lieu qua mat nguon (power-cycle persistence).
 *   4. Chong ket queue_head khi gap file bi hong / cat cut / thieu file.
 *   5. Gioi han so file toi da (QUEUE_MAX_FILES) kieu ring-buffer chong day the.
 *   6. Bo test case thuc te toan dien qua USB CDC Serial (115200 bps):
 *        't'/'T' : Test Store-and-Forward co ban (3 ban tin + /ENV_TEST.TXT)
 *        'e'     : Test gia tri bien payload (0, 65535, mat ket noi TCP/RTU)
 *        'c'     : Test xu ly file hong/cat cut (anti-deadlock)
 *        'p'     : Test gia lap mat dien & phuc hoi hang doi tu the SD
 *        'r'     : Test chu dong ngat & khoi phuc lai the SD (SD_Recover)
 *        's'     : Stress test 30 vong lien tiep (90 file create/write/read/delete)
 *        'i'     : Xem trang thai he thong & thong ke SD
 *        'a'     : Chay tat ca bai test thuc te
 *
 * NOI DAY BLACKPILL <-> MODULE microSD (SPI2):
 *   B13 (PB13)  --->  SCK / CLK
 *   B14 (PB14)  --->  MISO / DO
 *   B15 (PB15)  --->  MOSI / DI
 *   B12 (PB12)  --->  CS
 *   5V / 3V3    --->  VCC (module xanh co IC ha ap PHAI dung 5V; mach tran dung 3V3)
 *   G / GND     --->  GND
 * -------------------------------------------------------------------------
 */

#include <Arduino.h>
#include <SPI.h>
#include <SD.h>
#include <stdlib.h>
#include <string.h>

/* =========================================================================
 * 1. CAU HINH PHAN CUNG & HANG SO
 * ========================================================================= */
#define SD_SCK_PIN              PB13
#define SD_MISO_PIN             PB14
#define SD_MOSI_PIN             PB15
#define SD_CS_PIN               PB12

#define SD_SPI_CLOCK_HZ         4000000UL   /* 4 MHz: on dinh cao tren day jumper */
#define SD_RECOVERY_RETRIES     3

#define DEBUG_BAUDRATE          115200UL

#define GATEWAY_REGISTER_COUNT  3
#define STATION_ID              "ST01"

#define ENV_STATUS_NORMAL       0U
#define ENV_STATUS_CALIBRATING  1U
#define ENV_STATUS_SENSOR_ERROR 2U
#define ENV_STATUS_WARNING      3U

#define QUEUE_DIR               "/QUEUE"
#define SAMPLE_FILE             "/ENV_TEST.TXT"
#define QUEUE_MAX_FILES         1000UL

#define ENVISOFT_MIN_LEN        90U
#define ENVISOFT_MAX_LEN        256U

typedef struct
{
    uint16_t tcp_registers[GATEWAY_REGISTER_COUNT];
    uint16_t rtu_registers[GATEWAY_REGISTER_COUNT];
    uint8_t  tcp_valid;
    uint8_t  rtu_valid;
} GatewayData_t;

typedef enum
{
    POP_EMPTY = 0,
    POP_OK = 1,
    POP_SKIPPED_CORRUPT = 2,
    POP_IO_ERROR = 3
} QueuePopStatus_t;

static char     env_payload[384];
static uint32_t queue_head = 1;
static uint32_t queue_tail = 1;
static bool     sd_ready = false;
static uint32_t sd_recover_count = 0;
static uint32_t sd_corrupt_skipped = 0;

/* =========================================================================
 * 2. KHOI TAO & TU DONG PHUC HOI THE microSD (SPI2)
 * ========================================================================= */
static void SD_SendDummyClocks(void)
{
    digitalWrite(SD_CS_PIN, HIGH);
    SPI.beginTransaction(SPISettings(400000UL, MSBFIRST, SPI_MODE0));
    for (int i = 0; i < 10; i++)
    {
        SPI.transfer(0xFF);
    }
    SPI.endTransaction();
}

static bool SD_InitLowLevel(void)
{
    pinMode(SD_CS_PIN, OUTPUT);
    digitalWrite(SD_CS_PIN, HIGH);

    SPI.setMOSI(SD_MOSI_PIN);
    SPI.setMISO(SD_MISO_PIN);
    SPI.setSCLK(SD_SCK_PIN);
    SPI.begin();

    SD_SendDummyClocks();
    delay(10);

    if (!SD.begin(SD_SPI_CLOCK_HZ, SD_CS_PIN))
    {
        return false;
    }

    if (!SD.exists(QUEUE_DIR))
    {
        SD.mkdir(QUEUE_DIR);
    }
    return true;
}

bool SD_Recover(const char *reason)
{
    Serial.print("[SD] RECOVERY triggered (");
    Serial.print(reason ? reason : "unknown");
    Serial.println(")...");

    for (int attempt = 1; attempt <= SD_RECOVERY_RETRIES; attempt++)
    {
        SD.end();
        SPI.end();
        pinMode(SD_CS_PIN, OUTPUT);
        digitalWrite(SD_CS_PIN, HIGH);
        delay(50 * attempt);

        if (SD_InitLowLevel())
        {
            sd_ready = true;
            sd_recover_count++;
            Serial.print("[SD] RECOVERY OK on attempt ");
            Serial.println(attempt);
            return true;
        }
    }

    sd_ready = false;
    Serial.println("[SD] RECOVERY FAILED!");
    return false;
}

/* =========================================================================
 * 3. DONG BO HANG DOI TU THE SD (POWER-CYCLE PERSISTENCE)
 * ========================================================================= */
static bool ParseQueueFilename(const char *name, uint32_t *out_id)
{
    /* Chap nhan dang Q000001.TXT (khong phan biet hoa thuong) */
    if (!name || strlen(name) != 11)
    {
        return false;
    }
    if ((name[0] != 'Q' && name[0] != 'q') || name[7] != '.')
    {
        return false;
    }
    if (!((name[8] == 'T' || name[8] == 't') &&
          (name[9] == 'X' || name[9] == 'x') &&
          (name[10] == 'T' || name[10] == 't')))
    {
        return false;
    }

    uint32_t id = 0;
    for (int i = 1; i <= 6; i++)
    {
        if (name[i] < '0' || name[i] > '9')
        {
            return false;
        }
        id = (id * 10UL) + (uint32_t)(name[i] - '0');
    }
    *out_id = id;
    return (id > 0);
}

uint32_t SDQueue_ScanExisting(void)
{
    if (!sd_ready)
    {
        return 0;
    }

    if (!SD.exists(QUEUE_DIR))
    {
        SD.mkdir(QUEUE_DIR);
        queue_head = 1;
        queue_tail = 1;
        return 0;
    }

    File dir = SD.open(QUEUE_DIR);
    if (!dir)
    {
        if (!SD_Recover("scan_dir_open"))
        {
            return 0;
        }
        dir = SD.open(QUEUE_DIR);
        if (!dir)
        {
            return 0;
        }
    }

    uint32_t min_id = 0xFFFFFFFFUL;
    uint32_t max_id = 0;
    uint32_t count = 0;

    while (true)
    {
        File entry = dir.openNextFile();
        if (!entry)
        {
            break;
        }
        if (!entry.isDirectory())
        {
            uint32_t id = 0;
            if (ParseQueueFilename(entry.name(), &id))
            {
                if (id < min_id) min_id = id;
                if (id > max_id) max_id = id;
                count++;
            }
        }
        entry.close();
    }
    dir.close();

    if (count > 0)
    {
        queue_head = min_id;
        queue_tail = max_id + 1;
    }
    else
    {
        queue_head = 1;
        queue_tail = 1;
    }

    return count;
}

static void SDQueue_PurgeAll(void)
{
    if (!sd_ready)
    {
        return;
    }
    File dir = SD.open(QUEUE_DIR);
    if (!dir)
    {
        return;
    }
    while (true)
    {
        File entry = dir.openNextFile();
        if (!entry)
        {
            break;
        }
        if (!entry.isDirectory())
        {
            char path[40];
            snprintf(path, sizeof(path), "%s/%s", QUEUE_DIR, entry.name());
            entry.close();
            SD.remove(path);
        }
        else
        {
            entry.close();
        }
    }
    dir.close();
    queue_head = 1;
    queue_tail = 1;
}

/* =========================================================================
 * 4. TAO & KIEM TRA PAYLOAD ENVISOFT
 * ========================================================================= */
int Envisoft_BuildPayload(const GatewayData_t *data,
                          const char *timestamp,
                          char *out_buf,
                          size_t out_size)
{
    uint8_t tcp_status = data->tcp_valid ? ENV_STATUS_NORMAL : ENV_STATUS_SENSOR_ERROR;
    uint8_t rtu_status = data->rtu_valid ? ENV_STATUS_NORMAL : ENV_STATUS_SENSOR_ERROR;

    int len = snprintf(
        out_buf,
        out_size,
        STATION_ID "\r\n"
        "%s\r\n"
        "TCP_REG0\t%u\t%02u\r\n"
        "TCP_REG1\t%u\t%02u\r\n"
        "TCP_REG2\t%u\t%02u\r\n"
        "RTU_REG0\t%u\t%02u\r\n"
        "RTU_REG1\t%u\t%02u\r\n"
        "RTU_REG2\t%u\t%02u\r\n",
        timestamp,
        (unsigned int)data->tcp_registers[0], (unsigned int)tcp_status,
        (unsigned int)data->tcp_registers[1], (unsigned int)tcp_status,
        (unsigned int)data->tcp_registers[2], (unsigned int)tcp_status,
        (unsigned int)data->rtu_registers[0], (unsigned int)rtu_status,
        (unsigned int)data->rtu_registers[1], (unsigned int)rtu_status,
        (unsigned int)data->rtu_registers[2], (unsigned int)rtu_status
    );

    if (len <= 0 || (size_t)len >= out_size)
    {
        return -1;
    }
    return len;
}

bool Envisoft_ValidatePayload(const char *buf, size_t len)
{
    if (!buf || len < ENVISOFT_MIN_LEN || len > ENVISOFT_MAX_LEN)
    {
        return false;
    }
    if (strncmp(buf, STATION_ID "\r\n", strlen(STATION_ID) + 2) != 0)
    {
        return false;
    }
    if (strstr(buf, "TCP_REG0\t") == NULL || strstr(buf, "RTU_REG2\t") == NULL)
    {
        return false;
    }
    /* Phai ket thuc bang CRLF (khong bi cat giua chung) */
    if (len < 2 || buf[len - 2] != '\r' || buf[len - 1] != '\n')
    {
        return false;
    }
    return true;
}

/* =========================================================================
 * 5. HANG DOI STORE-AND-FORWARD (CO AUTO-RECOVERY & ANTI-DEADLOCK)
 * ========================================================================= */
bool SDQueue_Push(const char *payload, size_t payload_len, bool verbose)
{
    if (!sd_ready && !SD_Recover("push_not_ready"))
    {
        return false;
    }

    /* Ring-buffer protection: neu vuot gioi han, xoa ban tin cu nhat */
    while ((queue_tail - queue_head) >= QUEUE_MAX_FILES)
    {
        char old_path[32];
        snprintf(old_path, sizeof(old_path), "%s/Q%06lu.TXT", QUEUE_DIR, (unsigned long)queue_head);
        SD.remove(old_path);
        queue_head++;
    }

    char path[32];
    snprintf(path, sizeof(path), "%s/Q%06lu.TXT", QUEUE_DIR, (unsigned long)queue_tail);

    for (int attempt = 0; attempt < 2; attempt++)
    {
        if (SD.exists(path))
        {
            SD.remove(path);
        }

        File f = SD.open(path, FILE_WRITE);
        if (f)
        {
            size_t written = f.write((const uint8_t *)payload, payload_len);
            f.flush();
            f.close();

            if (written == payload_len)
            {
                if (verbose)
                {
                    Serial.print("[SD] STORE PASS -> ");
                    Serial.print(path);
                    Serial.print(" (");
                    Serial.print(written);
                    Serial.println(" bytes)");
                }
                queue_tail++;
                return true;
            }
            /* Ghi thieu byte -> xoa file loi roi thu recover */
            SD.remove(path);
        }

        if (attempt == 0)
        {
            if (!SD_Recover("push_write_fail"))
            {
                break;
            }
        }
    }

    if (verbose)
    {
        Serial.print("[SD] FAIL: Khong ghi duoc file sau recovery: ");
        Serial.println(path);
    }
    return false;
}

QueuePopStatus_t SDQueue_PopAndVerify(char *read_buf, size_t buf_size, size_t *out_len, bool verbose)
{
    if (queue_head >= queue_tail)
    {
        return POP_EMPTY;
    }

    if (!sd_ready && !SD_Recover("pop_not_ready"))
    {
        return POP_IO_ERROR;
    }

    char path[32];
    snprintf(path, sizeof(path), "%s/Q%06lu.TXT", QUEUE_DIR, (unsigned long)queue_head);

    for (int attempt = 0; attempt < 2; attempt++)
    {
        if (!SD.exists(path))
        {
            /* File khong ton tai (vi du bi xoa ngoai) -> bo qua tranh deadlock */
            if (verbose)
            {
                Serial.print("[SD] WARN: Thieu file ");
                Serial.print(path);
                Serial.println(" -> Bo qua (anti-deadlock)");
            }
            sd_corrupt_skipped++;
            queue_head++;
            return POP_SKIPPED_CORRUPT;
        }

        File f = SD.open(path, FILE_READ);
        if (f)
        {
            size_t idx = 0;
            while (f.available() && idx < (buf_size - 1))
            {
                read_buf[idx++] = (char)f.read();
            }
            read_buf[idx] = '\0';
            f.close();

            *out_len = idx;
            SD.remove(path);
            queue_head++;

            if (!Envisoft_ValidatePayload(read_buf, idx))
            {
                sd_corrupt_skipped++;
                if (verbose)
                {
                    Serial.print("[SD] WARN: File hong/cat cut ");
                    Serial.print(path);
                    Serial.print(" (");
                    Serial.print(idx);
                    Serial.println(" bytes) -> Da loai bo an toan");
                }
                return POP_SKIPPED_CORRUPT;
            }

            if (verbose)
            {
                Serial.print("[SD] FORWARD PASS <- ");
                Serial.print(path);
                Serial.print(" (");
                Serial.print(idx);
                Serial.println(" bytes) [Da xoa khoi hang doi]");
            }
            return POP_OK;
        }

        if (attempt == 0)
        {
            if (!SD_Recover("pop_open_fail"))
            {
                break;
            }
        }
    }

    if (verbose)
    {
        Serial.print("[SD] FAIL: Khong doc duoc file sau recovery: ");
        Serial.println(path);
    }
    return POP_IO_ERROR;
}

static bool SaveSampleFile(const char *payload, size_t len, bool verbose)
{
    for (int attempt = 0; attempt < 2; attempt++)
    {
        if (SD.exists(SAMPLE_FILE))
        {
            SD.remove(SAMPLE_FILE);
        }
        File sf = SD.open(SAMPLE_FILE, FILE_WRITE);
        if (sf)
        {
            size_t w = sf.write((const uint8_t *)payload, len);
            sf.flush();
            sf.close();
            if (w == len)
            {
                if (verbose)
                {
                    Serial.print("[SD] Da luu /ENV_TEST.TXT (");
                    Serial.print(w);
                    Serial.println(" bytes) -> Co the rut the cam PC xem!");
                }
                return true;
            }
        }
        if (attempt == 0 && !SD_Recover("sample_file_fail"))
        {
            break;
        }
    }
    return false;
}

/* =========================================================================
 * 6. CAC BAI TEST THUC TE (REAL-WORLD TEST SUITE)
 * ========================================================================= */
bool RunStoreAndForwardSelfTest(void)
{
    Serial.println("\r\n================================================");
    Serial.println("  TEST STORE-AND-FORWARD ENVISOFT TREN microSD  ");
    Serial.println("================================================");

    GatewayData_t sample;
    sample.tcp_registers[0] = 2300;
    sample.tcp_registers[1] = 150;
    sample.tcp_registers[2] = 500;
    sample.rtu_registers[0] = 2500;
    sample.rtu_registers[1] = 720;
    sample.rtu_registers[2] = 1200;
    sample.tcp_valid = 1;
    sample.rtu_valid = 1;

    Serial.println("\r\n[BUOC 1] Gia lap NGAT MANG -> Luu 3 ban tin vao /QUEUE:");
    const char *test_times[3] = {
        "2026-12-28 21:20:00",
        "2026-12-28 21:20:10",
        "2026-12-28 21:20:20"
    };

    uint8_t pass_store = 0;
    for (int i = 0; i < 3; i++)
    {
        int len = Envisoft_BuildPayload(&sample, test_times[i], env_payload, sizeof(env_payload));
        if (len > 0 && SDQueue_Push(env_payload, (size_t)len, true))
        {
            pass_store++;
        }
    }

    Serial.println("\r\n[BUOC 2] Gia lap CO MANG LAI -> Doc nguoc FIFO & kiem tra:");
    char rx_buf[384];
    size_t rx_len = 0;
    uint8_t pass_forward = 0;

    while (queue_head < queue_tail)
    {
        QueuePopStatus_t st = SDQueue_PopAndVerify(rx_buf, sizeof(rx_buf), &rx_len, true);
        if (st == POP_OK)
        {
            if (rx_len == 132 && strncmp(rx_buf, "ST01\r\n", 6) == 0)
            {
                pass_forward++;
            }
            if (pass_forward == 1)
            {
                Serial.println("--- Noi dung ban tin doc tu the SD ---");
                Serial.print(rx_buf);
                Serial.println("--------------------------------------");
            }
        }
        else if (st == POP_IO_ERROR || st == POP_EMPTY)
        {
            break;
        }
    }

    Serial.println("\r\n[BUOC 3] Luu file mau /ENV_TEST.TXT de mo kiem tra tren Windows:");
    int sample_len = Envisoft_BuildPayload(&sample, "2026-12-28 21:20:30", env_payload, sizeof(env_payload));
    bool sample_ok = (sample_len > 0) && SaveSampleFile(env_payload, (size_t)sample_len, true);

    bool total_pass = (pass_store == 3 && pass_forward == 3 && sample_ok);
    Serial.println("\r\n================ KET QUA TEST ================");
    Serial.print("Store   : "); Serial.print(pass_store);   Serial.println("/3");
    Serial.print("Forward : "); Serial.print(pass_forward); Serial.println("/3 (dung 132 bytes, chuan ST01)");
    Serial.print("Recover : "); Serial.println(sd_recover_count);
    Serial.println(total_pass ? "TRANG THAI TONG: >>> PASS 100% <<<"
                              : "TRANG THAI TONG: >>> FAIL (Kiem tra lai day/nguon the SD) <<<");
    Serial.println("==============================================\r\n");
    return total_pass;
}

bool Test_EdgeCasePayloads(void)
{
    Serial.println("\r\n=== [TEST E] EDGE-CASE PAYLOADS (0, 65535, SENSOR ERROR) ===");
    GatewayData_t cases[3] = {
        {{0, 0, 0}, {0, 0, 0}, 1, 1},
        {{65535, 65535, 65535}, {65535, 65535, 65535}, 1, 1},
        {{1234, 5678, 9012}, {0, 0, 0}, 0, 0}
    };
    const char *labels[3] = {"ALL_ZERO", "UINT16_MAX", "TCP_RTU_ERROR_02"};
    uint8_t passed = 0;
    char rx_buf[384];
    size_t rx_len = 0;

    for (int i = 0; i < 3; i++)
    {
        int len = Envisoft_BuildPayload(&cases[i], "2026-12-28 22:30:00", env_payload, sizeof(env_payload));
        bool ok = (len > 0) && SDQueue_Push(env_payload, (size_t)len, false);
        if (ok)
        {
            QueuePopStatus_t st = SDQueue_PopAndVerify(rx_buf, sizeof(rx_buf), &rx_len, false);
            bool exact = (st == POP_OK) && (rx_len == (size_t)len) && (memcmp(rx_buf, env_payload, len) == 0);
            if (i == 2)
            {
                exact = exact && (strstr(rx_buf, "\t02\r\n") != NULL);
            }
            if (exact) passed++;
            Serial.print("  Case "); Serial.print(labels[i]);
            Serial.print(" ("); Serial.print(len); Serial.print(" bytes): ");
            Serial.println(exact ? "PASS" : "FAIL");
        }
        else
        {
            Serial.print("  Case "); Serial.print(labels[i]); Serial.println(": PUSH FAIL");
        }
    }

    bool res = (passed == 3);
    Serial.print("[TEST E RESULT]: "); Serial.println(res ? "PASS (3/3)" : "FAIL");
    return res;
}

bool Test_CorruptedAndMissingFiles(void)
{
    Serial.println("\r\n=== [TEST C] CORRUPTED / TRUNCATED / MISSING FILE (ANTI-DEADLOCK) ===");
    /* 1. Tao 1 file bi cat cut / rac tai queue_tail */
    uint32_t bad_id = queue_tail;
    char bad_path[32];
    snprintf(bad_path, sizeof(bad_path), "%s/Q%06lu.TXT", QUEUE_DIR, (unsigned long)bad_id);
    File bf = SD.open(bad_path, FILE_WRITE);
    if (!bf)
    {
        Serial.println("  FAIL: Khong tao duoc file gia lap hong");
        Serial.println("[TEST C RESULT]: FAIL");
        return false;
    }
    bf.print("ST01\r\nTRUNCATED_DATA");
    bf.flush();
    bf.close();
    queue_tail++;

    /* 2. Tao 1 slot bi thieu file (khong ghi file len the) */
    queue_tail++;

    /* 3. Push 1 ban tin hop le phia sau */
    GatewayData_t valid_data = {{111, 222, 333}, {444, 555, 666}, 1, 1};
    int len = Envisoft_BuildPayload(&valid_data, "2026-12-28 22:31:00", env_payload, sizeof(env_payload));
    bool pushed = (len > 0) && SDQueue_Push(env_payload, (size_t)len, false);

    char rx_buf[384];
    size_t rx_len = 0;
    QueuePopStatus_t st1 = SDQueue_PopAndVerify(rx_buf, sizeof(rx_buf), &rx_len, true);
    QueuePopStatus_t st2 = SDQueue_PopAndVerify(rx_buf, sizeof(rx_buf), &rx_len, true);
    QueuePopStatus_t st3 = SDQueue_PopAndVerify(rx_buf, sizeof(rx_buf), &rx_len, true);

    bool res = pushed && (st1 == POP_SKIPPED_CORRUPT) && (st2 == POP_SKIPPED_CORRUPT) &&
               (st3 == POP_OK) && (rx_len == (size_t)len) && (queue_head == queue_tail);
    Serial.print("[TEST C RESULT]: "); Serial.println(res ? "PASS (Skipped corrupt+missing, forwarded valid)" : "FAIL");
    return res;
}

bool Test_PowerCyclePersistence(void)
{
    Serial.println("\r\n=== [TEST P] POWER-CYCLE PERSISTENCE (SCAN /QUEUE ON BOOT) ===");
    SDQueue_PurgeAll();

    GatewayData_t d = {{10, 20, 30}, {40, 50, 60}, 1, 1};
    int len = Envisoft_BuildPayload(&d, "2026-12-28 22:32:00", env_payload, sizeof(env_payload));

    bool push_ok = true;
    for (int i = 0; i < 3; i++)
    {
        if (!SDQueue_Push(env_payload, (size_t)len, false)) push_ok = false;
    }

    uint32_t saved_head = queue_head;
    uint32_t saved_tail = queue_tail;

    /* Gia lap mat dien: xoa sach bien RAM */
    queue_head = 0;
    queue_tail = 0;

    uint32_t found = SDQueue_ScanExisting();
    Serial.print("  Before power-loss: head="); Serial.print(saved_head); Serial.print(", tail="); Serial.println(saved_tail);
    Serial.print("  After boot scan  : head="); Serial.print(queue_head); Serial.print(", tail="); Serial.print(queue_tail);
    Serial.print(", found="); Serial.println(found);

    char rx_buf[384];
    size_t rx_len = 0;
    uint8_t pop_ok = 0;
    while (queue_head < queue_tail)
    {
        if (SDQueue_PopAndVerify(rx_buf, sizeof(rx_buf), &rx_len, false) == POP_OK)
        {
            pop_ok++;
        }
        else
        {
            break;
        }
    }

    bool res = push_ok && (found == 3) && (queue_head == saved_tail) && (pop_ok == 3);
    Serial.print("[TEST P RESULT]: "); Serial.println(res ? "PASS (3/3 preserved across reboot)" : "FAIL");
    return res;
}

bool Test_ManualSDRecovery(void)
{
    Serial.println("\r\n=== [TEST R] MANUAL SD RECOVERY (END -> RE-INIT -> READ/WRITE) ===");
    bool rec_ok = SD_Recover("manual_test");
    GatewayData_t d = {{777, 888, 999}, {111, 222, 333}, 1, 1};
    int len = Envisoft_BuildPayload(&d, "2026-12-28 22:33:00", env_payload, sizeof(env_payload));
    char rx_buf[384];
    size_t rx_len = 0;
    bool rw_ok = rec_ok && SDQueue_Push(env_payload, (size_t)len, false) &&
                 (SDQueue_PopAndVerify(rx_buf, sizeof(rx_buf), &rx_len, false) == POP_OK) &&
                 (rx_len == (size_t)len);
    Serial.print("[TEST R RESULT]: "); Serial.println(rw_ok ? "PASS (Recovered & verified R/W)" : "FAIL");
    return rw_ok;
}

bool Test_Stress30Cycles(void)
{
    Serial.println("\r\n=== [TEST S] STRESS TEST 30 CYCLES (90 FILES + 30 ENV_TEST OVERWRITES) ===");
    GatewayData_t d = {{2300, 150, 500}, {2500, 720, 1200}, 1, 1};
    int len = Envisoft_BuildPayload(&d, "2026-12-28 22:34:00", env_payload, sizeof(env_payload));
    char rx_buf[384];
    size_t rx_len = 0;

    uint32_t t_start = millis();
    uint32_t rec_before = sd_recover_count;
    uint32_t pass_cycles = 0;
    uint32_t min_ms = 0xFFFFFFFFUL, max_ms = 0;

    for (int c = 1; c <= 30; c++)
    {
        uint32_t ct0 = millis();
        uint8_t s_ok = 0, f_ok = 0;
        for (int i = 0; i < 3; i++)
        {
            if (SDQueue_Push(env_payload, (size_t)len, false)) s_ok++;
        }
        for (int i = 0; i < 3; i++)
        {
            if (SDQueue_PopAndVerify(rx_buf, sizeof(rx_buf), &rx_len, false) == POP_OK && rx_len == (size_t)len)
            {
                f_ok++;
            }
        }
        bool env_ok = SaveSampleFile(env_payload, (size_t)len, false);
        uint32_t dt = millis() - ct0;
        if (dt < min_ms) min_ms = dt;
        if (dt > max_ms) max_ms = dt;

        if (s_ok == 3 && f_ok == 3 && env_ok)
        {
            pass_cycles++;
        }
        else
        {
            Serial.print("  Cycle "); Serial.print(c);
            Serial.print(" FAIL (S="); Serial.print(s_ok);
            Serial.print(", F="); Serial.print(f_ok);
            Serial.print(", ENV="); Serial.print(env_ok ? 1 : 0);
            Serial.println(")");
        }
        if (c % 10 == 0)
        {
            Serial.print("  Progress: "); Serial.print(c);
            Serial.print("/30 cycles done (passed="); Serial.print(pass_cycles);
            Serial.print(", last="); Serial.print(dt); Serial.println(" ms)");
        }
    }

    uint32_t total_ms = millis() - t_start;
    uint32_t rec_used = sd_recover_count - rec_before;
    Serial.print("  Total time: "); Serial.print(total_ms);
    Serial.print(" ms | Per cycle min/avg/max: ");
    Serial.print(min_ms); Serial.print("/");
    Serial.print(total_ms / 30UL); Serial.print("/");
    Serial.print(max_ms); Serial.print(" ms | Recoveries: ");
    Serial.println(rec_used);

    bool res = (pass_cycles == 30);
    Serial.print("[TEST S RESULT]: "); Serial.println(res ? "PASS (30/30 cycles, 90/90 files)" : "FAIL");
    return res;
}

void PrintSystemInfo(void)
{
    Serial.println("\r\n=== [INFO] SYSTEM HEALTH ===");
    Serial.print("  Uptime (ms)      : "); Serial.println(millis());
    Serial.print("  SD Ready         : "); Serial.println(sd_ready ? "YES" : "NO");
    Serial.print("  SPI2 Clock (Hz)  : "); Serial.println(SD_SPI_CLOCK_HZ);
    Serial.print("  Queue Head/Tail  : "); Serial.print(queue_head); Serial.print(" / "); Serial.println(queue_tail);
    Serial.print("  Pending in Queue : "); Serial.println(queue_tail > queue_head ? (queue_tail - queue_head) : 0);
    Serial.print("  SD Recoveries    : "); Serial.println(sd_recover_count);
    Serial.print("  Corrupt Skipped  : "); Serial.println(sd_corrupt_skipped);
    Serial.println("============================\r\n");
}

void RunAllRealWorldTests(void)
{
    Serial.println("\r\n################################################");
    Serial.println("   RUNNING ALL REAL-WORLD ENVISOFT SD TESTS     ");
    Serial.println("################################################");

    bool r_basic   = RunStoreAndForwardSelfTest();
    bool r_edge    = Test_EdgeCasePayloads();
    bool r_corrupt = Test_CorruptedAndMissingFiles();
    bool r_persist = Test_PowerCyclePersistence();
    bool r_recover = Test_ManualSDRecovery();
    bool r_stress  = Test_Stress30Cycles();
    PrintSystemInfo();

    uint8_t total_ok = (r_basic ? 1 : 0) + (r_edge ? 1 : 0) + (r_corrupt ? 1 : 0) +
                       (r_persist ? 1 : 0) + (r_recover ? 1 : 0) + (r_stress ? 1 : 0);

    Serial.println("################ FINAL SUMMARY ################");
    Serial.print("  [T] Basic Store/Forward : "); Serial.println(r_basic   ? "PASS" : "FAIL");
    Serial.print("  [E] Edge-Case Payloads  : "); Serial.println(r_edge    ? "PASS" : "FAIL");
    Serial.print("  [C] Corrupt/Missing File: "); Serial.println(r_corrupt ? "PASS" : "FAIL");
    Serial.print("  [P] Power-Cycle Persist : "); Serial.println(r_persist ? "PASS" : "FAIL");
    Serial.print("  [R] Manual SD Recovery  : "); Serial.println(r_recover ? "PASS" : "FAIL");
    Serial.print("  [S] Stress 30x (90 msg) : "); Serial.println(r_stress  ? "PASS" : "FAIL");
    Serial.print("  TOTAL                   : "); Serial.print(total_ok); Serial.println("/6");
    Serial.println(total_ok == 6 ? "ALL REAL-WORLD TESTS: >>> PASS 100% <<<"
                                 : "ALL REAL-WORLD TESTS: >>> FAIL <<<");
    Serial.println("###############################################\r\n");
}

/* =========================================================================
 * 7. SETUP & LOOP
 * ========================================================================= */
void setup()
{
    Serial.begin(DEBUG_BAUDRATE);
    unsigned long t0 = millis();
    while (!Serial && (millis() - t0 < 3000)) { ; }

    Serial.println("\r\n\r\n[BOOT] BlackPill STM32F401/F411 - Envisoft microSD Hardened v2.0 (SPI2 @ 4MHz)");
    Serial.println("[INFO] Pins: SCK=B13, MISO=B14, MOSI=B15, CS=B12");

    Serial.print("[SD] Dang khoi tao the microSD... ");
    if (!SD_InitLowLevel())
    {
        Serial.println("FAIL! Thu recovery...");
        if (!SD_Recover("boot_init"))
        {
            Serial.println("[GOI Y] Kiem tra day SPI2 (B12-B15), nguon 5V/3V3, va dinh dang FAT32.");
            sd_ready = false;
            return;
        }
    }
    else
    {
        Serial.println("OK!");
        sd_ready = true;
    }

    uint32_t existing = SDQueue_ScanExisting();
    Serial.print("[SD] Boot scan /QUEUE: ");
    Serial.print(existing);
    Serial.print(" pending files (head=");
    Serial.print(queue_head);
    Serial.print(", tail=");
    Serial.print(queue_tail);
    Serial.println(")");

    RunStoreAndForwardSelfTest();
    Serial.println("Lenh Serial: [t] Basic | [e] Edge | [c] Corrupt | [p] Persist | [r] Recover | [s] Stress30 | [i] Info | [a] ALL");
}

void loop()
{
    if (Serial.available())
    {
        char cmd = (char)Serial.read();
        switch (cmd)
        {
            case 't':
            case 'T':
                RunStoreAndForwardSelfTest();
                break;
            case 'e':
            case 'E':
                Test_EdgeCasePayloads();
                break;
            case 'c':
            case 'C':
                Test_CorruptedAndMissingFiles();
                break;
            case 'p':
            case 'P':
                Test_PowerCyclePersistence();
                break;
            case 'r':
            case 'R':
                Test_ManualSDRecovery();
                break;
            case 's':
            case 'S':
                Test_Stress30Cycles();
                break;
            case 'i':
            case 'I':
                PrintSystemInfo();
                break;
            case 'a':
            case 'A':
                RunAllRealWorldTests();
                break;
            default:
                /* Bo qua ky tu khong hop le / CR / LF an toan */
                break;
        }
    }
}
