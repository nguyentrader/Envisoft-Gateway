/*
 * htttp_post_task.c
 *
 *  Created on: 13 Dec 2026
 *      Author: LE TRAN NGUYEN
 */


/*
 * htttp_post_task.c
 *
 * Created on: 13 Dec 2026
 * Author: LE TRAN NGUYEN
 */

#include "main.h"
#include "cmsis_os2.h"
#include "w5500.h"
#include "htttp_post_task.h"
#include "gateway_data.h"
#include "rtc_user.h"

#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* =========================================================
 * HTTP SERVER CONFIGURATION
 * ========================================================= */

#define HTTP_SERVER_IP          {192, 168, 137, 1}
#define HTTP_SERVER_HOST        "192.168.137.1:8080"
#define HTTP_SERVER_PORT        8080
#define HTTP_SERVER_PATH        "/upload"

#define STATION_ID              "ST01"

#define HTTP_UPLOAD_PERIOD_MS   10000U

#define HTTP_TX_BUFFER_SIZE     768U
#define HTTP_RX_BUFFER_SIZE     512U
#define HTTP_PAYLOAD_SIZE       384U

#define HTTP_SOCKET_ESTABLISHED 0x17

/* =========================================================
 * ENVISOFT STATUS CODES
 * ========================================================= */

#define ENV_STATUS_NORMAL       0U
#define ENV_STATUS_CALIBRATING  1U
#define ENV_STATUS_SENSOR_ERROR 2U
#define ENV_STATUS_WARNING      3U

/* =========================================================
 * BUFFERS
 * ========================================================= */

static const uint8_t server_ip[4] = HTTP_SERVER_IP;

static char http_tx_buffer[HTTP_TX_BUFFER_SIZE];
static char http_payload[HTTP_PAYLOAD_SIZE];
static uint8_t http_rx_buffer[HTTP_RX_BUFFER_SIZE];

/* =========================================================
 * DATE/TIME FUNCTIONS
 * ========================================================= */

static uint8_t HTTP_GetMonthNumber(const char *month)
{
    static const char *months[12] =
    {
        "Jan", "Feb", "Mar", "Apr",
        "May", "Jun", "Jul", "Aug",
        "Sep", "Oct", "Nov", "Dec"
    };

    for (uint8_t i = 0; i < 12U; i++)
    {
        if (strncmp(month, months[i], 3U) == 0)
        {
            return (uint8_t)(i + 1U);
        }
    }

    return 0U;
}

static uint8_t HTTP_DaysInMonth(uint16_t year, uint8_t month)
{
    static const uint8_t days[12] =
    {
        31, 28, 31, 30, 31, 30,
        31, 31, 30, 31, 30, 31
    };

    if (month < 1U || month > 12U)
    {
        return 0U;
    }

    if (month == 2U)
    {
        uint8_t leap =
            ((year % 4U == 0U && year % 100U != 0U) ||
             (year % 400U == 0U));

        return leap ? 29U : 28U;
    }

    return days[month - 1U];
}

/* =========================================================
 * PARSE TWO DIGITS
 * ========================================================= */

static uint8_t HTTP_ParseDigit(const char *p)
{
    if (p[0] < '0' || p[0] > '9' ||
        p[1] < '0' || p[1] > '9')
    {
        return 0xFFU;
    }

    return (uint8_t)(
        (p[0] - '0') * 10 +
        (p[1] - '0')
    );
}

/* =========================================================
 * RTC SYNCHRONIZATION FROM HTTP DATE
 *
 * HTTP Date:
 * Sun, 13 Dec 2026 15:32:06 GMT
 *
 * RTC stores Vietnam local time (UTC+7).
 * ========================================================= */

static HAL_StatusTypeDef HTTP_SyncRTCFromResponse(
    const char *response)
{
    const char *date_header;

    RTC_UserDateTime_t datetime;

    uint8_t day;
    uint8_t month;
    uint16_t year;

    uint8_t hour;
    uint8_t minute;
    uint8_t second;

    uint32_t seconds_of_day;

    if (response == NULL)
    {
        return HAL_ERROR;
    }

    date_header = strstr(response, "Date: ");

    if (date_header == NULL)
    {
        printf("[RTC] HTTP Date header not found\r\n");
        return HAL_ERROR;
    }

    date_header += 6;

    /*
     * Expected format:
     * Sun, 13 Dec 2026 15:32:06 GMT
     */

    if (strlen(date_header) < 29U)
    {
        printf("[RTC] Invalid HTTP Date length\r\n");
        return HAL_ERROR;
    }

    day = HTTP_ParseDigit(&date_header[5]);

    month = HTTP_GetMonthNumber(&date_header[8]);

    /*
     * Validate year digits.
     */

    for (uint8_t i = 12U; i <= 15U; i++)
    {
        if (date_header[i] < '0' || date_header[i] > '9')
        {
            printf("[RTC] Invalid HTTP year\r\n");
            return HAL_ERROR;
        }
    }

    year = (uint16_t)(
        (date_header[12] - '0') * 1000 +
        (date_header[13] - '0') * 100 +
        (date_header[14] - '0') * 10 +
        (date_header[15] - '0')
    );

    hour = HTTP_ParseDigit(&date_header[17]);
    minute = HTTP_ParseDigit(&date_header[20]);
    second = HTTP_ParseDigit(&date_header[23]);

    if (day == 0xFFU ||
        hour == 0xFFU ||
        minute == 0xFFU ||
        second == 0xFFU ||
        month == 0U)
    {
        printf("[RTC] HTTP Date parsing failed\r\n");
        return HAL_ERROR;
    }

    if (year < 2000U ||
        year > 2099U ||
        day == 0U ||
        day > HTTP_DaysInMonth(year, month) ||
        hour > 23U ||
        minute > 59U ||
        second > 59U)
    {
        printf("[RTC] HTTP Date value invalid\r\n");
        return HAL_ERROR;
    }

    /*
     * Convert UTC to UTC+7.
     */

    seconds_of_day =
        (uint32_t)hour * 3600U +
        (uint32_t)minute * 60U +
        second +
        (7U * 3600U);

    if (seconds_of_day >= 86400U)
    {
        seconds_of_day -= 86400U;

        day++;

        if (day > HTTP_DaysInMonth(year, month))
        {
            day = 1U;
            month++;

            if (month > 12U)
            {
                month = 1U;
                year++;
            }
        }
    }

    if (year > 2099U)
    {
        printf("[RTC] Converted year out of range\r\n");
        return HAL_ERROR;
    }

    datetime.year = year;
    datetime.month = month;
    datetime.day = day;

    datetime.hour = (uint8_t)(seconds_of_day / 3600U);

    datetime.minute = (uint8_t)(
        (seconds_of_day % 3600U) / 60U
    );

    datetime.second = (uint8_t)(seconds_of_day % 60U);

    if (RTC_User_SetDateTime(&datetime) != HAL_OK)
    {
        printf("[RTC] Failed to set RTC\r\n");
        return HAL_ERROR;
    }

    printf(
        "[RTC] Time synchronized: "
        "%04u-%02u-%02u %02u:%02u:%02u (UTC+7)\r\n",

        (unsigned int)datetime.year,
        (unsigned int)datetime.month,
        (unsigned int)datetime.day,
        (unsigned int)datetime.hour,
        (unsigned int)datetime.minute,
        (unsigned int)datetime.second
    );

    return HAL_OK;
}

/* =========================================================
 * GET TIMESTAMP
 *
 * Priority:
 * 1. Hardware RTC
 * 2. Firmware build time + HAL_GetTick()
 *
 * Build time is only a temporary fallback.
 * ========================================================= */

static HAL_StatusTypeDef HTTP_GetTimestamp(
    char *date_time,
    uint32_t size,
    uint16_t *year_out,
    uint8_t *month_out,
    uint8_t *day_out,
    uint8_t *hour_out,
    uint8_t *minute_out,
    uint8_t *second_out)
{
    const char *build_date = __DATE__;
    const char *build_time = __TIME__;

    uint16_t year;
    uint8_t month;
    uint8_t day;

    uint8_t hour;
    uint8_t minute;
    uint8_t second;

    uint32_t elapsed_seconds;
    uint32_t seconds_of_day;

    if (date_time == NULL || size == 0U)
    {
        return HAL_ERROR;
    }

    /*
     * Prefer hardware RTC.
     */

    RTC_UserDateTime_t rtc_time;

    if (RTC_User_IsValid() &&
        RTC_User_GetDateTime(&rtc_time) == HAL_OK)
    {
        if (snprintf(
                date_time,
                size,
                "%04u-%02u-%02u %02u:%02u:%02u",
                (unsigned int)rtc_time.year,
                (unsigned int)rtc_time.month,
                (unsigned int)rtc_time.day,
                (unsigned int)rtc_time.hour,
                (unsigned int)rtc_time.minute,
                (unsigned int)rtc_time.second
            ) >= (int)size)
        {
            return HAL_ERROR;
        }

        if (year_out != NULL)   *year_out = rtc_time.year;
        if (month_out != NULL)  *month_out = rtc_time.month;
        if (day_out != NULL)    *day_out = rtc_time.day;
        if (hour_out != NULL)   *hour_out = rtc_time.hour;
        if (minute_out != NULL) *minute_out = rtc_time.minute;
        if (second_out != NULL) *second_out = rtc_time.second;

        return HAL_OK;
    }

    /*
     * RTC not configured.
     * Use firmware build time temporarily.
     */

    printf("[RTC] Using firmware build time temporarily\r\n");

    month = HTTP_GetMonthNumber(build_date);

    if (month == 0U)
    {
        return HAL_ERROR;
    }

    if (build_date[4] == ' ')
    {
        day = (uint8_t)(build_date[5] - '0');
    }
    else
    {
        day = (uint8_t)(
            (build_date[4] - '0') * 10 +
            (build_date[5] - '0')
        );
    }

    year = (uint16_t)(
        (build_date[7] - '0') * 1000 +
        (build_date[8] - '0') * 100 +
        (build_date[9] - '0') * 10 +
        (build_date[10] - '0')
    );

    hour = (uint8_t)(
        (build_time[0] - '0') * 10 +
        (build_time[1] - '0')
    );

    minute = (uint8_t)(
        (build_time[3] - '0') * 10 +
        (build_time[4] - '0')
    );

    second = (uint8_t)(
        (build_time[6] - '0') * 10 +
        (build_time[7] - '0')
    );

    if (day == 0U ||
        day > HTTP_DaysInMonth(year, month) ||
        hour > 23U ||
        minute > 59U ||
        second > 59U)
    {
        return HAL_ERROR;
    }

    elapsed_seconds = HAL_GetTick() / 1000U;

    seconds_of_day =
        (uint32_t)hour * 3600U +
        (uint32_t)minute * 60U +
        second +
        elapsed_seconds;

    while (seconds_of_day >= 86400U)
    {
        seconds_of_day -= 86400U;

        day++;

        if (day > HTTP_DaysInMonth(year, month))
        {
            day = 1U;
            month++;

            if (month > 12U)
            {
                month = 1U;
                year++;
            }
        }
    }

    hour = (uint8_t)(seconds_of_day / 3600U);

    minute = (uint8_t)(
        (seconds_of_day % 3600U) / 60U
    );

    second = (uint8_t)(seconds_of_day % 60U);

    if (snprintf(
            date_time,
            size,
            "%04u-%02u-%02u %02u:%02u:%02u",
            (unsigned int)year,
            (unsigned int)month,
            (unsigned int)day,
            (unsigned int)hour,
            (unsigned int)minute,
            (unsigned int)second
        ) >= (int)size)
    {
        return HAL_ERROR;
    }

    if (year_out != NULL)   *year_out = year;
    if (month_out != NULL)  *month_out = month;
    if (day_out != NULL)    *day_out = day;
    if (hour_out != NULL)   *hour_out = hour;
    if (minute_out != NULL) *minute_out = minute;
    if (second_out != NULL) *second_out = second;

    return HAL_OK;
}

/* =========================================================
 * BUILD ENVISOFT TXT FILE
 *
 * Filename:
 * ST01_YYYYMMDD_HHMMSS.txt
 *
 * Content:
 * STATION_ID
 * YYYY-MM-DD HH:MM:SS
 * PARAMETER_CODE<TAB>VALUE<TAB>STATUS
 * ========================================================= */

static HAL_StatusTypeDef HTTP_BuildPayload(
    const GatewayData_t *data,
    char *payload,
    uint32_t payload_size,
    char *filename,
    uint32_t filename_size)
{
    char timestamp[24];

    uint16_t year;
    uint8_t month;
    uint8_t day;

    uint8_t hour;
    uint8_t minute;
    uint8_t second;

    int length;

    uint8_t tcp_status;
    uint8_t rtu_status;

    if (data == NULL ||
        payload == NULL ||
        filename == NULL ||
        payload_size == 0U ||
        filename_size == 0U)
    {
        return HAL_ERROR;
    }

    if (HTTP_GetTimestamp(
            timestamp,
            sizeof(timestamp),
            &year,
            &month,
            &day,
            &hour,
            &minute,
            &second
        ) != HAL_OK)
    {
        return HAL_ERROR;
    }

    length = snprintf(
        filename,
        filename_size,
        "%s_%04u%02u%02u_%02u%02u%02u.txt",
        STATION_ID,
        (unsigned int)year,
        (unsigned int)month,
        (unsigned int)day,
        (unsigned int)hour,
        (unsigned int)minute,
        (unsigned int)second
    );

    if (length <= 0 || (uint32_t)length >= filename_size)
    {
        return HAL_ERROR;
    }

    tcp_status = data->tcp_valid
               ? ENV_STATUS_NORMAL
               : ENV_STATUS_SENSOR_ERROR;

    rtu_status = data->rtu_valid
               ? ENV_STATUS_NORMAL
               : ENV_STATUS_SENSOR_ERROR;

    length = snprintf(
        payload,
        payload_size,

        STATION_ID "\r\n"
        "%s\r\n"

        "TCP_REG0\t%u\t%02u\r\n"
        "TCP_REG1\t%u\t%02u\r\n"
        "TCP_REG2\t%u\t%02u\r\n"

        "RTU_REG0\t%u\t%02u\r\n"
        "RTU_REG1\t%u\t%02u\r\n"
        "RTU_REG2\t%u\t%02u\r\n",

        timestamp,

        (unsigned int)data->tcp_registers[0],
        (unsigned int)tcp_status,

        (unsigned int)data->tcp_registers[1],
        (unsigned int)tcp_status,

        (unsigned int)data->tcp_registers[2],
        (unsigned int)tcp_status,

        (unsigned int)data->rtu_registers[0],
        (unsigned int)rtu_status,

        (unsigned int)data->rtu_registers[1],
        (unsigned int)rtu_status,

        (unsigned int)data->rtu_registers[2],
        (unsigned int)rtu_status
    );

    if (length <= 0 || (uint32_t)length >= payload_size)
    {
        return HAL_ERROR;
    }

    return HAL_OK;
}

/* =========================================================
 * HTTP POST
 * ========================================================= */

static HAL_StatusTypeDef HTTP_Upload(
    const char *payload,
    const char *filename)
{
    int request_length;

    uint16_t rx_length = 0U;
    uint16_t payload_length;

    HAL_StatusTypeDef status;

    uint8_t socket_status;

    if (payload == NULL || filename == NULL)
    {
        return HAL_ERROR;
    }

    payload_length = (uint16_t)strlen(payload);

    /*
     * Build HTTP request.
     */

    request_length = snprintf(
        http_tx_buffer,
        sizeof(http_tx_buffer),

        "POST %s HTTP/1.1\r\n"
        "Host: " HTTP_SERVER_HOST "\r\n"
        "Content-Type: text/plain; charset=utf-8\r\n"
        "Content-Length: %u\r\n"
        "X-Filename: %s\r\n"
        "Connection: close\r\n"
        "\r\n"
        "%s",

        HTTP_SERVER_PATH,
        (unsigned int)payload_length,
        filename,
        payload
    );

    if (request_length <= 0 ||
        request_length >= (int)sizeof(http_tx_buffer))
    {
        printf("[HTTP] Request buffer overflow\r\n");
        return HAL_ERROR;
    }

    /*
     * Lock W5500 during complete Socket 1 transaction.
     */

    GatewayW5500_Lock();

    W5500_Socket1_Close();

    status = W5500_Socket1_Connect(
        server_ip,
        HTTP_SERVER_PORT
    );

    if (status != HAL_OK)
    {
        printf("[HTTP] TCP connect failed\r\n");

        W5500_Socket1_Close();
        GatewayW5500_Unlock();

        return HAL_ERROR;
    }

    socket_status = W5500_Socket1_GetStatus();

    if (socket_status != HTTP_SOCKET_ESTABLISHED)
    {
        printf(
            "[HTTP] Socket not established: 0x%02X\r\n",
            socket_status
        );

        W5500_Socket1_Close();
        GatewayW5500_Unlock();

        return HAL_ERROR;
    }

    /*
     * Send HTTP POST.
     */

    status = W5500_Socket1_Send(
        (const uint8_t *)http_tx_buffer,
        (uint16_t)request_length
    );

    if (status != HAL_OK)
    {
        printf("[HTTP] Send failed\r\n");

        W5500_Socket1_Close();
        GatewayW5500_Unlock();

        return HAL_ERROR;
    }

    /*
     * Receive HTTP response.
     */

    status = W5500_Socket1_Receive(
        http_rx_buffer,
        sizeof(http_rx_buffer) - 1U,
        &rx_length,
        5000U
    );

    if (status != HAL_OK || rx_length == 0U)
    {
        printf("[HTTP] Receive response failed\r\n");

        W5500_Socket1_Close();
        GatewayW5500_Unlock();

        return HAL_ERROR;
    }

    http_rx_buffer[rx_length] = '\0';

    printf(
        "[HTTP] Response:\r\n%s\r\n",
        (char *)http_rx_buffer
    );

    /*
     * Check HTTP status.
     */

    if (strstr((char *)http_rx_buffer, "200 OK") == NULL)
    {
        printf("[HTTP] Server did not return 200 OK\r\n");

        W5500_Socket1_Close();
        GatewayW5500_Unlock();

        return HAL_ERROR;
    }

    /*
     * Close socket and release mutex before RTC update.
     */

    W5500_Socket1_Close();

    GatewayW5500_Unlock();

    /*
     * Synchronize RTC using HTTP Date.
     */

    if (HTTP_SyncRTCFromResponse(
            (const char *)http_rx_buffer) == HAL_OK)
    {
        printf("[HTTP] RTC synchronization successful\r\n");
    }
    else
    {
        printf("[HTTP] RTC synchronization skipped\r\n");
    }

    return HAL_OK;
}

/* =========================================================
 * HTTP POST TASK
 * ========================================================= */

void HTTP_PostTask(void *argument)
{
    (void)argument;

    GatewayData_t snapshot;

    char filename[64];

    printf("\r\n");
    printf("====================================\r\n");
    printf("       ENVISOFT HTTP POST TASK      \r\n");
    printf("====================================\r\n");

    for (;;)
    {
        GatewayData_GetSnapshot(&snapshot);

        if (!snapshot.tcp_valid || !snapshot.rtu_valid)
        {
            printf(
                "[HTTP] Warning: some Modbus data is invalid\r\n"
            );
        }

        if (HTTP_BuildPayload(
                &snapshot,
                http_payload,
                sizeof(http_payload),
                filename,
                sizeof(filename)
            ) != HAL_OK)
        {
            printf("[HTTP] Build Envisoft payload failed\r\n");
        }
        else
        {
            printf("\r\n");
            printf("[HTTP] Uploading: %s\r\n", filename);

            printf("[HTTP] Envisoft payload:\r\n");
            printf("%s", http_payload);

            if (HTTP_Upload(http_payload, filename) == HAL_OK)
            {
                printf("[HTTP] Upload PASS\r\n");
            }
            else
            {
                printf("[HTTP] Upload FAIL\r\n");
            }
        }

        osDelay(HTTP_UPLOAD_PERIOD_MS);
    }
}
