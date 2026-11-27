#ifndef __WATCHDOG_H
#define __WATCHDOG_H

/*
 * 独立看门狗（IWDG）
 *
 * 由片内 LSI（约 32kHz）驱动，不依赖主时钟、APB 分频和 SysTick。
 * 所以主时钟配错、主循环跑飞、外设挂死、HardFault 都能被它收回来。
 *
 * 监视对象只有「主循环还在不在转」，
 * 不是某一个外设——复位信号是整颗 MCU 一起的。
 */

/* 复位原因，开机时读一次即可（读的时候会顺带清标志） */
typedef enum
{
    WDG_RST_UNKNOWN = 0,
    WDG_RST_POWER_ON,       /* 上电复位 */
    WDG_RST_PIN,            /* NRST 引脚 / 下载器复位 */
    WDG_RST_SOFTWARE,       /* NVIC_SystemReset */
    WDG_RST_IWDG,           /* 看门狗超时复位 */
    WDG_RST_BROWNOUT        /* 欠压复位 */
} WDG_ResetCause;

void WDG_Init(void);
void WDG_Feed(void);
WDG_ResetCause WDG_GetResetCause(void);

#endif
