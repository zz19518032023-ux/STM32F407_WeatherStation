#include "stm32f4xx.h"                  // Device header
#include "rtc.h"
#include "cpu_tick.h"
#define RTC_CONFIG_MARKER    0x2026

/*
 * 等待 LSE 起振。
 * 原实现用固定循环次数，在 168MHz 下只有几十毫秒，
 * 而 LSE 典型起振时间为 200ms~1s，容易在冷启动时误判失败。
 * 这里改为 3 秒超时，并保留一个循环上限防止 SysTick 未启动时死等。
 */
static uint8_t RTC_WaitLSEReady(uint32_t timeout_ms)
{
	uint32_t start = (uint32_t)cpu_get_ms();
	uint32_t guard = 0;

	while(RCC_GetFlagStatus(RCC_FLAG_LSERDY) == RESET)
	{
		if((uint32_t)cpu_get_ms() - start >= timeout_ms)
		{
			return 0;
		}

		if(++guard > 50000000u)
		{
			return 0;
		}
	}

	return 1;
}

/*
 * 等待 LSI 起振（LSE 失败时的兜底时钟源）。
 */
static uint8_t RTC_WaitLSIReady(uint32_t timeout_ms)
{
	uint32_t start = (uint32_t)cpu_get_ms();
	uint32_t guard = 0;

	while(RCC_GetFlagStatus(RCC_FLAG_LSIRDY) == RESET)
	{
		if((uint32_t)cpu_get_ms() - start >= timeout_ms)
		{
			return 0;
		}

		if(++guard > 2000000u)
		{
			return 0;
		}
	}

	return 1;
}

/*
 * 返回值：
 *   1 = RTC 已在走（LSE 或 LSI）
 *   0 = 两种时钟源都没起来，RTC 不可信
 *
 * 时钟源策略：
 *   优先 LSE（32.768kHz 晶振，精度高）；
 *   LSE 3 秒不起振则退回 LSI（内部 RC，精度差但对时后可用），
 *   并且**不写备份域标记**——下次上电还会再试一次 LSE，坏晶振修好后能自动恢复。
 */
uint8_t My_RTC_Init(void)
{
	uint8_t use_lse = 1;

	//开启 PWR控制备份域、掉电相关的寄存器(电源控制模块)的外设时钟
	RCC_APB1PeriphClockCmd(RCC_APB1Periph_PWR,ENABLE);
	//允许软件访问备份域寄存器(RTC 寄存器、BKP 备份寄存器)。
	PWR_BackupAccessCmd(ENABLE);
	if(RTC_ReadBackupRegister(RTC_BKP_DR0) != RTC_CONFIG_MARKER)
	{
		//开启外部 32.768kHz 晶振 LSE
		RCC_LSEConfig(RCC_LSE_ON);
		/* 等待 LSE 启动，超时 3 秒 */
		if(!RTC_WaitLSEReady(3000))
		{
			/*
			 * LSE 起不来：常见于晶振虚焊、负载电容不匹配、低温。
			 * 退回 LSI，至少让时间继续走，等 NTP 校时。
			 */
			RCC_LSEConfig(RCC_LSE_OFF);

			RCC_LSICmd(ENABLE);

			if(!RTC_WaitLSIReady(100))
			{
				return 0;
			}

			use_lse = 0;

			RCC_RTCCLKConfig(RCC_RTCCLKSource_LSI);
		}
		else
		{
			//选择 RTC 的时钟来源是 LSE
			RCC_RTCCLKConfig(RCC_RTCCLKSource_LSE);
		}

		//使能 RTC 外设时钟
		RCC_RTCCLKCmd(ENABLE);
		if(RTC_WaitForSynchro() == ERROR)
		{
			return 0;
		}
		
		RTC_InitTypeDef RTC_InitStruct;
		RTC_InitStruct.RTC_AsynchPrediv = 127;
		RTC_InitStruct.RTC_HourFormat = RTC_HourFormat_24;
		/*
		 * LSE 32768Hz / 128 = 256Hz，同步分频 255 → 1Hz。
		 * LSI 约 32kHz 但偏差大，同一组分频值即可。
		 */
		RTC_InitStruct.RTC_SynchPrediv = 255;
		if (RTC_Init(&RTC_InitStruct) == ERROR)
		{
			return 0;
		}
		
		/* 9. 设置初始时间 */
		RTC_TimeTypeDef RTC_TimeStruct;
		RTC_TimeStruct.RTC_Hours = 20;
		RTC_TimeStruct.RTC_Minutes = 0;
		RTC_TimeStruct.RTC_Seconds = 0;
		//因为有返回值error/success所以不用重复传入，直接判断
		if (RTC_SetTime(RTC_Format_BIN, &RTC_TimeStruct) == ERROR)
		{
			return 0;
		}
		/* 10. 设置初始日期 */
		RTC_DateTypeDef RTC_DateStruct;
		RTC_DateStruct.RTC_Date = 16;
		RTC_DateStruct.RTC_Month = 11;
		RTC_DateStruct.RTC_WeekDay = RTC_Weekday_Monday;
		RTC_DateStruct.RTC_Year = 26;
		if (RTC_SetDate(RTC_Format_BIN, &RTC_DateStruct) == ERROR)
		{
			return 0;
		}

		/*
		 * 只有 LSE 成功才写标记：
		 * 用 LSI 时不写，下次上电会重新尝试 LSE。
		 */
		if(use_lse)
		{
			RTC_WriteBackupRegister(RTC_BKP_DR0,RTC_CONFIG_MARKER);
		}
	}
	else
	{
		if(RTC_WaitForSynchro() == ERROR)
		{
			return 0;
		}
	}

	return 1;
}
void My_RTC_GetTime(RTC_TimeTypeDef *RTC_TimeStruct)
{
	if(RTC_TimeStruct == 0)
	{
		return;
	}
	RTC_GetTime(RTC_Format_BIN,RTC_TimeStruct);
}
void My_RTC_GetDate(RTC_DateTypeDef *RTC_DateStruct)
{
	if(RTC_DateStruct == 0)
	{
		return;
	}
	RTC_GetDate(RTC_Format_BIN,RTC_DateStruct);
}
uint8_t My_RTC_SetDateTime(
    RTC_TimeTypeDef *time,
    RTC_DateTypeDef *date
)
{
    if(time == 0 || date == 0)
    {
        return 0;
    }

    if(time->RTC_Hours > 23 ||
       time->RTC_Minutes > 59 ||
       time->RTC_Seconds > 59 ||
       date->RTC_Year > 99 ||
       date->RTC_Month < 1 ||
       date->RTC_Month > 12 ||
       date->RTC_Date < 1 ||
       date->RTC_Date > 31 ||
       date->RTC_WeekDay < 1 ||
       date->RTC_WeekDay > 7)
    {
        return 0;
    }

    if(RTC_SetTime(RTC_Format_BIN, time) == ERROR)
    {
        return 0;
    }

    if(RTC_SetDate(RTC_Format_BIN, date) == ERROR)
    {
        return 0;
    }

    return 1;
}
