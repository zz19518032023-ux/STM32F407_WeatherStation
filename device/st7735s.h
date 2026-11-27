#ifndef __ST7735S_H__
#define __ST7735S_H__

#include "stm32f4xx.h"
#include <stdint.h>
#include "font.h"
/* 屏幕尺寸 */
#define ST7735S_WIDTH   128
#define ST7735S_HEIGHT  160
#define RED     0xF800   // 11111 000000 00000
#define GREEN   0x07E0   // 00000 111111 00000
#define BLUE    0x001F   // 00000 000000 11111
#define WHITE   0xFFFF   // 全1
#define BLACK   0x0000   // 全0
#define YELLOW  0xFFE0   // R+G
#define MAGENTA 0xF81F
#define CYAN    0x07FF
void st7735s_spi_init(void);
void spi_Writedata(uint8_t data);
void st7735s_WriteCmd(uint8_t cmd);
void st7735s_Writedata(uint8_t data);
void st7735s_Writedata16(uint16_t data);
void st7735s_Reset(void);
void st7735s_Init(void);
void st7735s_SetWindow(uint16_t x0,uint16_t y0,uint16_t x1,uint16_t y1);
void st7735s_FillRect(uint16_t x0,uint16_t y0,uint16_t x1,uint16_t y1,uint16_t color);
void st7735s_Clear(uint16_t color);
void st7735s_ShowChar(uint16_t x,uint16_t y,const char ch,uint16_t color,uint16_t bgcolor);
void st7735s_ShowString(uint16_t x,uint16_t y,const char *str,uint16_t color,uint16_t bgcolor);

/* 2 倍放大：8x16 → 16x32，用于时钟页大数字 */
void st7735s_ShowCharX2(uint16_t x,uint16_t y,char ch,uint16_t color,uint16_t bgcolor);
void st7735s_ShowStringX2(uint16_t x,uint16_t y,const char *str,uint16_t color,uint16_t bgcolor);
void st7735s_ShowNum(uint16_t x, uint16_t y,int32_t num,uint16_t color, uint16_t bgcolor);
void st7735s_ShowFloat(uint16_t x, uint16_t y,float num,uint8_t decimal,uint16_t color, uint16_t bgcolor);

void st7735s_DrawPoint(uint16_t x, uint16_t y, uint16_t color);
void st7735s_DrawLine(uint16_t x1, uint16_t y1,uint16_t x2, uint16_t y2,uint16_t color);
void st7735s_DrawRectangle(uint16_t x1, uint16_t y1,uint16_t x2, uint16_t y2,uint16_t color, uint8_t filled);

void st7735s_DrawCircle(uint16_t x, uint16_t y,uint16_t radius,uint16_t color, uint8_t filled);
void st7735s_Fill(uint16_t x1, uint16_t y1,uint16_t x2, uint16_t y2,uint16_t color);
void st7735s_ClearArea(uint16_t x1, uint16_t y1,uint16_t x2, uint16_t y2,uint16_t bgcolor);

void st7735s_ShowChinese(uint16_t x,uint16_t y,uint8_t index,uint16_t color,uint16_t bgcolor);
void st7735s_ShowChineseString(uint16_t x,uint16_t y,const uint8_t *text,uint8_t length,uint16_t color,uint16_t bgcolor);

#endif
