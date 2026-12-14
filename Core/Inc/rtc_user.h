/*
 * rct_user.h
 *
 *  Created on: 13 Dec 2026
 *      Author: LE TRAN NGUYEN
 */


#ifndef RTC_USER_H
#define RTC_USER_H

#include "main.h"
#include <stdint.h>

typedef struct
{
    uint16_t year;
    uint8_t month;
    uint8_t day;

    uint8_t hour;
    uint8_t minute;
    uint8_t second;

} RTC_UserDateTime_t;

void RTC_User_Init(void);

uint8_t RTC_User_IsValid(void);

HAL_StatusTypeDef RTC_User_SetDateTime(
    const RTC_UserDateTime_t *datetime
);

HAL_StatusTypeDef RTC_User_GetDateTime(
    RTC_UserDateTime_t *datetime
);

#endif /* RCT_USER_H */
