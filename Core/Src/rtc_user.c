/*
 * rct_user.c
 *
 *  Created on: 13 Dec 2026
 *      Author: LE TRAN NGUYEN
 */

#include "rtc_user.h"
#include "rtc.h"

#define RTC_USER_MAGIC       0x5AA5U
#define RTC_USER_BKP_REG     RTC_BKP_DR0

static uint8_t RTC_User_IsLeapYear(uint16_t year)
{
    return ((year % 4U == 0U && year % 100U != 0U) ||
            (year % 400U == 0U));
}

static uint8_t RTC_User_DaysInMonth(
    uint16_t year,
    uint8_t month
)
{
    static const uint8_t days[] =
    {
        31U, 28U, 31U, 30U, 31U, 30U,
        31U, 31U, 30U, 31U, 30U, 31U
    };

    if (month < 1U || month > 12U)
    {
        return 0U;
    }

    if (month == 2U && RTC_User_IsLeapYear(year))
    {
        return 29U;
    }

    return days[month - 1U];
}

static uint8_t RTC_User_CalculateWeekday(
    uint16_t year,
    uint8_t month,
    uint8_t day
)
{
    static const uint8_t table[] =
    {
        0U, 3U, 2U, 5U, 0U, 3U,
        5U, 1U, 4U, 6U, 2U, 4U
    };

    if (month < 3U)
    {
        year--;
    }

    uint16_t result =
        (year + year / 4U - year / 100U +
         year / 400U + table[month - 1U] + day) % 7U;

    switch (result)
    {
        case 0U: return RTC_WEEKDAY_SUNDAY;
        case 1U: return RTC_WEEKDAY_MONDAY;
        case 2U: return RTC_WEEKDAY_TUESDAY;
        case 3U: return RTC_WEEKDAY_WEDNESDAY;
        case 4U: return RTC_WEEKDAY_THURSDAY;
        case 5U: return RTC_WEEKDAY_FRIDAY;
        default: return RTC_WEEKDAY_SATURDAY;
    }
}

void RTC_User_Init(void)
{
    __HAL_RCC_PWR_CLK_ENABLE();
    HAL_PWR_EnableBkUpAccess();
}

uint8_t RTC_User_IsValid(void)
{
    return (HAL_RTCEx_BKUPRead(
        &hrtc,
        RTC_USER_BKP_REG
    ) == RTC_USER_MAGIC) ? 1U : 0U;
}

HAL_StatusTypeDef RTC_User_SetDateTime(
    const RTC_UserDateTime_t *datetime
)
{
    RTC_TimeTypeDef time = {0};
    RTC_DateTypeDef date = {0};

    if (datetime == NULL)
    {
        return HAL_ERROR;
    }

    if (datetime->year < 2000U ||
        datetime->year > 2099U ||
        datetime->month < 1U ||
        datetime->month > 12U ||
        datetime->day < 1U ||
        datetime->day > RTC_User_DaysInMonth(
            datetime->year,
            datetime->month
        ) ||
        datetime->hour > 23U ||
        datetime->minute > 59U ||
        datetime->second > 59U)
    {
        return HAL_ERROR;
    }

    /* Xóa cờ hợp lệ trước khi cập nhật */
    HAL_RTCEx_BKUPWrite(
        &hrtc,
        RTC_USER_BKP_REG,
        0U
    );

    time.Hours = datetime->hour;
    time.Minutes = datetime->minute;
    time.Seconds = datetime->second;
    time.DayLightSaving = RTC_DAYLIGHTSAVING_NONE;
    time.StoreOperation = RTC_STOREOPERATION_RESET;

    date.Year = (uint8_t)(datetime->year - 2000U);
    date.Month = datetime->month;
    date.Date = datetime->day;

    date.WeekDay = RTC_User_CalculateWeekday(
        datetime->year,
        datetime->month,
        datetime->day
    );

    if (HAL_RTC_SetTime(
            &hrtc,
            &time,
            RTC_FORMAT_BIN
        ) != HAL_OK)
    {
        return HAL_ERROR;
    }

    if (HAL_RTC_SetDate(
            &hrtc,
            &date,
            RTC_FORMAT_BIN
        ) != HAL_OK)
    {
        return HAL_ERROR;
    }

    /* Đánh dấu hợp lệ sau khi ghi thành công */
    HAL_RTCEx_BKUPWrite(
        &hrtc,
        RTC_USER_BKP_REG,
        RTC_USER_MAGIC
    );

    return HAL_OK;
}

HAL_StatusTypeDef RTC_User_GetDateTime(
    RTC_UserDateTime_t *datetime
)
{
    RTC_TimeTypeDef time = {0};
    RTC_DateTypeDef date = {0};

    if (datetime == NULL || !RTC_User_IsValid())
    {
        return HAL_ERROR;
    }

    /* Luôn đọc Time trước Date */
    if (HAL_RTC_GetTime(
            &hrtc,
            &time,
            RTC_FORMAT_BIN
        ) != HAL_OK)
    {
        return HAL_ERROR;
    }

    if (HAL_RTC_GetDate(
            &hrtc,
            &date,
            RTC_FORMAT_BIN
        ) != HAL_OK)
    {
        return HAL_ERROR;
    }

    datetime->year = 2000U + date.Year;
    datetime->month = date.Month;
    datetime->day = date.Date;

    datetime->hour = time.Hours;
    datetime->minute = time.Minutes;
    datetime->second = time.Seconds;

    return HAL_OK;
}

