#include "key.h"
#include "cpu_tick.h"

/* ==================== 硬件描述表 ==================== */

typedef struct
{
    GPIO_TypeDef *port;
    uint16_t      pin;
    uint8_t       active_low;   /* 1: 按下为低（接 GND）；0: 按下为高（接 3V3） */
} KeyHw;

/*
 * 改按键接线只改这张表。
 * 三个键都按 GND 触发，MCU 内部上拉，不需要外部电阻。
 */
static const KeyHw s_key_hw[KEY_COUNT] =
{
    { GPIOE, GPIO_Pin_0, 1 },   /* K1 上一页 */
    { GPIOE, GPIO_Pin_2, 1 },   /* K2 下一页 */
    { GPIOE, GPIO_Pin_3, 1 },   /* K3 确认 / 长按设置 */
};

/* ==================== 时间参数 ==================== */

#define KEY_DEBOUNCE_CNT    3u      /* 连续 3 次采样一致才认（约 30ms） */
#define KEY_LONG_MS         800u    /* 长按门限 */
#define KEY_REPEAT_MS       150u    /* 长按连发间隔 */

/* ==================== 按键状态 ==================== */

typedef struct
{
    uint8_t  raw;           /* 最近一次采样 */
    uint8_t  raw_cnt;       /* 连续相同采样次数 */
    uint8_t  stable;        /* 消抖后的状态，1 = 按下 */
    uint8_t  long_sent;     /* 本次按下是否已经报过长按 */
    uint8_t  event;         /* 待取走的事件 */
    uint32_t press_ms;      /* 按下时刻 */
    uint32_t repeat_ms;     /* 上次连发时刻 */
} KeyState;

static KeyState s_keys[KEY_COUNT];

/* ==================== 内部函数 ==================== */

static uint8_t Key_ReadRaw(uint8_t index)
{
    uint8_t level = GPIO_ReadInputDataBit(s_key_hw[index].port,
                                          s_key_hw[index].pin);

    return s_key_hw[index].active_low ? (level == Bit_RESET) : (level == Bit_SET);
}

static void Key_PostEvent(uint8_t index, uint8_t event)
{
    /*
     * 已有未处理事件时不覆盖：
     * 长按报出后紧跟的连发不能把 LONG 冲掉，否则页面会漏掉"进入"动作。
     */
    if(s_keys[index].event == KEY_EVENT_NONE)
    {
        s_keys[index].event = event;
    }
}

/* ==================== 对外接口 ==================== */

void Key_Init(void)
{
    GPIO_InitTypeDef gpio;
    uint8_t i;

    RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOE, ENABLE);

    gpio.GPIO_Mode  = GPIO_Mode_IN;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    gpio.GPIO_OType = GPIO_OType_PP;

    for(i = 0; i < KEY_COUNT; i++)
    {
        gpio.GPIO_Pin  = s_key_hw[i].pin;
        gpio.GPIO_PuPd = s_key_hw[i].active_low ? GPIO_PuPd_UP : GPIO_PuPd_DOWN;

        GPIO_Init(s_key_hw[i].port, &gpio);

        s_keys[i].raw        = 0;
        s_keys[i].raw_cnt    = 0;
        s_keys[i].stable     = 0;
        s_keys[i].long_sent  = 0;
        s_keys[i].event      = KEY_EVENT_NONE;
        s_keys[i].press_ms   = 0;
        s_keys[i].repeat_ms  = 0;
    }
}

void Key_Scan(void)
{
    static uint32_t s_last_ms;
    uint32_t now = (uint32_t)cpu_get_ms();
    uint8_t  i;

    /*
     * 主循环 10ms 调一次；AT 指令阻塞期间钩子会以 1ms 为步进反复调用，
     * 这里做个最小间隔，保证消抖用的采样间隔稳定，不会被压缩成 3ms。
     */
    if((uint32_t)(now - s_last_ms) < 5u)
    {
        return;
    }

    s_last_ms = now;

    for(i = 0; i < KEY_COUNT; i++)
    {
        KeyState *s = &s_keys[i];
        uint8_t raw = Key_ReadRaw(i);

        /* 消抖：连续 KEY_DEBOUNCE_CNT 次一致才更新稳定状态 */
        if(raw != s->raw)
        {
            s->raw     = raw;
            s->raw_cnt = 0;
        }
        else if(s->raw_cnt < KEY_DEBOUNCE_CNT)
        {
            s->raw_cnt++;
        }

        if(s->raw_cnt >= KEY_DEBOUNCE_CNT && raw != s->stable)
        {
            s->stable = raw;

            if(raw)
            {
                s->press_ms  = now;
                s->long_sent = 0;
                s->repeat_ms = now;
            }
            else
            {
                /*
                 * 松开：只有"没报过长按"且按住时间够短才算短按。
                 * 长按已经进过设置页，松手时不能再补一个短按。
                 */
                if(!s->long_sent && (uint32_t)(now - s->press_ms) < KEY_LONG_MS)
                {
                    Key_PostEvent(i, KEY_EVENT_SHORT);
                }
            }
        }

        if(s->stable)
        {
            if(!s->long_sent)
            {
                if((uint32_t)(now - s->press_ms) >= KEY_LONG_MS)
                {
                    s->long_sent = 1;
                    s->repeat_ms = now;

                    Key_PostEvent(i, KEY_EVENT_LONG);
                }
            }
            else if((uint32_t)(now - s->repeat_ms) >= KEY_REPEAT_MS)
            {
                s->repeat_ms = now;

                Key_PostEvent(i, KEY_EVENT_REPEAT);
            }
        }
    }
}

uint8_t Key_GetEvent(uint8_t index)
{
    uint8_t event;

    if(index >= KEY_COUNT)
    {
        return KEY_EVENT_NONE;
    }

    event = s_keys[index].event;
    s_keys[index].event = KEY_EVENT_NONE;

    return event;
}

void Key_Flush(void)
{
    uint8_t i;

    for(i = 0; i < KEY_COUNT; i++)
    {
        s_keys[i].event = KEY_EVENT_NONE;
    }
}

uint8_t Key_IsDown(uint8_t index)
{
    if(index >= KEY_COUNT)
    {
        return 0;
    }

    return s_keys[index].stable;
}
