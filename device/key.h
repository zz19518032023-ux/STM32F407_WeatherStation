#ifndef __KEY_H__
#define __KEY_H__

#include "stm32f4xx.h"
#include <stdint.h>

/*
 * 三键输入
 *
 * 接线（默认，按 GND 触发，内部上拉，按键另一端接 GND 即可，不需要外部电阻）：
 *   K1  PE0  上一页 / 设置项 -1
 *   K2  PE2  下一页 / 设置项 +1
 *   K3  PE3  确认  / 长按 800ms 进入设置
 *
 * 若某个键接的是板上自带的 WK_UP（按下接 3V3），
 * 只需把 key.c 里 s_key_hw 对应那一项的 active_low 改成 0。
 */

#define KEY_COUNT   3

#define KEY_PREV    0
#define KEY_NEXT    1
#define KEY_OK      2

/* 事件类型 */
#define KEY_EVENT_NONE      0
#define KEY_EVENT_SHORT     1   /* 短按：按下后 800ms 内松开 */
#define KEY_EVENT_LONG      2   /* 长按：按住满 800ms 时触发一次 */
#define KEY_EVENT_REPEAT    3   /* 长按保持中，每 150ms 一次，用于加减 */

void Key_Init(void);

/* 主循环每 10ms 调用一次；内部用 cpu_get_ms 计时，被阻塞后不会错乱 */
void Key_Scan(void);

/* 取事件并清除；没有事件返回 KEY_EVENT_NONE */
uint8_t Key_GetEvent(uint8_t index);

/* 丢弃所有未处理事件（切页时调用，避免残留按键串到新页面） */
void Key_Flush(void);

/* 当前是否处于按下状态（消抖后） */
uint8_t Key_IsDown(uint8_t index);

#endif
