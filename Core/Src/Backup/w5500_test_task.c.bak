/*
 * w5500_test_task.c
 *
 *  Created on: 30 Nov 2026
 *      Author: LE TRAN NGUYEN
 */

#include "w5500_test_task.h"
#include "w5500.h"
#include "cmsis_os2.h"
#include "stdio.h"
#include "string.h"
#include "stdint.h"

/* =========================================================
 * TEST CONFIGURATION
 * ========================================================= */

#define TEST_SERVER_IP_0       192
#define TEST_SERVER_IP_1       168
#define TEST_SERVER_IP_2       10
#define TEST_SERVER_IP_3       1

#define TEST_SERVER_PORT       5001U

#define TEST_REPEAT_COUNT      5U

#define TEST_CONNECT_TIMEOUT   5000U
#define TEST_RECEIVE_TIMEOUT   3000U

#define SOCK_CLOSED_VALUE      0x00U
#define SOCK_ESTABLISHED_VALUE 0x17U

/* =========================================================
 * TEST DATA
 * ========================================================= */

static const uint8_t test_tx_data[] =
    "W5500_SOCKET1_RTOS_TEST_123456789";

#define TEST_TX_LENGTH (sizeof(test_tx_data) - 1U)

/* =========================================================
 * TEST STATISTICS
 * ========================================================= */

static uint32_t test_pass_count = 0;
static uint32_t test_fail_count = 0;

static void TestPass(const char *name)
{
    test_pass_count++;

    printf("[PASS] %s\r\n", name);
}

static void TestFail(const char *name, HAL_StatusTypeDef status)
{
    test_fail_count++;

    printf("[FAIL] %s | HAL_STATUS = %d\r\n",
           name,
           (int)status);
}

/* =========================================================
 * SOCKET 1 TEST TASK
 * ========================================================= */

void W5500_TestTask(void *argument)
{
    (void)argument;

    const uint8_t server_ip[4] =
    {
        TEST_SERVER_IP_0,
        TEST_SERVER_IP_1,
        TEST_SERVER_IP_2,
        TEST_SERVER_IP_3
    };

    uint8_t rx_buffer[128];

    uint16_t rx_length = 0;

    HAL_StatusTypeDef result;

    uint8_t socket_status;

    uint32_t i;

    printf("\r\n");
    printf("====================================\r\n");
    printf(" W5500 SOCKET 1 RTOS TEST\r\n");
    printf("====================================\r\n");

    printf("Server: %d.%d.%d.%d:%u\r\n",
           TEST_SERVER_IP_0,
           TEST_SERVER_IP_1,
           TEST_SERVER_IP_2,
           TEST_SERVER_IP_3,
           TEST_SERVER_PORT);

    printf("TX length: %u bytes\r\n",
           (unsigned int)TEST_TX_LENGTH);

    printf("------------------------------------\r\n");

    osDelay(1000U);

    /* =====================================================
     * TC01: CHECK INITIAL SOCKET STATUS
     * ===================================================== */

    printf("\r\n[TC01] Check initial socket status\r\n");

    socket_status = W5500_Socket1_GetStatus();

    printf("Socket1 status = 0x%02X\r\n",
           socket_status);

    if (socket_status == SOCK_CLOSED_VALUE)
    {
        TestPass("TC01 Socket initially CLOSED");
    }
    else
    {
        printf("[WARN] Socket1 was not CLOSED. Closing it...\r\n");

        W5500_Socket1_Close();

        osDelay(100U);

        socket_status = W5500_Socket1_GetStatus();

        if (socket_status == SOCK_CLOSED_VALUE)
        {
            TestPass("TC01 Socket closed after cleanup");
        }
        else
        {
            test_fail_count++;

            printf("[FAIL] TC01 Cannot close Socket1, status=0x%02X\r\n",
                   socket_status);

            goto test_finish;
        }
    }

    /* =====================================================
     * TC02 - TC06: REPEAT TCP TEST
     * ===================================================== */

    for (i = 0; i < TEST_REPEAT_COUNT; i++)
    {
        printf("\r\n");
        printf("====================================\r\n");
        printf(" TEST ROUND %lu/%u\r\n",
               (unsigned long)(i + 1U),
               TEST_REPEAT_COUNT);
        printf("====================================\r\n");

        /* ---------------------------------------------
         * TC02: TCP CONNECT
         * --------------------------------------------- */

        printf("[TC02] TCP connect...\r\n");

        result = W5500_Socket1_Connect(
            server_ip,
            TEST_SERVER_PORT
        );

        if (result != HAL_OK)
        {
            TestFail("TC02 TCP connect", result);

            W5500_Socket1_Close();

            osDelay(500U);

            continue;
        }

        socket_status = W5500_Socket1_GetStatus();

        printf("Socket1 status = 0x%02X\r\n",
               socket_status);

        if (socket_status == SOCK_ESTABLISHED_VALUE)
        {
            TestPass("TC02 TCP connection established");
        }
        else
        {
            test_fail_count++;

            printf("[FAIL] TC02 Wrong socket status\r\n");

            W5500_Socket1_Close();

            osDelay(500U);

            continue;
        }

        /* ---------------------------------------------
         * TC03: TCP SEND
         * --------------------------------------------- */

        printf("[TC03] TCP send...\r\n");

        result = W5500_Socket1_Send(
            test_tx_data,
            TEST_TX_LENGTH
        );

        if (result == HAL_OK)
        {
            TestPass("TC03 TCP send");
        }
        else
        {
            TestFail("TC03 TCP send", result);

            W5500_Socket1_Close();

            osDelay(500U);

            continue;
        }

        /* ---------------------------------------------
         * TC04: TCP RECEIVE ECHO
         * --------------------------------------------- */

        printf("[TC04] TCP receive...\r\n");

        memset(rx_buffer, 0, sizeof(rx_buffer));

        rx_length = 0U;

        result = W5500_Socket1_Receive(
            rx_buffer,
            sizeof(rx_buffer),
            &rx_length,
            TEST_RECEIVE_TIMEOUT
        );

        if (result != HAL_OK)
        {
            TestFail("TC04 TCP receive", result);

            W5500_Socket1_Close();

            osDelay(500U);

            continue;
        }

        printf("RX length = %u\r\n",
               (unsigned int)rx_length);

        printf("RX data: ");

        for (uint16_t j = 0; j < rx_length; j++)
        {
            printf("%c", rx_buffer[j]);
        }

        printf("\r\n");

        if ((rx_length == TEST_TX_LENGTH) &&
            (memcmp(rx_buffer,
                    test_tx_data,
                    TEST_TX_LENGTH) == 0))
        {
            TestPass("TC04 Echo data matches TX data");
        }
        else
        {
            test_fail_count++;

            printf("[FAIL] TC04 Data mismatch\r\n");
        }

        /* ---------------------------------------------
         * TC05: CLOSE SOCKET
         * --------------------------------------------- */

        printf("[TC05] Close Socket1...\r\n");

        W5500_Socket1_Close();

        osDelay(100U);

        socket_status = W5500_Socket1_GetStatus();

        printf("Socket1 status = 0x%02X\r\n",
               socket_status);

        if (socket_status == SOCK_CLOSED_VALUE)
        {
            TestPass("TC05 Socket closed");
        }
        else
        {
            test_fail_count++;

            printf("[FAIL] TC05 Socket not closed\r\n");
        }

        osDelay(500U);
    }

test_finish:

    printf("\r\n");
    printf("====================================\r\n");
    printf(" W5500 SOCKET 1 TEST SUMMARY\r\n");
    printf("====================================\r\n");

    printf("PASS: %lu\r\n",
           (unsigned long)test_pass_count);

    printf("FAIL: %lu\r\n",
           (unsigned long)test_fail_count);

    if (test_fail_count == 0U)
    {
        printf("RESULT: ALL TESTS PASSED\r\n");
    }
    else
    {
        printf("RESULT: TEST FAILED\r\n");
    }

    printf("====================================\r\n");

    /* Không tự chạy lại để tránh chiếm tài nguyên */
    for (;;)
    {
        osDelay(1000U);
    }
}
