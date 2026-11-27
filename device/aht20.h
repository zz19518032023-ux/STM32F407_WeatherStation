#ifndef __AHT20_H__
#define __AHT20_H__

#include "stm32f4xx.h"

uint8_t AHT20_Init(void);

uint8_t AHT20_ReadData(float *temperature,float *humidity);




#endif
