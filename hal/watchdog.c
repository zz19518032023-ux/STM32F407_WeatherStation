#include "stm32f4xx.h"
#include "watchdog.h"

/*
 * 超时 = (Reload + 1) x 预分频 / f_LSI
 *      = 1251 x 64 / 32000
 *      ~= 2.5s（LSI 取典型值）
 *
 * LSI 是片内 RC 振荡器，F407 手册给的区间是 17~47kHz，
 * 所以真实窗口是 1.7s（47kHz）到 4.7s（17kHz）。
 * 喂狗周期必须按最短的 1.7s 算，不能按 2.5s 算。
 */
#define WDG_PRESCALER   IWDG_Prescaler_64
#define WDG_RELOAD      1250u

void WDG_Init(void)
{
    /*
     * 调试器暂停时冻结计数器。
     * 少了这句，一下断点就超时复位，单步根本没法用。
     */
    DBGMCU_Config(DBGMCU_IWDG_STOP, ENABLE);

    /* 解除 PR / RLR 的写保护 */
    IWDG_WriteAccessCmd(IWDG_WriteAccess_Enable);

    IWDG_SetPrescaler(WDG_PRESCALER);
    IWDG_SetReload(WDG_RELOAD);

    /* 先装一次初值再启动，避免使能瞬间计数状态不确定 */
    IWDG_ReloadCounter();

    /* 写 KR = 0xCCCC 启动。启动后无法关闭，只能靠复位 */
    IWDG_Enable();
}

void WDG_Feed(void)
{
    /* 内部即往 KR 写 0xAAAA，计数器重装回 1250 */
    IWDG_ReloadCounter();
}

WDG_ResetCause WDG_GetResetCause(void)
{
    WDG_ResetCause cause = WDG_RST_UNKNOWN;

    if(RCC_GetFlagStatus(RCC_FLAG_IWDGRST) != RESET)
    {
        cause = WDG_RST_IWDG;
    }
    else if(RCC_GetFlagStatus(RCC_FLAG_SFTRST) != RESET)
    {
        cause = WDG_RST_SOFTWARE;
    }
    else if(RCC_GetFlagStatus(RCC_FLAG_PINRST) != RESET)
    {
        cause = WDG_RST_PIN;
    }
    else if(RCC_GetFlagStatus(RCC_FLAG_PORRST) != RESET)
    {
        cause = WDG_RST_POWER_ON;
    }
    else if(RCC_GetFlagStatus(RCC_FLAG_BORRST) != RESET)
    {
        cause = WDG_RST_BROWNOUT;
    }

    /*
     * F4 的 RCC_CSR 只有一个 RMVF 位，
     * 清标志会把 IWDG / 软件 / 引脚 / 上电一起清掉，
     * 所以必须先把要留的信息读完再清，
     * 否则下次上电读到的还是上一次的残值。
     */
    RCC_ClearFlag();

    return cause;
}
