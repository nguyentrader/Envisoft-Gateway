/*
 * gateway_data.c
 *
 *  Created on: 30 Nov 2026
 *      Author: LE TRAN NGUYEN
 */

#include "gateway_data.h"
#include <string.h>

/* Mutex definitions: define only here */
osMutexId_t GatewayDataMutex;
osMutexId_t GatewayW5500Mutex;

/* Shared gateway data */
static GatewayData_t gateway_data;


/* =========================================================
   INITIALIZATION
   ========================================================= */

void GatewayData_Init(void)
{
    const osMutexAttr_t data_mutex_attr = {
        .name = "GatewayDataMutex"
    };

    const osMutexAttr_t w5500_mutex_attr = {
        .name = "W5500Mutex"
    };

    memset(&gateway_data, 0, sizeof(gateway_data));

    GatewayDataMutex = osMutexNew(&data_mutex_attr);
    GatewayW5500Mutex = osMutexNew(&w5500_mutex_attr);

    if (GatewayDataMutex == NULL ||
        GatewayW5500Mutex == NULL)
    {
        Error_Handler();
    }
}


/* =========================================================
   UPDATE MODBUS TCP DATA
   ========================================================= */

void GatewayData_UpdateTCP(
    const uint16_t *registers,
    uint8_t success)
{
    if (GatewayDataMutex == NULL)
        return;

    if (osMutexAcquire(
            GatewayDataMutex,
            osWaitForever) != osOK)
    {
        return;
    }

    if (success && registers != NULL)
    {
        memcpy(
            gateway_data.tcp_registers,
            registers,
            sizeof(gateway_data.tcp_registers)
        );

        gateway_data.tcp_valid = 1;
    }
    else
    {
        gateway_data.tcp_valid = 0;
    }

    osMutexRelease(GatewayDataMutex);
}


/* =========================================================
   UPDATE MODBUS RTU DATA
   ========================================================= */

void GatewayData_UpdateRTU(
    const uint16_t *registers,
    uint8_t success)
{
    if (GatewayDataMutex == NULL)
        return;

    if (osMutexAcquire(
            GatewayDataMutex,
            osWaitForever) != osOK)
    {
        return;
    }

    if (success && registers != NULL)
    {
        memcpy(
            gateway_data.rtu_registers,
            registers,
            sizeof(gateway_data.rtu_registers)
        );

        gateway_data.rtu_valid = 1;
    }
    else
    {
        gateway_data.rtu_valid = 0;
    }

    osMutexRelease(GatewayDataMutex);
}


/* =========================================================
   GET DATA SNAPSHOT
   ========================================================= */

uint8_t GatewayData_GetSnapshot(GatewayData_t *snapshot)
{
    if (snapshot == NULL)
        return 0;

    /* Always initialize output */
    memset(snapshot, 0, sizeof(GatewayData_t));

    if (GatewayDataMutex == NULL)
        return 0;

    if (osMutexAcquire(
            GatewayDataMutex,
            osWaitForever) != osOK)
    {
        return 0;
    }

    memcpy(
        snapshot,
        &gateway_data,
        sizeof(GatewayData_t)
    );

    osMutexRelease(GatewayDataMutex);

    return 1;
}


/* =========================================================
   W5500 SPI MUTEX
   ========================================================= */

void GatewayW5500_Lock(void)
{
    if (GatewayW5500Mutex != NULL)
    {
        osMutexAcquire(
            GatewayW5500Mutex,
            osWaitForever
        );
    }
}


void GatewayW5500_Unlock(void)
{
    if (GatewayW5500Mutex != NULL)
    {
        osMutexRelease(GatewayW5500Mutex);
    }
}
