#ifndef __PAGE_H__
#define __PAGE_H__

#include "stm32f4xx.h"
#include "ui_theme.h"
#include <stdint.h>

/* 主页面循环顺序：时钟 → 天气 → 环境 → 网络 → 时钟 */
#define PAGE_CLOCK      0
#define PAGE_WEATHER    1
#define PAGE_ENV        2
#define PAGE_NET        3
#define PAGE_COUNT      4

void Page_Init(void);

/* 整屏重绘并切到该页 */
void Page_Show(uint8_t index);

void Page_Next(void);
void Page_Prev(void);

/* 按键事件入口：内部区分主页面和设置页 */
void Page_HandleKey(uint8_t key, uint8_t event);

/* 主循环周期调用，负责当前页的局部刷新 */
void Page_Tick(uint32_t now_ms);

uint8_t Page_Current(void);
uint8_t Page_InSettings(void);

/* ==================== 通用绘制 ==================== */

void Ui_Clear(void);

/* 页眉：左侧竖色条 + 标题，右侧页码圆点 */
void Ui_Header(const uint8_t *title, uint8_t index, uint8_t total);

/* 页脚：暗线 + 居中操作提示 */
void Ui_Footer(void);

/* 卡片：深色底 + 左侧 2px 强调条，用于把信息分组 */
void Ui_Card(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1, uint16_t accent);

/* 状态点（3x3），网络/传感器在线状态用 */
void Ui_Dot(uint16_t x, uint16_t y, uint16_t color);

/* 中文标签（指定字数）+ 冒号 */
void Ui_Label(uint16_t x, uint16_t y, const uint8_t *text);

/* 8x16 文本：左边起点 / 水平居中两种 */
void Ui_Text(uint16_t x, uint16_t y, const char *s, uint16_t color, uint16_t bg);
void Ui_TextCenter(uint16_t y, const char *s, uint16_t color, uint16_t bg);

/* 16x16 中文：左边起点 / 水平居中两种 */
void Ui_Chinese(uint16_t x, uint16_t y, const uint8_t *text, uint8_t n,
                uint16_t color, uint16_t bg);
void Ui_ChineseCenter(uint16_t y, const uint8_t *text, uint8_t n,
                      uint16_t color, uint16_t bg);

/* 水平进度条：permille 0~1000，外框 + 填充 */
void Ui_Bar(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1,
            uint16_t permille, uint16_t color);

/* 上下三角箭头（5x7），表示趋势 */
void Ui_ArrowUp(uint16_t x, uint16_t y, uint16_t color);
void Ui_ArrowDown(uint16_t x, uint16_t y, uint16_t color);

/* 页面内部使用：按页号画统一页眉（颜色与标题查表） */
void Page_DrawHeader(uint8_t index);

/* 开机画面：step 0=启动中 1=连接中 2=校时中 3=取天气 */
void Ui_Splash(uint8_t step);

#endif
