#ifndef __WEATHER_ICON_H__
#define __WEATHER_ICON_H__

#include <stdint.h>
#include "weather_page.h"      /* WEATHER_xxx 分类 */

/*
 * 44x44 天气图标，全部用画圆 / 画矩形 / 画线拼出来，
 * 不占字模空间，也不用带图片数组（省 Flash，还能任意改颜色）。
 */
#define ICON_SIZE   44

void WeatherIcon_Draw(uint16_t x, uint16_t y, uint8_t category);

#endif
