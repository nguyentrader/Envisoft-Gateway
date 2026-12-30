/*
 * main.cpp (v3.0 UNIFIED: BlackPill STM32F401CC + W5500 SPI1 + microSD V474 SPI2)
 * -------------------------------------------------------------------------
 * Firmware TICH HOP DONG THOI ca W5500 (SPI1) va the nho microSD V474 (SPI2)
 * chay LIVE Store-and-Forward chuan Envisoft (132 bytes, UTC+7):
 *   - Co mang (LAN cam & gateway_test_server.py dang chay):
 *       1. Doc Modbus TCP that tu 192.168.137.1:5020 (W5500 Socket 0)
 *       2. Gui HTTP POST /upload -> 192.168.137.1:8080 (W5500 Socket 1)
 *       3. Tu dong dong bo gio Viet Nam (UTC+7) tu HTTP Date: header
 *       4. Tu dong day bu (FORWARD) toan bo file dang cho trong /QUEUE tren the SD!
 *   - Mat mang (rut cap LAN hoac tat server):
 *       -> Tu dong luu (STORE) ban tin Envisoft vao /QUEUE/Qxxxxxx.TXT tren the SD V474!
 *
 * NOI DAY CHUAN THEO ENVIROMENT GATEWAY (KHONG SUA CHAN GOC):
 *   [W5500 -> SPI1]        [SD V474 -> SPI2]       [ST-Link V2]
 *   A5  -> SCK             B10 -> SCK              DIO -> SWDIO
 *   A6  -> MISO            B14 -> MISO             CLK -> SWCLK
 *   A7  -> MOSI            B15 -> MOSI             G   -> GND
 *   B0  -> CS              B12 -> CS               (bo day 3.3V khi cam USB-C)
 *   A8  -> RST             5V  -> VCC (BAT BUOC 5V)
 *   B13 -> INT             G   -> GND
 *   3V3 -> 3.3V (hoac 5V)
 *   G   -> GND
 * -------------------------------------------------------------------------
 */

#include <Arduino.h>
#include <SPI.h>
#include <SD.h>
#include <stdlib.h>
#include <string.h>

/* =========================================================================
 * 1. CAU HINH CHAN PHAN CUNG (TACH RIENG SPI1 CHO W5500 & SPI2 CHO SD)
 * ========================================================================= */
/* W5500 Ethernet tren SPI1 */
#define W5500_SCK_PIN           PA5
#define W5500_MISO_PIN          PA6
#define W5500_MOSI_PIN          PA7
#define W5500_CS_PIN            PB0
#define W5500_RST_PIN           PA8
#define W5500_INT_PIN           PB13
#define W5500_SPI_CLOCK_HZ      2000000UL

/* microSD V474 tren SPI2 (dung PB10 lam SCK de giu nguyen PB13 cho W5500_INT) */
#define SD_SCK_PIN              PB10
#define SD_MISO_PIN             PB14
#define SD_MOSI_PIN             PB15
#define SD_CS_PIN               PB12
#define SD_SPI_CLOCK_HZ         4000000UL
#define SD_RECOVERY_RETRIES     3

/* Cau hinh mang dong (mac dinh 192.168.137.x, tu dong thich nghi theo IP laptop qua RTU!) */
static const uint8_t NET_MAC[6]     = {0x02, 0x08, 0xDC, 0x01, 0x02, 0x03};
static uint8_t g_net_ip[4]          = {192, 168, 137, 2};
static uint8_t g_net_subnet[4]      = {255, 255, 255, 0};
static uint8_t g_net_gw[4]          = {192, 168, 137, 1};
static uint8_t g_server_ip[4]       = {192, 168, 137, 1};
static char    g_http_host[32]      = "192.168.137.1:8080";

#define MODBUS_TCP_PORT         5020U
#define HTTP_SERVER_PORT        8080U
#define HTTP_SERVER_PATH        "/upload"

#define STATION_ID              "ST01"
#define ENV_STATUS_NORMAL       0U
#define ENV_STATUS_SENSOR_ERROR 2U

#define QUEUE_DIR               "/QUEUE"
#define SAMPLE_FILE             "/ENV_TEST.TXT"
#define QUEUE_MAX_FILES         1000UL
#define ENVISOFT_MIN_LEN        90U
#define ENVISOFT_MAX_LEN        256U

/* Modbus RTU RS485 tren USART2 (PA2=TX, PA3=RX, tu dong dao chieu) */
#define RTU_TX_PIN              PA2
#define RTU_RX_PIN              PA3
#define RTU_BAUDRATE            9600UL
#define RTU_SLAVE_ID            1U
#define RTU_START_ADDR          0U
#define RTU_REG_QTY             5U  /* Reg 0..2: RTU sensors | Reg 3..4: Server IPv4 tu GUI */

#define AUTO_CYCLE_PERIOD_MS    10000UL
#define DEBUG_BAUDRATE          115200UL

/* Bus SPI1 rieng biet hoan toan cho W5500 (khong dung chung voi SD.h tren SPI2) */
SPIClass SPI_W5500(W5500_MOSI_PIN, W5500_MISO_PIN, W5500_SCK_PIN);
/* UART2 rieng biet cho Modbus RTU RS485 (RX=PA3, TX=PA2) */
Uart RS485Serial(RTU_RX_PIN, RTU_TX_PIN);

/* =========================================================================
 * 2. CAU TRUC DU LIEU & TRANG THAI HE THONG
 * ========================================================================= */
typedef struct
{
    uint16_t tcp_registers[3];
    uint16_t rtu_registers[3];
    uint8_t  tcp_valid;
    uint8_t  rtu_valid;
} GatewayData_t;

typedef struct
{
    uint16_t year;
    uint8_t  month;
    uint8_t  day;
    uint8_t  hour;
    uint8_t  minute;
    uint8_t  second;
    bool     synced;
    uint32_t sync_millis;
} SoftClock_t;

static SoftClock_t g_clock = {2026, 12, 29, 8, 55, 0, false, 0};

static char     g_payload[384];
static char     g_http_tx[768];
static char     g_http_rx[512];

static bool     g_w5500_ready = false;
static bool     g_sd_ready = false;
static bool     g_auto_mode = true;
static uint32_t g_queue_head = 1;
static uint32_t g_queue_tail = 1;
static uint32_t g_sd_recover_count = 0;
static uint32_t g_http_ok_count = 0;
static uint32_t g_sd_stored_count = 0;
static uint32_t g_sd_forwarded_count = 0;
static uint32_t g_last_cycle_ms = 0;
static uint16_t g_local_port_s0 = 50000;
static uint16_t g_local_port_s1 = 51000;

/* =========================================================================
 * 3. DRIVER NATIVE W5500 TREN SPI1 (KHOP 100% w5500.c TREN GITHUB)
 * ========================================================================= */
#define W5500_BSB_COMMON        0U
#define W5500_SOCK_REG(s)       ((uint8_t)((s) * 4U + 1U))
#define W5500_SOCK_TX(s)        ((uint8_t)((s) * 4U + 2U))
#define W5500_SOCK_RX(s)        ((uint8_t)((s) * 4U + 3U))

#define W5500_GAR               0x0001U
#define W5500_SUBR              0x0005U
#define W5500_SHAR              0x0009U
#define W5500_SIPR              0x000FU
#define W5500_PHYCFGR           0x002EU
#define W5500_VERSIONR          0x0039U

#define Sn_MR                   0x0000U
#define Sn_CR                   0x0001U
#define Sn_IR                   0x0002U
#define Sn_SR                   0x0003U
#define Sn_PORT                 0x0004U
#define Sn_DIPR                 0x000CU
#define Sn_DPORT                0x0010U
#define Sn_TX_FSR               0x0020U
#define Sn_TX_WR                0x0024U
#define Sn_RX_RSR               0x0026U
#define Sn_RX_RD                0x0028U

#define SOCK_CLOSED             0x00U
#define SOCK_INIT               0x13U
#define SOCK_ESTABLISHED        0x17U
#define SOCK_CLOSE_WAIT         0x1CU

#define CMD_OPEN                0x01U
#define CMD_CONNECT             0x04U
#define CMD_DISCON              0x08U
#define CMD_CLOSE               0x10U
#define CMD_SEND                0x20U
#define CMD_RECV                0x40U

static void W5500_WriteBuf(uint8_t bsb, uint16_t addr, const uint8_t *buf, uint16_t len)
{
    uint8_t ctrl = (uint8_t)((bsb << 3) | 0x04U); /* Write, VDM */
    SPI_W5500.beginTransaction(SPISettings(W5500_SPI_CLOCK_HZ, MSBFIRST, SPI_MODE0));
    digitalWrite(W5500_CS_PIN, LOW);
    SPI_W5500.transfer((uint8_t)(addr >> 8));
    SPI_W5500.transfer((uint8_t)(addr & 0xFFU));
    SPI_W5500.transfer(ctrl);
    for (uint16_t i = 0; i < len; i++)
    {
        SPI_W5500.transfer(buf[i]);
    }
    digitalWrite(W5500_CS_PIN, HIGH);
    SPI_W5500.endTransaction();
}

static void W5500_ReadBuf(uint8_t bsb, uint16_t addr, uint8_t *buf, uint16_t len)
{
    uint8_t ctrl = (uint8_t)((bsb << 3) | 0x00U); /* Read, VDM */
    SPI_W5500.beginTransaction(SPISettings(W5500_SPI_CLOCK_HZ, MSBFIRST, SPI_MODE0));
    digitalWrite(W5500_CS_PIN, LOW);
    SPI_W5500.transfer((uint8_t)(addr >> 8));
    SPI_W5500.transfer((uint8_t)(addr & 0xFFU));
    SPI_W5500.transfer(ctrl);
    for (uint16_t i = 0; i < len; i++)
    {
        buf[i] = SPI_W5500.transfer(0x00U);
    }
    digitalWrite(W5500_CS_PIN, HIGH);
    SPI_W5500.endTransaction();
}

static void W5500_Write8(uint8_t bsb, uint16_t addr, uint8_t val)
{
    W5500_WriteBuf(bsb, addr, &val, 1);
}

static uint8_t W5500_Read8(uint8_t bsb, uint16_t addr)
{
    uint8_t v = 0;
    W5500_ReadBuf(bsb, addr, &v, 1);
    return v;
}

static uint16_t W5500_Read16(uint8_t bsb, uint16_t addr)
{
    uint8_t b[2] = {0, 0};
    W5500_ReadBuf(bsb, addr, b, 2);
    return (uint16_t)(((uint16_t)b[0] << 8) | b[1]);
}

static void W5500_Write16(uint8_t bsb, uint16_t addr, uint16_t val)
{
    uint8_t b[2] = {(uint8_t)(val >> 8), (uint8_t)(val & 0xFFU)};
    W5500_WriteBuf(bsb, addr, b, 2);
}

static bool W5500_IsLinkUp(void)
{
    if (!g_w5500_ready) return false;
    uint8_t phy = W5500_Read8(W5500_BSB_COMMON, W5500_PHYCFGR);
    return ((phy & 0x01U) != 0U);
}

static bool W5500_Init(void)
{
    pinMode(W5500_INT_PIN, INPUT_PULLUP);
    pinMode(W5500_CS_PIN, OUTPUT);
    digitalWrite(W5500_CS_PIN, HIGH);

    pinMode(W5500_RST_PIN, OUTPUT);
    digitalWrite(W5500_RST_PIN, LOW);
    delay(20);
    digitalWrite(W5500_RST_PIN, HIGH);
    delay(150);

    SPI_W5500.begin();

    uint8_t ver = W5500_Read8(W5500_BSB_COMMON, W5500_VERSIONR);
    Serial.print("[W5500] VERSIONR = 0x");
    Serial.println(ver, HEX);
    if (ver != 0x04U)
    {
        g_w5500_ready = false;
        return false;
    }

    W5500_WriteBuf(W5500_BSB_COMMON, W5500_GAR,  g_net_gw,     4);
    W5500_WriteBuf(W5500_BSB_COMMON, W5500_SUBR, g_net_subnet, 4);
    W5500_WriteBuf(W5500_BSB_COMMON, W5500_SHAR, NET_MAC,      6);
    W5500_WriteBuf(W5500_BSB_COMMON, W5500_SIPR, g_net_ip,     4);

    /* Doc nguoc SIPR de xac nhan 100% SPI1 MOSI/MISO/CS hoat dong chuan */
    uint8_t ip_chk[4] = {0};
    W5500_ReadBuf(W5500_BSB_COMMON, W5500_SIPR, ip_chk, 4);
    if (memcmp(ip_chk, g_net_ip, 4) != 0)
    {
        Serial.println("[W5500] SIPR verify FAIL!");
        g_w5500_ready = false;
        return false;
    }

    g_w5500_ready = true;
    return true;
}

static void Net_AdaptToServerIP(uint8_t ip0, uint8_t ip1, uint8_t ip2, uint8_t ip3)
{
    if (ip0 == 0 || ip0 == 127 || ip0 >= 224) return;
    if (g_server_ip[0] == ip0 && g_server_ip[1] == ip1 &&
        g_server_ip[2] == ip2 && g_server_ip[3] == ip3)
    {
        return; /* IP khong doi */
    }

    g_server_ip[0] = ip0; g_server_ip[1] = ip1; g_server_ip[2] = ip2; g_server_ip[3] = ip3;
    snprintf(g_http_host, sizeof(g_http_host), "%u.%u.%u.%u:%u",
             ip0, ip1, ip2, ip3, (unsigned int)HTTP_SERVER_PORT);

    g_net_ip[0] = ip0;
    g_net_ip[1] = ip1;
    g_net_ip[2] = ip2;
    g_net_ip[3] = (ip3 == 200U) ? 201U : 200U;

    if ((ip0 == 169U && ip1 == 254U) || ip0 == 10U)
    {
        g_net_subnet[0] = 255; g_net_subnet[1] = 255; g_net_subnet[2] = 0; g_net_subnet[3] = 0;
    }
    else
    {
        g_net_subnet[0] = 255; g_net_subnet[1] = 255; g_net_subnet[2] = 255; g_net_subnet[3] = 0;
    }
    g_net_gw[0] = ip0; g_net_gw[1] = ip1; g_net_gw[2] = ip2; g_net_gw[3] = 1;

    if (g_w5500_ready)
    {
        W5500_WriteBuf(W5500_BSB_COMMON, W5500_GAR,  g_net_gw,     4);
        W5500_WriteBuf(W5500_BSB_COMMON, W5500_SUBR, g_net_subnet, 4);
        W5500_WriteBuf(W5500_BSB_COMMON, W5500_SIPR, g_net_ip,     4);
    }

    Serial.print("[NET] AUTO-ADAPT IP -> Server=");
    Serial.print(ip0); Serial.print("."); Serial.print(ip1); Serial.print(".");
    Serial.print(ip2); Serial.print("."); Serial.print(ip3);
    Serial.print(" | STM32=");
    Serial.print(g_net_ip[0]); Serial.print("."); Serial.print(g_net_ip[1]); Serial.print(".");
    Serial.print(g_net_ip[2]); Serial.print("."); Serial.println(g_net_ip[3]);
}

static void W5500_SockClose(uint8_t s)
{
    uint8_t reg = W5500_SOCK_REG(s);
    W5500_Write8(reg, Sn_CR, CMD_CLOSE);
    uint32_t t0 = millis();
    while (W5500_Read8(reg, Sn_CR) != 0U && (millis() - t0 < 50)) { delay(1); }
    W5500_Write8(reg, Sn_IR, 0xFFU);
}

static bool W5500_SockConnect(uint8_t s, const uint8_t ip[4], uint16_t port, uint16_t *local_port, uint32_t timeout_ms)
{
    if (!W5500_IsLinkUp()) return false;
    uint8_t reg = W5500_SOCK_REG(s);

    W5500_SockClose(s);
    W5500_Write8(reg, Sn_MR, 0x01U); /* TCP mode */
    (*local_port)++;
    if (*local_port > 60000U) *local_port = 50000U;
    W5500_Write16(reg, Sn_PORT, *local_port);
    W5500_Write8(reg, Sn_CR, CMD_OPEN);

    uint32_t t0 = millis();
    while (W5500_Read8(reg, Sn_SR) != SOCK_INIT)
    {
        if (millis() - t0 > 200) { W5500_SockClose(s); return false; }
        delay(2);
    }

    W5500_WriteBuf(reg, Sn_DIPR, ip, 4);
    W5500_Write16(reg, Sn_DPORT, port);
    W5500_Write8(reg, Sn_IR, 0xFFU);
    W5500_Write8(reg, Sn_CR, CMD_CONNECT);

    t0 = millis();
    while (millis() - t0 < timeout_ms)
    {
        uint8_t sr = W5500_Read8(reg, Sn_SR);
        if (sr == SOCK_ESTABLISHED) return true;
        if (sr == SOCK_CLOSED) return false;
        if (!W5500_IsLinkUp()) { W5500_SockClose(s); return false; }
        delay(5);
    }
    W5500_SockClose(s);
    return false;
}

static bool W5500_SockSend(uint8_t s, const uint8_t *data, uint16_t len)
{
    uint8_t reg = W5500_SOCK_REG(s);
    uint8_t txb = W5500_SOCK_TX(s);

    uint16_t ptr = W5500_Read16(reg, Sn_TX_WR);
    W5500_WriteBuf(txb, ptr, data, len);
    W5500_Write16(reg, Sn_TX_WR, (uint16_t)(ptr + len));
    W5500_Write8(reg, Sn_IR, 0x10U); /* Clear SEND_OK */
    W5500_Write8(reg, Sn_CR, CMD_SEND);

    uint32_t t0 = millis();
    while (millis() - t0 < 1500)
    {
        uint8_t ir = W5500_Read8(reg, Sn_IR);
        if (ir & 0x10U) { W5500_Write8(reg, Sn_IR, 0x10U); return true; }
        if (ir & 0x08U) { W5500_Write8(reg, Sn_IR, 0x08U); return false; }
        delay(2);
    }
    return false;
}

static uint16_t W5500_SockRecv(uint8_t s, uint8_t *buf, uint16_t max_len, uint32_t timeout_ms)
{
    uint8_t reg = W5500_SOCK_REG(s);
    uint8_t rxb = W5500_SOCK_RX(s);
    uint32_t t0 = millis();

    while (millis() - t0 < timeout_ms)
    {
        uint16_t rsr = W5500_Read16(reg, Sn_RX_RSR);
        if (rsr > 0)
        {
            delay(30); /* cho nhan tron goi HTTP header + body */
            rsr = W5500_Read16(reg, Sn_RX_RSR);
            uint16_t to_read = (rsr > max_len) ? max_len : rsr;
            uint16_t ptr = W5500_Read16(reg, Sn_RX_RD);
            W5500_ReadBuf(rxb, ptr, buf, to_read);
            W5500_Write16(reg, Sn_RX_RD, (uint16_t)(ptr + to_read));
            W5500_Write8(reg, Sn_CR, CMD_RECV);
            uint32_t tc = millis();
            while (W5500_Read8(reg, Sn_CR) != 0U && (millis() - tc < 50)) { delay(1); }
            return to_read;
        }
        uint8_t sr = W5500_Read8(reg, Sn_SR);
        if (sr == SOCK_CLOSED || sr == SOCK_CLOSE_WAIT) break;
        if (!W5500_IsLinkUp()) break;
        delay(5);
    }
    return 0;
}

/* =========================================================================
 * 4. DONG HO MEM UTC+7 DONG BO TU HTTP DATE HEADER
 * ========================================================================= */
static uint8_t DaysInMonth(uint16_t y, uint8_t m)
{
    static const uint8_t d[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
    if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || (y % 400 == 0))) return 29;
    return (m >= 1 && m <= 12) ? d[m - 1] : 30;
}

static uint8_t ParseMonth(const char *s)
{
    static const char *names[12] = {"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
    for (uint8_t i = 0; i < 12; i++)
    {
        if (strncmp(s, names[i], 3) == 0) return i + 1;
    }
    return 0;
}

static void Clock_SyncFromHTTP(const char *resp)
{
    const char *p = strstr(resp, "Date: ");
    if (!p) return;
    p += 6; /* "Mon, 29 Dec 2026 01:50:12 GMT" */
    if (strlen(p) < 28) return;

    uint8_t  day   = (uint8_t)atoi(p + 5);
    uint8_t  month = ParseMonth(p + 8);
    uint16_t year  = (uint16_t)atoi(p + 12);
    uint8_t  hour  = (uint8_t)atoi(p + 17);
    uint8_t  min   = (uint8_t)atoi(p + 20);
    uint8_t  sec   = (uint8_t)atoi(p + 23);

    if (year < 2020 || year > 2099 || month == 0 || day == 0) return;

    uint32_t sod = (uint32_t)hour * 3600UL + (uint32_t)min * 60UL + sec + (7UL * 3600UL);
    if (sod >= 86400UL)
    {
        sod -= 86400UL;
        day++;
        if (day > DaysInMonth(year, month))
        {
            day = 1; month++;
            if (month > 12) { month = 1; year++; }
        }
    }

    g_clock.year = year;
    g_clock.month = month;
    g_clock.day = day;
    g_clock.hour = (uint8_t)(sod / 3600UL);
    g_clock.minute = (uint8_t)((sod % 3600UL) / 60UL);
    g_clock.second = (uint8_t)(sod % 60UL);
    g_clock.synced = true;
    g_clock.sync_millis = millis();

    char ts[24];
    snprintf(ts, sizeof(ts), "%04u-%02u-%02u %02u:%02u:%02u",
             g_clock.year, g_clock.month, g_clock.day,
             g_clock.hour, g_clock.minute, g_clock.second);
    Serial.print("[RTC] Time synchronized: ");
    Serial.print(ts);
    Serial.println(" (UTC+7)");
}

static void Clock_GetNow(char *ts_out, size_t ts_sz, char *fname_out, size_t fn_sz)
{
    uint32_t elapsed = (millis() - g_clock.sync_millis) / 1000UL;
    uint32_t sod = (uint32_t)g_clock.hour * 3600UL + (uint32_t)g_clock.minute * 60UL + g_clock.second + elapsed;
    uint16_t y = g_clock.year;
    uint8_t  m = g_clock.month;
    uint8_t  d = g_clock.day;
    while (sod >= 86400UL)
    {
        sod -= 86400UL;
        d++;
        if (d > DaysInMonth(y, m)) { d = 1; m++; if (m > 12) { m = 1; y++; } }
    }
    uint8_t hh = (uint8_t)(sod / 3600UL);
    uint8_t mm = (uint8_t)((sod % 3600UL) / 60UL);
    uint8_t ss = (uint8_t)(sod % 60UL);

    snprintf(ts_out, ts_sz, "%04u-%02u-%02u %02u:%02u:%02u", y, m, d, hh, mm, ss);
    snprintf(fname_out, fn_sz, "%s_%04u%02u%02u_%02u%02u%02u.txt", STATION_ID, y, m, d, hh, mm, ss);
}

/* =========================================================================
 * 5. MODBUS TCP CLIENT (SOCKET 0) & HTTP POST UPLOAD (SOCKET 1)
 * ========================================================================= */
static bool ModbusTCP_Read3Regs(uint16_t regs_out[3])
{
    if (!W5500_SockConnect(0, g_server_ip, MODBUS_TCP_PORT, &g_local_port_s0, 1200))
    {
        return false;
    }

    /* MBAP + FC03: Start=0, Qty=3 */
    const uint8_t req[12] = {
        0x00, 0x01, 0x00, 0x00, 0x00, 0x06,
        0x01, 0x03, 0x00, 0x00, 0x00, 0x03
    };
    uint8_t rx[32] = {0};
    bool ok = false;

    if (W5500_SockSend(0, req, 12))
    {
        uint16_t n = W5500_SockRecv(0, rx, sizeof(rx), 1500);
        if (n >= 15 && rx[7] == 0x03 && rx[8] == 6)
        {
            regs_out[0] = (uint16_t)(((uint16_t)rx[9]  << 8) | rx[10]);
            regs_out[1] = (uint16_t)(((uint16_t)rx[11] << 8) | rx[12]);
            regs_out[2] = (uint16_t)(((uint16_t)rx[13] << 8) | rx[14]);
            ok = true;
        }
    }
    W5500_SockClose(0);
    return ok;
}

static bool HTTP_UploadPayload(const char *payload, const char *filename)
{
    if (!W5500_SockConnect(1, g_server_ip, HTTP_SERVER_PORT, &g_local_port_s1, 1500))
    {
        return false;
    }

    size_t plen = strlen(payload);
    int req_len = snprintf(
        g_http_tx, sizeof(g_http_tx),
        "POST " HTTP_SERVER_PATH " HTTP/1.1\r\n"
        "Host: %s\r\n"
        "Content-Type: text/plain; charset=utf-8\r\n"
        "Content-Length: %u\r\n"
        "X-Filename: %s\r\n"
        "Connection: close\r\n\r\n%s",
        g_http_host, (unsigned int)plen, filename, payload
    );
    if (req_len <= 0 || req_len >= (int)sizeof(g_http_tx))
    {
        W5500_SockClose(1);
        return false;
    }

    bool ok = false;
    if (W5500_SockSend(1, (const uint8_t *)g_http_tx, (uint16_t)req_len))
    {
        uint16_t rx_len = W5500_SockRecv(1, (uint8_t *)g_http_rx, sizeof(g_http_rx) - 1, 2500);
        if (rx_len > 0)
        {
            g_http_rx[rx_len] = '\0';
            if (strstr(g_http_rx, "200 OK") != NULL)
            {
                ok = true;
            }
        }
    }
    W5500_SockClose(1);

    if (ok)
    {
        Clock_SyncFromHTTP(g_http_rx);
    }
    return ok;
}

/* =========================================================================
 * 6. PHAN HE microSD STORE-AND-FORWARD v2.0 HARDENED (SPI2 @ 4 MHz)
 * ========================================================================= */
static void SD_SendDummyClocks(void)
{
    digitalWrite(SD_CS_PIN, HIGH);
    SPI.beginTransaction(SPISettings(400000UL, MSBFIRST, SPI_MODE0));
    for (int i = 0; i < 10; i++) SPI.transfer(0xFF);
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

    if (!SD.begin(SD_SPI_CLOCK_HZ, SD_CS_PIN)) return false;
    if (!SD.exists(QUEUE_DIR)) SD.mkdir(QUEUE_DIR);
    return true;
}

static bool SD_Recover(const char *reason)
{
    Serial.print("[SD] RECOVERY ("); Serial.print(reason); Serial.println(")...");
    for (int attempt = 1; attempt <= SD_RECOVERY_RETRIES; attempt++)
    {
        SD.end();
        SPI.end();
        pinMode(SD_CS_PIN, OUTPUT);
        digitalWrite(SD_CS_PIN, HIGH);
        delay(50 * attempt);
        if (SD_InitLowLevel())
        {
            g_sd_ready = true;
            g_sd_recover_count++;
            Serial.print("[SD] RECOVERY OK on attempt "); Serial.println(attempt);
            return true;
        }
    }
    g_sd_ready = false;
    Serial.println("[SD] RECOVERY FAILED!");
    return false;
}

static bool ParseQueueName(const char *name, uint32_t *out_id)
{
    if (!name || strlen(name) != 11) return false;
    if ((name[0] != 'Q' && name[0] != 'q') || name[7] != '.') return false;
    uint32_t id = 0;
    for (int i = 1; i <= 6; i++)
    {
        if (name[i] < '0' || name[i] > '9') return false;
        id = id * 10UL + (uint32_t)(name[i] - '0');
    }
    *out_id = id;
    return (id > 0);
}

static uint32_t SDQueue_ScanExisting(void)
{
    if (!g_sd_ready) return 0;
    if (!SD.exists(QUEUE_DIR)) { SD.mkdir(QUEUE_DIR); g_queue_head = g_queue_tail = 1; return 0; }
    File dir = SD.open(QUEUE_DIR);
    if (!dir) return 0;

    uint32_t min_id = 0xFFFFFFFFUL, max_id = 0, count = 0;
    while (true)
    {
        File e = dir.openNextFile();
        if (!e) break;
        if (!e.isDirectory())
        {
            uint32_t id = 0;
            if (ParseQueueName(e.name(), &id))
            {
                if (id < min_id) min_id = id;
                if (id > max_id) max_id = id;
                count++;
            }
        }
        e.close();
    }
    dir.close();
    if (count > 0) { g_queue_head = min_id; g_queue_tail = max_id + 1; }
    else           { g_queue_head = 1;      g_queue_tail = 1; }
    return count;
}

static bool Envisoft_Validate(const char *buf, size_t len)
{
    if (!buf || len < ENVISOFT_MIN_LEN || len > ENVISOFT_MAX_LEN) return false;
    if (strncmp(buf, STATION_ID "\r\n", 6) != 0) return false;
    if (strstr(buf, "TCP_REG0\t") == NULL || strstr(buf, "RTU_REG2\t") == NULL) return false;
    return (buf[len - 2] == '\r' && buf[len - 1] == '\n');
}

static int Envisoft_Build(const GatewayData_t *d, const char *ts, char *out, size_t sz)
{
    uint8_t ts_tcp = d->tcp_valid ? ENV_STATUS_NORMAL : ENV_STATUS_SENSOR_ERROR;
    uint8_t ts_rtu = d->rtu_valid ? ENV_STATUS_NORMAL : ENV_STATUS_SENSOR_ERROR;
    int len = snprintf(
        out, sz,
        STATION_ID "\r\n%s\r\n"
        "TCP_REG0\t%u\t%02u\r\n"
        "TCP_REG1\t%u\t%02u\r\n"
        "TCP_REG2\t%u\t%02u\r\n"
        "RTU_REG0\t%u\t%02u\r\n"
        "RTU_REG1\t%u\t%02u\r\n"
        "RTU_REG2\t%u\t%02u\r\n",
        ts,
        d->tcp_registers[0], ts_tcp, d->tcp_registers[1], ts_tcp, d->tcp_registers[2], ts_tcp,
        d->rtu_registers[0], ts_rtu, d->rtu_registers[1], ts_rtu, d->rtu_registers[2], ts_rtu
    );
    return (len > 0 && (size_t)len < sz) ? len : -1;
}

static bool SDQueue_Push(const char *payload, size_t len)
{
    if (!g_sd_ready && !SD_Recover("push")) return false;
    while ((g_queue_tail - g_queue_head) >= QUEUE_MAX_FILES)
    {
        char oldp[32];
        snprintf(oldp, sizeof(oldp), "%s/Q%06lu.TXT", QUEUE_DIR, (unsigned long)g_queue_head);
        SD.remove(oldp);
        g_queue_head++;
    }
    char path[32];
    snprintf(path, sizeof(path), "%s/Q%06lu.TXT", QUEUE_DIR, (unsigned long)g_queue_tail);
    for (int att = 0; att < 2; att++)
    {
        if (SD.exists(path)) SD.remove(path);
        File f = SD.open(path, FILE_WRITE);
        if (f)
        {
            size_t w = f.write((const uint8_t *)payload, len);
            f.flush(); f.close();
            if (w == len)
            {
                Serial.print("[SD] STORE OK -> "); Serial.print(path);
                Serial.print(" ("); Serial.print(w); Serial.println(" bytes)");
                g_queue_tail++;
                g_sd_stored_count++;
                return true;
            }
        }
        if (att == 0 && !SD_Recover("write_fail")) break;
    }
    Serial.println("[SD] STORE FAIL!");
    return false;
}

/* Day bu tuan tu FIFO tu /QUEUE tren the SD len HTTP Server */
static void SDQueue_FlushToServer(uint8_t max_per_cycle)
{
    if (!g_sd_ready || !W5500_IsLinkUp()) return;
    uint8_t sent = 0;

    while (g_queue_head < g_queue_tail && sent < max_per_cycle)
    {
        char path[32];
        snprintf(path, sizeof(path), "%s/Q%06lu.TXT", QUEUE_DIR, (unsigned long)g_queue_head);
        if (!SD.exists(path))
        {
            g_queue_head++; /* anti-deadlock */
            continue;
        }
        File f = SD.open(path, FILE_READ);
        if (!f)
        {
            if (!SD_Recover("flush_open")) break;
            continue;
        }
        char buf[384];
        size_t idx = 0;
        while (f.available() && idx < sizeof(buf) - 1) buf[idx++] = (char)f.read();
        buf[idx] = '\0';
        f.close();

        if (!Envisoft_Validate(buf, idx))
        {
            Serial.print("[SD] WARN: Bo qua file hong "); Serial.println(path);
            SD.remove(path);
            g_queue_head++;
            continue;
        }

        char fname[48];
        snprintf(fname, sizeof(fname), "ST01_QUEUE_%06lu.txt", (unsigned long)g_queue_head);
        if (HTTP_UploadPayload(buf, fname))
        {
            SD.remove(path);
            Serial.print("[FORWARD] PASS <- "); Serial.print(path);
            Serial.println(" -> HTTP 200 OK (Da xoa khoi SD)");
            g_queue_head++;
            g_sd_forwarded_count++;
            sent++;
        }
        else
        {
            Serial.println("[FORWARD] Tam dung (Server chua san sang), giu nguyen file tren SD.");
            break;
        }
    }
}

/* =========================================================================
 * 6B. DRIVER MODBUS RTU MASTER TREN USART2 (PA2=TX, PA3=RX, 9600 8N1)
 * ========================================================================= */
static uint16_t ModbusRTU_CRC16(const uint8_t *buf, uint16_t len)
{
    uint16_t crc = 0xFFFFU;
    for (uint16_t pos = 0; pos < len; pos++)
    {
        crc ^= (uint16_t)buf[pos];
        for (int i = 0; i < 8; i++)
        {
            if (crc & 0x0001U) crc = (uint16_t)((crc >> 1) ^ 0xA001U);
            else               crc >>= 1;
        }
    }
    return crc;
}

static bool ModbusRTU_Read3Regs(uint16_t out_regs[3])
{
    uint8_t req[8];
    req[0] = RTU_SLAVE_ID;
    req[1] = 0x03U; /* Function Code 03: Read Holding Registers */
    req[2] = (uint8_t)(RTU_START_ADDR >> 8);
    req[3] = (uint8_t)(RTU_START_ADDR & 0xFFU);
    req[4] = (uint8_t)(RTU_REG_QTY >> 8);
    req[5] = (uint8_t)(RTU_REG_QTY & 0xFFU);
    uint16_t crc = ModbusRTU_CRC16(req, 6);
    req[6] = (uint8_t)(crc & 0xFFU);
    req[7] = (uint8_t)(crc >> 8);

    const uint8_t expected_len = 5U + (uint8_t)(RTU_REG_QTY * 2U); /* 11 bytes */

    for (int attempt = 0; attempt < 2; attempt++)
    {
        while (RS485Serial.available()) { (void)RS485Serial.read(); }

        RS485Serial.write(req, sizeof(req));
        RS485Serial.flush();

        uint8_t rx[32];
        uint8_t idx = 0;
        uint32_t t0 = millis();
        uint32_t last_rx = t0;

        while ((millis() - t0) < 400UL)
        {
            while (RS485Serial.available() && idx < sizeof(rx))
            {
                rx[idx++] = (uint8_t)RS485Serial.read();
                last_rx = millis();
            }
            if (idx >= expected_len && (millis() - last_rx) >= 10UL)
            {
                break;
            }
            delay(2);
        }

        /* Tim frame hop le [ID=1, FC=03, ByteCount=10, ..., CRCLo, CRCHi] */
        for (uint8_t start = 0; (uint8_t)(start + expected_len) <= idx; start++)
        {
            if (rx[start] == RTU_SLAVE_ID &&
                rx[start + 1] == 0x03U &&
                rx[start + 2] == (uint8_t)(RTU_REG_QTY * 2U))
            {
                uint16_t calc = ModbusRTU_CRC16(&rx[start], expected_len - 2U);
                uint16_t recv = (uint16_t)rx[start + expected_len - 2U] |
                                ((uint16_t)rx[start + expected_len - 1U] << 8);
                if (calc == recv)
                {
                    out_regs[0] = (uint16_t)(((uint16_t)rx[start + 3] << 8) | rx[start + 4]);
                    out_regs[1] = (uint16_t)(((uint16_t)rx[start + 5] << 8) | rx[start + 6]);
                    out_regs[2] = (uint16_t)(((uint16_t)rx[start + 7] << 8) | rx[start + 8]);
                    /* Reg 3..4 chua 4 byte Server IPv4 tu GUI -> tu dong thich nghi IP! */
                    uint8_t ip0 = rx[start + 9];
                    uint8_t ip1 = rx[start + 10];
                    uint8_t ip2 = rx[start + 11];
                    uint8_t ip3 = rx[start + 12];
                    if (ip0 != 0U)
                    {
                        Net_AdaptToServerIP(ip0, ip1, ip2, ip3);
                    }
                    return true;
                }
            }
        }
        delay(20);
    }
    return false;
}

/* =========================================================================
 * 7. CHU KY VAN HANH LIVE: DOC TCP + RTU -> UPLOAD HTTP -> STORE / FORWARD SD
 * ========================================================================= */
static void RunLiveGatewayCycle(void)
{
    GatewayData_t data;
    data.tcp_registers[0] = 0; data.tcp_registers[1] = 0; data.tcp_registers[2] = 0;
    data.rtu_registers[0] = 0; data.rtu_registers[1] = 0; data.rtu_registers[2] = 0;

    /* Doc Modbus RTU TRUOC de nhan IP Server moi tu GUI (neu co) roi moi noi TCP/HTTP */
    data.rtu_valid = ModbusRTU_Read3Regs(data.rtu_registers) ? 1 : 0;

    bool link = W5500_IsLinkUp();
    data.tcp_valid = (link && ModbusTCP_Read3Regs(data.tcp_registers)) ? 1 : 0;

    char ts[24], fname[48];
    Clock_GetNow(ts, sizeof(ts), fname, sizeof(fname));
    int len = Envisoft_Build(&data, ts, g_payload, sizeof(g_payload));
    if (len <= 0) return;

    Serial.println("\r\n------------------------------------------------");
    Serial.print("[CYCLE] Time="); Serial.print(ts);
    Serial.print(" | PHY="); Serial.print(link ? "UP" : "DOWN");
    Serial.print(" | TCP=");
    if (data.tcp_valid)
    {
        Serial.print("["); Serial.print(data.tcp_registers[0]);
        Serial.print(","); Serial.print(data.tcp_registers[1]);
        Serial.print(","); Serial.print(data.tcp_registers[2]); Serial.print("]");
    }
    else
    {
        Serial.print("OFFLINE(02)");
    }
    Serial.print(" | RTU=");
    if (data.rtu_valid)
    {
        Serial.print("["); Serial.print(data.rtu_registers[0]);
        Serial.print(","); Serial.print(data.rtu_registers[1]);
        Serial.print(","); Serial.print(data.rtu_registers[2]); Serial.println("]");
    }
    else
    {
        Serial.println("OFFLINE(02)");
    }

    if (link && HTTP_UploadPayload(g_payload, fname))
    {
        g_http_ok_count++;
        Serial.print("[HTTP] UPLOAD PASS ("); Serial.print(len);
        Serial.print(" B) -> "); Serial.println(fname);
        if (g_queue_head < g_queue_tail)
        {
            Serial.print("[FORWARD] Phat hien ");
            Serial.print(g_queue_tail - g_queue_head);
            Serial.println(" file ton trong /QUEUE -> Dang day bu len Server...");
            SDQueue_FlushToServer(10);
        }
    }
    else
    {
        Serial.println("[NET] Mat mang / Server tat -> Chuyen sang STORE vao microSD!");
        SDQueue_Push(g_payload, (size_t)len);
    }
}

static void PrintStatus(void)
{
    Serial.println("\r\n================ TRANG THAI v3.1 FULL (TCP+RTU+SD) ================");
    Serial.print("W5500 (SPI1): "); Serial.print(g_w5500_ready ? "OK" : "FAIL");
    Serial.print(" | PHY Link: "); Serial.println(W5500_IsLinkUp() ? "UP (Co cap LAN)" : "DOWN (Rut cap LAN)");
    Serial.print("microSD V474 (SPI2): "); Serial.print(g_sd_ready ? "OK" : "FAIL");
    Serial.print(" | Pending in /QUEUE: "); Serial.println((g_queue_tail > g_queue_head) ? (g_queue_tail - g_queue_head) : 0);
    Serial.println("Modbus RTU (USART2): PA2(TX)/PA3(RX) @ 9600 8N1 | SlaveID=1");
    Serial.print("Thong ke: HTTP_OK="); Serial.print(g_http_ok_count);
    Serial.print(" | SD_Stored="); Serial.print(g_sd_stored_count);
    Serial.print(" | SD_Forwarded="); Serial.print(g_sd_forwarded_count);
    Serial.print(" | Auto10s="); Serial.println(g_auto_mode ? "ON" : "OFF");
    Serial.println("Lenh: [u] Chay ngay | [k] Test RTU | [f] Day bu SD | [n] W5500 | [m] Auto | [r] Recover SD | [i] Info");
    Serial.println("===================================================================");
}

void setup()
{
    Serial.begin(DEBUG_BAUDRATE);
    uint32_t t0 = millis();
    while (!Serial && (millis() - t0 < 3000)) { ; }

    Serial.println("\r\n\r\n========================================================");
    Serial.println("  ENVISOFT GATEWAY v3.1 FULL (W5500 + SD + MODBUS RTU)  ");
    Serial.println("========================================================");

    /* 0. Khoi tao Modbus RTU Master tren USART2 (PA2=TX, PA3=RX, 9600 8N1) */
    RS485Serial.begin(RTU_BAUDRATE);
    Serial.println("[RTU] USART2 INIT OK (PA2=TX, PA3=RX, 9600 8N1, SlaveID=1)");

    /* 1. Khoi tao microSD V474 tren SPI2 TRUOC (B10/B14/B15, CS=B12)
     *    de global SPI chuyen han sang SPI2, khong anh huong SPI1 cua W5500 */
    if (SD_InitLowLevel())
    {
        g_sd_ready = true;
        uint32_t pending = SDQueue_ScanExisting();
        Serial.print("[SD] INIT OK (SPI2 4 MHz: B10/B14/B15/B12) | Pending in /QUEUE: ");
        Serial.println(pending);
    }
    else
    {
        Serial.println("[SD] INIT FAIL (Kiem tra B10/B14/B15/B12 & nguon 5V vao V474)");
    }

    /* 2. Khoi tao W5500 tren SPI1 (A5/A6/A7, CS=B0, RST=A8, INT=B13) */
    if (W5500_Init()) Serial.println("[W5500] INIT OK (SPI1: A5/A6/A7/B0/A8/B13 | IP: 192.168.137.2)");
    else              Serial.println("[W5500] INIT FAIL (Kiem tra A5/A6/A7/B0/A8 & nguon 3.3V/5V)");

    PrintStatus();
    g_last_cycle_ms = millis() - AUTO_CYCLE_PERIOD_MS + 2000UL; /* chay chu ky dau sau 2s */
}

void loop()
{
    if (Serial.available())
    {
        char cmd = (char)Serial.read();
        if      (cmd == 'u' || cmd == 'U') { RunLiveGatewayCycle(); g_last_cycle_ms = millis(); }
        else if (cmd == 'k' || cmd == 'K')
        {
            uint16_t regs[3] = {0, 0, 0};
            if (ModbusRTU_Read3Regs(regs))
            {
                Serial.print("[RTU] READ PASS -> [");
                Serial.print(regs[0]); Serial.print(",");
                Serial.print(regs[1]); Serial.print(",");
                Serial.print(regs[2]); Serial.println("]");
            }
            else
            {
                Serial.println("[RTU] READ TIMEOUT/FAIL (Kiem tra PA2/PA3, A/B, 9600 8N1, SlaveID=1)");
            }
        }
        else if (cmd == 'f' || cmd == 'F') { SDQueue_FlushToServer(20); }
        else if (cmd == 'm' || cmd == 'M') { g_auto_mode = !g_auto_mode; PrintStatus(); }
        else if (cmd == 'n' || cmd == 'N') { W5500_Init(); PrintStatus(); }
        else if (cmd == 'r' || cmd == 'R') { SD_Recover("manual"); PrintStatus(); }
        else if (cmd == 'i' || cmd == 'I') { PrintStatus(); }
    }

    if (g_auto_mode && (millis() - g_last_cycle_ms >= AUTO_CYCLE_PERIOD_MS))
    {
        g_last_cycle_ms = millis();
        RunLiveGatewayCycle();
    }
}
