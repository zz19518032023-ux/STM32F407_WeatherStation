#ifndef __USART2_H__
#define __USART2_H__
#include "stm32f4xx.h"                  // Device header
#include <stdint.h>

void USART2_Init(uint32_t baudrate);

void USART2_SendByte(uint8_t data);

void USART2_SendString(const char *str);

uint8_t USART2_ReadByte(uint8_t *data);

uint32_t USART2_GetRxOverflowCount(void);
void USART2_SendData(const uint8_t *data, uint16_t length);

#endif
