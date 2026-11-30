/*
 * modbus_rtu_task.c
 *
 *  Created on: 30 Nov 2026
 *      Author: LE TRAN NGUYEN
 */

#include "modbus_rtu_task.h"
#include "modbus_rtu.h"
#include "gateway_data.h"
#include "cmsis_os2.h"

#include <stdio.h>
#include <stdint.h>

/* ================= MODBUS RTU CONFIGURATION ================= */

#define MODBUS_RTU_SLAVE_ID          1
#define MODBUS_RTU_START_ADDRESS    0
#define MODBUS_RTU_REGISTER_COUNT   3

#define MODBUS_RTU_TIMEOUT_MS       1000
#define MODBUS_RTU_PERIOD_MS        1000

/* ============================================================ */

extern UART_HandleTypeDef huart2;
static uint16_t rtu_registers[MODBUS_RTU_REGISTER_COUNT];

static const char *ModbusRTU_GetStatusString(ModbusRTU_Status status)
{
    switch (status)
    {
        case MODBUS_RTU_OK:
            return "OK";

        case MODBUS_RTU_ERROR:
            return "Communication error";

        case MODBUS_RTU_TIMEOUT:
            return "Timeout";

        case MODBUS_RTU_CRC_ERROR:
            return "CRC error";

        case MODBUS_RTU_EXCEPTION:
            return "Modbus exception";

        case MODBUS_RTU_INVALID_RESPONSE:
            return "Invalid response";

        default:
            return "Unknown error";
    }
}

/* ================= MODBUS RTU TASK ================= */

void ModbusRTUTask(void *argument)
{
    ModbusRTU_Status status;

    (void)argument;

    printf("\r\n");
    printf("====================================\r\n");
    printf("       MODBUS RTU TASK START        \r\n");
    printf("====================================\r\n");
    printf("[MODBUS RTU] UART: USART2\r\n");
    printf("[MODBUS RTU] Slave ID: %d\r\n", MODBUS_RTU_SLAVE_ID);
    printf("[MODBUS RTU] Start address: %d\r\n", MODBUS_RTU_START_ADDRESS);
    printf("[MODBUS RTU] Quantity: %d\r\n", MODBUS_RTU_REGISTER_COUNT);
    printf("[MODBUS RTU] Polling period: %d ms\r\n",
           MODBUS_RTU_PERIOD_MS);

    for (;;)
    {
        status = ModbusRTU_ReadHoldingRegisters(
            &huart2,
            MODBUS_RTU_SLAVE_ID,
            MODBUS_RTU_START_ADDRESS,
            MODBUS_RTU_REGISTER_COUNT,
            rtu_registers,
            MODBUS_RTU_TIMEOUT_MS
        );

        if (status == MODBUS_RTU_OK)
        {
            GatewayData_UpdateRTU(rtu_registers, 1);

            printf("\r\n[MODBUS RTU] Read success\r\n");

            for (uint16_t i = 0;
                 i < MODBUS_RTU_REGISTER_COUNT;
                 i++)
            {
                printf("  Register[%u] = %u (0x%04X)\r\n",
                       i,
                       rtu_registers[i],
                       rtu_registers[i]);
            }
        }
        else
        {
            GatewayData_UpdateRTU(NULL, 0);

            printf("\r\n[MODBUS RTU] Read failed: %s (code %d)\r\n",
                   ModbusRTU_GetStatusString(status),
                   status);
        }

        osDelay(MODBUS_RTU_PERIOD_MS);
    }
}
