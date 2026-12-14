/*
 * modbus_tcp_task.c
 *
 *  Created on: 29 Nov 2026
 *      Author: LE TRAN NGUYEN
 */

#include "modbus_tcp_task.h"
#include "w5500.h"
#include "gateway_data.h"
#include "cmsis_os2.h"

#include <stdio.h>
#include <string.h>

/* ================= CONFIGURATION ================= */

#define MODBUS_TCP_SERVER_IP       {192, 168, 137, 1}
#define MODBUS_TCP_SERVER_PORT     5020

#define MODBUS_TCP_SLAVE_ID        1
#define MODBUS_TCP_START_ADDRESS   0
#define MODBUS_TCP_REGISTER_COUNT  3

#define MODBUS_TCP_PERIOD_MS       1000
#define MODBUS_TCP_RECONNECT_MS    2000
#define MODBUS_TCP_TIMEOUT_MS      1000

#define MODBUS_TCP_SOCKET_ESTABLISHED  0x17

/* ================= PRIVATE VARIABLES ================= */

static uint16_t transaction_id = 0;

static const uint8_t server_ip[4] = MODBUS_TCP_SERVER_IP;

static uint16_t holding_registers[MODBUS_TCP_REGISTER_COUNT];

/* ================= PRIVATE FUNCTIONS ================= */

static uint16_t NextTransactionID(void)
{
    transaction_id++;

    if (transaction_id == 0)
    {
        transaction_id = 1;
    }

    return transaction_id;
}

/*
 * Receive exactly 'length' bytes.
 * TCP may split one Modbus response into multiple packets,
 * so accumulate data until the requested length is reached.
 */
static HAL_StatusTypeDef ReceiveExact(uint8_t *buffer,
                                      uint16_t length,
                                      uint32_t timeout)
{
    uint16_t total_received = 0;

    while (total_received < length)
    {
        uint16_t received = 0;

        HAL_StatusTypeDef status = W5500_Socket0_Receive(
            &buffer[total_received],
            length - total_received,
            &received,
            timeout
        );

        if (status != HAL_OK)
        {
            return status;
        }

        if (received == 0)
        {
            return HAL_TIMEOUT;
        }

        total_received += received;
    }

    return HAL_OK;
}

/*
 * Read Holding Registers - Function Code 03.
 * Read three registers starting from address 0.
 */
static HAL_StatusTypeDef ModbusTCP_ReadHoldingRegisters(
    uint16_t start_address,
    uint16_t quantity,
    uint16_t *registers)
{
    uint8_t request[12];
    uint8_t response[15];

    uint16_t tid = NextTransactionID();

    /* MBAP Header */
    request[0] = (uint8_t)(tid >> 8);
    request[1] = (uint8_t)(tid & 0xFF);

    request[2] = 0x00;  /* Protocol ID */
    request[3] = 0x00;

    request[4] = 0x00;  /* Length = Unit ID + PDU */
    request[5] = 0x06;

    request[6] = MODBUS_TCP_SLAVE_ID;

    /* PDU */
    request[7] = 0x03;  /* Function Code 03 */

    request[8] = (uint8_t)(start_address >> 8);
    request[9] = (uint8_t)(start_address & 0xFF);

    request[10] = (uint8_t)(quantity >> 8);
    request[11] = (uint8_t)(quantity & 0xFF);

    /* Send request */
    if (W5500_Socket0_Send(request, sizeof(request)) != HAL_OK)
    {
        return HAL_ERROR;
    }

    /*
     * Read MBAP header first.
     * The first 7 bytes contain the response length.
     */
    if (ReceiveExact(response, 7, MODBUS_TCP_TIMEOUT_MS) != HAL_OK)
    {
        return HAL_TIMEOUT;
    }

    uint16_t response_tid =
        ((uint16_t)response[0] << 8) | response[1];

    uint16_t protocol_id =
        ((uint16_t)response[2] << 8) | response[3];

    uint16_t mbap_length =
        ((uint16_t)response[4] << 8) | response[5];

    /* Validate MBAP header */
    if (response_tid != tid ||
        protocol_id != 0 ||
        response[6] != MODBUS_TCP_SLAVE_ID)
    {
        return HAL_ERROR;
    }

    /*
     * Normal FC03 response:
     * MBAP length = Unit ID + FC + Byte Count + Data
     *             = 3 + quantity * 2
     */
    if (mbap_length != (uint16_t)(3 + quantity * 2))
    {
        return HAL_ERROR;
    }

    uint16_t remaining = mbap_length - 1;

    if (remaining > sizeof(response) - 7)
    {
        return HAL_ERROR;
    }

    if (ReceiveExact(&response[7], remaining,
                     MODBUS_TCP_TIMEOUT_MS) != HAL_OK)
    {
        return HAL_TIMEOUT;
    }

    /* Check Modbus exception response */
    if (response[7] & 0x80)
    {
        printf("[MODBUS TCP] Exception code: 0x%02X\r\n",
               response[8]);

        return HAL_ERROR;
    }

    /* Validate function code */
    if (response[7] != 0x03)
    {
        return HAL_ERROR;
    }

    /* Validate byte count */
    if (response[8] != quantity * 2)
    {
        return HAL_ERROR;
    }

    /* Decode registers */
    for (uint16_t i = 0; i < quantity; i++)
    {
        registers[i] =
            ((uint16_t)response[9 + i * 2] << 8) |
            response[10 + i * 2];
    }

    return HAL_OK;
}

/* ================= PUBLIC TASK ================= */

void ModbusTCPTask(void *argument)
{
    (void)argument;

    uint16_t failed_address = 0;
    uint16_t new_registers[MODBUS_TCP_REGISTER_COUNT];
    uint8_t connected = 0;

    printf("\r\n[MODBUS TCP] Task started\r\n");

    /* Configure W5500 network */
    while (1)
    {
        HAL_StatusTypeDef net_status;

        GatewayW5500_Lock();
        net_status = W5500_ConfigureNetwork(&failed_address);
        GatewayW5500_Unlock();

        if (net_status == HAL_OK)
            break;

        printf("[MODBUS TCP] Network configuration failed at 0x%04X\r\n",
               failed_address);

        osDelay(MODBUS_TCP_RECONNECT_MS);
    }

    printf("[MODBUS TCP] Network configured\r\n");

    for (;;)
    {
        /* CONNECT */
        if (!connected)
        {
            HAL_StatusTypeDef connect_status;
            uint8_t socket_status;

            printf("[MODBUS TCP] Connecting...\r\n");

            GatewayW5500_Lock();

            connect_status = W5500_Socket0_Connect(
                server_ip,
                MODBUS_TCP_SERVER_PORT
            );

            socket_status = W5500_Socket0_GetStatus();

            GatewayW5500_Unlock();

            if (connect_status == HAL_OK &&
                socket_status == MODBUS_TCP_SOCKET_ESTABLISHED)
            {
                connected = 1;
                printf("[MODBUS TCP] Connected\r\n");
            }
            else
            {
                printf("[MODBUS TCP] Connection failed\r\n");

                GatewayW5500_Lock();
                W5500_Socket0_Close();
                GatewayW5500_Unlock();

                osDelay(MODBUS_TCP_RECONNECT_MS);
                continue;
            }
        }

        /* READ HOLDING REGISTERS */
        HAL_StatusTypeDef status;

        GatewayW5500_Lock();

        status = ModbusTCP_ReadHoldingRegisters(
            MODBUS_TCP_START_ADDRESS,
            MODBUS_TCP_REGISTER_COUNT,
            new_registers
        );

        if (status != HAL_OK)
        {
            W5500_Socket0_Close();
            connected = 0;
        }
        else if (W5500_Socket0_GetStatus() !=
                 MODBUS_TCP_SOCKET_ESTABLISHED)
        {
            W5500_Socket0_Close();
            connected = 0;
            status = HAL_ERROR;
        }

        GatewayW5500_Unlock();

        if (status == HAL_OK)
        {
            GatewayData_UpdateTCP(new_registers, 1);

            printf("[MODBUS TCP] Read success\r\n");

            for (uint16_t i = 0;
                 i < MODBUS_TCP_REGISTER_COUNT;
                 i++)
            {
                printf("  Register[%u] = %u (0x%04X)\r\n",
                       i,
                       new_registers[i],
                       new_registers[i]);
            }
        }
        else
        {
            GatewayData_UpdateTCP(NULL, 0);

            printf("[MODBUS TCP] Read failed: %d\r\n", status);

            osDelay(MODBUS_TCP_RECONNECT_MS);
            continue;
        }

        osDelay(MODBUS_TCP_PERIOD_MS);
    }
}

