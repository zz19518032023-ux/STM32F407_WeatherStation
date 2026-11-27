#ifndef __RTC_H__
#define __RTC_H__

#include "stm32f4xx.h"

/* 返回值：1 = RTC 在走，0 = LSE/LSI 都没起来，时间不可信 */
uint8_t My_RTC_Init(void);
void My_RTC_GetTime(RTC_TimeTypeDef *RTC_TimeStruct);
void My_RTC_GetDate(RTC_DateTypeDef *RTC_DateStruct);
uint8_t My_RTC_SetDateTime(RTC_TimeTypeDef *time,RTC_DateTypeDef *date);
#endif
