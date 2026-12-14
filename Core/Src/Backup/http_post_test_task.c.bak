/*
 * http_post_test_task.c
 *
 *  Created on: 30 Nov 2026
 *      Author: LE TRAN NGUYEN
 */

#include "main.h"
#include "cmsis_os2.h"
#include "w5500.h"
#include "http_post_test_task.h"
#include "gateway_data.h"

#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* HTTP server */
#define HTTP_SERVER_IP          {192, 168, 10, 1}
#define HTTP_SERVER_PORT        8080
#define HTTP_SERVER_PATH        "/upload"

/* Station */
#define STATION_ID              "ST01"

/* Upload interval */
#define HTTP_UPLOAD_PERIOD_MS   10000

/* Buffers */
#define HTTP_TX_BUFFER_SIZE     768
#define HTTP_RX_BUFFER_SIZE     512
#define HTTP_PAYLOAD_SIZE       384

#define HTTP_SOCKET_ESTABLISHED 0x17

static const uint8_t server_ip[4] = HTTP_SERVER_IP;

static char http_tx_buffer[HTTP_TX_BUFFER_SIZE];
static char http_payload[HTTP_PAYLOAD_SIZE];
static uint8_t http_rx_buffer[HTTP_RX_BUFFER_SIZE];

/* ---------------------------------------------------------
 * Timestamp based on build time + HAL_GetTick()
 * --------------------------------------------------------- */

static uint8_t HTTP_GetMonthNumber(const char *month)
{
    static const char *months[] =
    {
        "Jan", "Feb", "Mar", "Apr",
        "May", "Jun", "Jul", "Aug",
        "Sep", "Oct", "Nov", "Dec"
    };

    for (uint8_t i = 0; i < 12; i++)
    {
        if (strncmp(month, months[i], 3) == 0)
            return i + 1;
    }

    return 1;
}

static uint8_t HTTP_DaysInMonth(uint16_t year, uint8_t month)
{
    static const uint8_t days[] =
    {
        31, 28, 31, 30, 31, 30,
        31, 31, 30, 31, 30, 31
    };

    if (month == 2)
    {
        uint8_t leap =
            ((year % 4 == 0 && year % 100 != 0) ||
             (year % 400 == 0));

        return leap ? 29 : 28;
    }

    return days[month - 1];
}

static void HTTP_GetTimestamp(char *date_time,
                              uint32_t size)
{
    char month_text[4];
    uint16_t year;
    uint8_t month;
    uint8_t day;
    uint8_t hour;
    uint8_t minute;
    uint8_t second;

    uint32_t elapsed_seconds = HAL_GetTick() / 1000U;

    sscanf(__DATE__, "%3s %hhu %hu",
           month_text, &day, &year);

    sscanf(__TIME__, "%hhu:%hhu:%hhu",
           &hour, &minute, &second);

    month = HTTP_GetMonthNumber(month_text);

    uint32_t seconds_of_day =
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
            day = 1;
            month++;

            if (month > 12)
            {
                month = 1;
                year++;
            }
        }
    }

    hour = seconds_of_day / 3600U;
    minute = (seconds_of_day % 3600U) / 60U;
    second = seconds_of_day % 60U;

    snprintf(date_time, size,
             "%04u-%02u-%02u %02u:%02u:%02u",
             year, month, day,
             hour, minute, second);
}

/* ---------------------------------------------------------
 * Build TXT payload
 * --------------------------------------------------------- */

static HAL_StatusTypeDef HTTP_BuildPayload(
    const GatewayData_t *data,
    char *payload,
    uint16_t payload_size,
    char *filename,
    uint16_t filename_size)
{
    char timestamp[24];

    int length;

    HTTP_GetTimestamp(timestamp, sizeof(timestamp));

    /*
     * Timestamp format:
     * YYYY-MM-DD HH:MM:SS
     */

    snprintf(filename,
             filename_size,
             "%s_%.4s%.2s%.2s_%.2s%.2s%.2s.txt",
             STATION_ID,
             timestamp,
             timestamp + 5,
             timestamp + 8,
             timestamp + 11,
             timestamp + 14,
             timestamp + 17);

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

        data->tcp_registers[0],
        data->tcp_valid ? 0 : 2,

        data->tcp_registers[1],
        data->tcp_valid ? 0 : 2,

        data->tcp_registers[2],
        data->tcp_valid ? 0 : 2,

        data->rtu_registers[0],
        data->rtu_valid ? 0 : 2,

        data->rtu_registers[1],
        data->rtu_valid ? 0 : 2,

        data->rtu_registers[2],
        data->rtu_valid ? 0 : 2
    );

    if (length <= 0 || length >= payload_size)
        return HAL_ERROR;

    return HAL_OK;
}

/* ---------------------------------------------------------
 * HTTP POST
 * --------------------------------------------------------- */

static HAL_StatusTypeDef HTTP_Upload(
    const char *payload,
    const char *filename)
{
    int request_length;
    uint16_t rx_length = 0;

    HAL_StatusTypeDef status;
    uint8_t socket_status;

    uint16_t payload_length = strlen(payload);

    /* Build HTTP request */
    request_length = snprintf(
        http_tx_buffer,
        sizeof(http_tx_buffer),

        "POST %s HTTP/1.1\r\n"
        "Host: 192.168.10.1:8080\r\n"
        "Content-Type: text/plain; charset=utf-8\r\n"
        "Content-Length: %u\r\n"
        "X-Filename: %s\r\n"
        "Connection: close\r\n"
        "\r\n"
        "%s",

        HTTP_SERVER_PATH,
        payload_length,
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
     * Lock the W5500 for the complete Socket 1 transaction.
     * This prevents Socket 0 and Socket 1 from using SPI
     * simultaneously.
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
        printf("[HTTP] Socket not established: 0x%02X\r\n",
               socket_status);

        W5500_Socket1_Close();
        GatewayW5500_Unlock();
        return HAL_ERROR;
    }

    /* Send POST */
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

    /* Receive HTTP response */
    status = W5500_Socket1_Receive(
        http_rx_buffer,
        sizeof(http_rx_buffer) - 1,
        &rx_length,
        5000
    );

    if (status != HAL_OK || rx_length == 0)
    {
        printf("[HTTP] Receive response failed\r\n");
        W5500_Socket1_Close();
        GatewayW5500_Unlock();
        return HAL_ERROR;
    }

    http_rx_buffer[rx_length] = '\0';

    printf("[HTTP] Response:\r\n%s\r\n", http_rx_buffer);

    if (strstr((char *)http_rx_buffer, "200 OK") == NULL)
    {
        printf("[HTTP] Server did not return 200 OK\r\n");
        W5500_Socket1_Close();
        GatewayW5500_Unlock();
        return HAL_ERROR;
    }

    W5500_Socket1_Close();

    GatewayW5500_Unlock();

    return HAL_OK;
}

/* ---------------------------------------------------------
 * HTTP Upload Task
 * --------------------------------------------------------- */

void HTTP_PostTestTask(void *argument)
{
    (void)argument;

    GatewayData_t snapshot;
    char filename[64];

    printf("\r\n");
    printf("====================================\r\n");
    printf("     HTTP DATA UPLOAD TASK START    \r\n");
    printf("====================================\r\n");

    for (;;)
    {
    	if (!GatewayData_GetSnapshot(&snapshot))
    	{
    	    printf("[HTTP] Cannot get gateway data snapshot\r\n");

    	    osDelay(HTTP_UPLOAD_PERIOD_MS);
    	    continue;
    	}

    	if (!snapshot.tcp_valid || !snapshot.rtu_valid)
    	{
    	    printf("[HTTP] Warning: some Modbus data is invalid\r\n");
    	}

        if (HTTP_BuildPayload(
                &snapshot,
                http_payload,
                sizeof(http_payload),
                filename,
                sizeof(filename)) != HAL_OK)
        {
            printf("[HTTP] Build payload failed\r\n");
        }
        else
        {
            printf("\r\n[HTTP] Uploading: %s\r\n", filename);
            printf("[HTTP] Payload:\r\n%s", http_payload);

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
