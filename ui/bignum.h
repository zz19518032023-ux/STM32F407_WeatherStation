#ifndef __BIGNUM_H__
#define __BIGNUM_H__

#include <stdint.h>

/*
 * 15x28 大号数字，用于时钟和温度的"主视觉"。
 *
 * 只支持 0-9 和 : . - 三种符号，其余字符画成空白。
 * 一个字符宽 15 像素：时钟的 HH:MM:SS 是 8 个字符 = 120 像素。
 */
#define BIGNUM_W    15
#define BIGNUM_H    28

void BigNum_Draw(uint16_t x, uint16_t y, const char *str,
                 uint16_t color, uint16_t bgcolor);

/* 字符串像素宽度，用于居中排版 */
uint16_t BigNum_TextWidth(const char *str);

#endif
