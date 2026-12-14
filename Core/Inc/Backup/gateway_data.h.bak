/*
 * gateway_data.h
 *
 *  Created on: 30 Nov 2026
 *      Author: LE TRAN NGUYEN
 */

#ifndef GATEWAY_DATA_H
#define GATEWAY_DATA_H

#include "main.h"
#include "cmsis_os2.h"
#include <stdint.h>

#define GATEWAY_REGISTER_COUNT  3

typedef struct
{
    uint16_t tcp_registers[GATEWAY_REGISTER_COUNT];
    uint16_t rtu_registers[GATEWAY_REGISTER_COUNT];

    uint8_t tcp_valid;
    uint8_t rtu_valid;

} GatewayData_t;

/* Shared mutexes */
extern osMutexId_t GatewayDataMutex;
extern osMutexId_t GatewayW5500Mutex;

/* Initialization */
void GatewayData_Init(void);

/* Update data */
void GatewayData_UpdateTCP(const uint16_t *registers, uint8_t success);
void GatewayData_UpdateRTU(const uint16_t *registers, uint8_t success);

/* Get a consistent snapshot
 * Return 1: success
 * Return 0: failure
 */
uint8_t GatewayData_GetSnapshot(GatewayData_t *snapshot);

/* W5500 SPI mutex */
void GatewayW5500_Lock(void);
void GatewayW5500_Unlock(void);

#endif /* GATEWAY_DATA_H */
