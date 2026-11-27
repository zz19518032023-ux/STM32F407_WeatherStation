#ifndef __WEATHER_PAGE_H
#define __WEATHER_PAGE_H

#include <stdint.h>
#include "weather_service.h"   /* WEATHER_xxx 分类定义在业务层 */

void WeatherPage_Show(void);
void WeatherPage_Update(void);

#endif
