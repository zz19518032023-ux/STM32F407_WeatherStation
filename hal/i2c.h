#ifndef __I2C_H__
#define __I2C_H__
#include "stm32f4xx.h"                  // Device header
#define AHT20_I2C_ADDRESS    0x70

void AHT20_I2C_Init(void);
uint8_t I2C1_CheckDevice(uint8_t address);
uint8_t I2C1_WriteBytes(uint8_t address,const uint8_t *data,uint8_t length);
uint8_t I2C1_ReadBytes(uint8_t address,uint8_t *data,uint8_t length);



#endif
