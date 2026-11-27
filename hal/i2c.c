#include "stm32f4xx.h"                  // Device header
#include "i2c.h"
#include "cpu_tick.h"

#define I2C_TIMEOUT    100000


static uint8_t I2C1_WaitFlag(uint32_t flag,FlagStatus status)
{
	uint32_t timeout = I2C_TIMEOUT;
	while(I2C_GetFlagStatus(I2C1,flag)!=status)
	{
		if(timeout-- == 0)
		{
			return 0;
		}
	}
	return 1;
}

/*
 * 等待地址阶段结束。
 * 返回 1：收到 ACK（ADDR 置位）
 * 返回 0：收到 NACK（AF 置位）或超时
 *
 * 原来只等 ADDR，从机不应答时只能靠 100000 次轮询超时，
 * 单次调用会阻塞数百毫秒；这里改为 AF 一置位立即返回。
 */
static uint8_t I2C1_WaitAddrOrNack(void)
{
	uint32_t timeout = I2C_TIMEOUT;

	while(timeout--)
	{
		if(I2C_GetFlagStatus(I2C1,I2C_FLAG_ADDR) == SET)
		{
			return 1;
		}

		if(I2C_GetFlagStatus(I2C1,I2C_FLAG_AF) == SET)
		{
			return 0;
		}
	}

	return 0;
}

static void I2C1_ClearADDR(void)
{
	(void)I2C1->SR1;
	(void)I2C1->SR2;
}

static void I2C1_Stop(void)
{
	if(I2C_GetFlagStatus(I2C1,I2C_FLAG_AF) == SET)
	{
		I2C_ClearFlag(I2C1,I2C_FLAG_AF);
	}
	I2C_GenerateSTOP(I2C1,ENABLE);
	I2C_AcknowledgeConfig(I2C1,ENABLE);
}

/*
 * 总线恢复。
 * 从机异常（掉电、热插拔、复位中）把 SDA 拉低后，I2C_FLAG_BUSY 会一直为 1，
 * 之后所有传输都会失败且无法自愈。这里用 GPIO 手动输出 9 个 SCL 脉冲，
 * 迫使从机把剩余数据位移出并释放 SDA，再补一个 STOP，最后重新初始化 I2C。
 */
static void I2C1_BusRecover(void)
{
	GPIO_InitTypeDef GPIO_InitStruct;
	uint8_t i;

	I2C_Cmd(I2C1,DISABLE);
	I2C_DeInit(I2C1);

	GPIO_InitStruct.GPIO_Pin = GPIO_Pin_6 | GPIO_Pin_7;
	GPIO_InitStruct.GPIO_Mode = GPIO_Mode_OUT;
	GPIO_InitStruct.GPIO_OType = GPIO_OType_OD;
	GPIO_InitStruct.GPIO_PuPd = GPIO_PuPd_UP;
	GPIO_InitStruct.GPIO_Speed = GPIO_Speed_50MHz;
	GPIO_Init(GPIOB,&GPIO_InitStruct);

	GPIO_SetBits(GPIOB,GPIO_Pin_6 | GPIO_Pin_7);
	cpu_delay_us(10);

	/* 9 个时钟脉冲，让从机把 1 字节数据全部移出 */
	for(i = 0;i < 9;i++)
	{
		GPIO_ResetBits(GPIOB,GPIO_Pin_6);
		cpu_delay_us(5);
		GPIO_SetBits(GPIOB,GPIO_Pin_6);
		cpu_delay_us(5);
	}

	/* STOP：SCL 高电平期间 SDA 由低变高 */
	GPIO_ResetBits(GPIOB,GPIO_Pin_7);
	cpu_delay_us(5);
	GPIO_SetBits(GPIOB,GPIO_Pin_6);
	cpu_delay_us(5);
	GPIO_SetBits(GPIOB,GPIO_Pin_7);
	cpu_delay_us(5);

	/* 引脚切回复用功能并重新初始化 I2C1 */
	AHT20_I2C_Init();
}

void AHT20_I2C_Init(void)
{

	RCC_APB1PeriphClockCmd(RCC_APB1Periph_I2C1,ENABLE);
	RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOB, ENABLE);

	I2C_DeInit(I2C1);

	GPIO_PinAFConfig(GPIOB,GPIO_PinSource6,GPIO_AF_I2C1);
	GPIO_PinAFConfig(GPIOB,GPIO_PinSource7,GPIO_AF_I2C1);

	GPIO_InitTypeDef GPIO_InitStruct;
	GPIO_InitStruct.GPIO_Mode = GPIO_Mode_AF;
	GPIO_InitStruct.GPIO_OType = GPIO_OType_OD;
	GPIO_InitStruct.GPIO_Pin = GPIO_Pin_6 | GPIO_Pin_7;
	GPIO_InitStruct.GPIO_PuPd = GPIO_PuPd_UP;
	GPIO_InitStruct.GPIO_Speed = GPIO_Speed_50MHz;
	GPIO_Init(GPIOB,&GPIO_InitStruct);

	I2C_InitTypeDef I2C_InitStruct;
	I2C_InitStruct.I2C_Ack = I2C_Ack_Enable;
	I2C_InitStruct.I2C_AcknowledgedAddress = I2C_AcknowledgedAddress_7bit;
	I2C_InitStruct.I2C_ClockSpeed = 100000;
	I2C_InitStruct.I2C_DutyCycle = I2C_DutyCycle_2;
	I2C_InitStruct.I2C_Mode = I2C_Mode_I2C;
	I2C_InitStruct.I2C_OwnAddress1 = 0x00;
	I2C_Init(I2C1,&I2C_InitStruct);

	I2C_Cmd(I2C1,ENABLE);

}

uint8_t I2C1_CheckDevice(uint8_t address)
{
	if(!I2C1_WaitFlag(I2C_FLAG_BUSY,RESET))
	{
		I2C1_BusRecover();

		if(!I2C1_WaitFlag(I2C_FLAG_BUSY,RESET))
		{
			return 0;
		}
	}

	I2C_GenerateSTART(I2C1,ENABLE);

	if(!I2C1_WaitFlag(I2C_FLAG_SB,SET))
	{
		I2C1_Stop();
		return 0;
	}
	I2C_Send7bitAddress(I2C1,address,I2C_Direction_Transmitter);

	if(!I2C1_WaitAddrOrNack())
	{
		I2C1_Stop();
		return 0;
	}

	I2C1_ClearADDR();
	I2C_GenerateSTOP(I2C1,ENABLE);

	return 1;
}

uint8_t I2C1_WriteBytes(uint8_t address,const uint8_t *data,uint8_t length)
{
	uint8_t i;

	if(data == 0 || length == 0)
	{
		return 0;
	}

	if(!I2C1_WaitFlag(I2C_FLAG_BUSY,RESET))
	{
		I2C1_BusRecover();

		if(!I2C1_WaitFlag(I2C_FLAG_BUSY,RESET))
		{
			return 0;
		}
	}

	I2C_GenerateSTART(I2C1,ENABLE);

	if(!I2C1_WaitFlag(I2C_FLAG_SB,SET))
	{
		I2C1_Stop();
		return 0;
	}
	I2C_Send7bitAddress(I2C1,address,I2C_Direction_Transmitter);

	if(!I2C1_WaitAddrOrNack())
	{
		I2C1_Stop();
		return 0;
	}

	I2C1_ClearADDR();

	for(i = 0;i < length;i++)
	{
		if(!I2C1_WaitFlag(I2C_FLAG_TXE,SET))
		{
			I2C1_Stop();
			return 0;
		}
		I2C_SendData(I2C1,data[i]);
	}
	if(!I2C1_WaitFlag(I2C_FLAG_BTF,SET))
	{
		I2C1_Stop();
		return 0;
	}

	I2C_GenerateSTOP(I2C1,ENABLE);
	return 1;
}

uint8_t I2C1_ReadBytes(uint8_t address,uint8_t *data,uint8_t length)
{
	uint8_t i = 0;
	uint8_t remaining = length;

	if(data == 0 || length == 0)
	{
		return 0;
	}

	if(!I2C1_WaitFlag(I2C_FLAG_BUSY,RESET))
	{
		I2C1_BusRecover();

		if(!I2C1_WaitFlag(I2C_FLAG_BUSY,RESET))
		{
			return 0;
		}
	}

	I2C_AcknowledgeConfig(I2C1,ENABLE);

	I2C_GenerateSTART(I2C1,ENABLE);

	if(!I2C1_WaitFlag(I2C_FLAG_SB,SET))
	{
		I2C1_Stop();
		return 0;
	}
	I2C_Send7bitAddress(I2C1,address,I2C_Direction_Receiver);

	if(!I2C1_WaitAddrOrNack())
	{
		I2C1_Stop();
		return 0;
	}

	if(length == 1)
	{
		I2C_AcknowledgeConfig(I2C1,DISABLE);
		I2C1_ClearADDR();
		I2C_GenerateSTOP(I2C1,ENABLE);

		if(!I2C1_WaitFlag(I2C_FLAG_RXNE,SET))
		{
			I2C1_Stop();
			return 0;
		}
		data[0] = I2C_ReceiveData(I2C1);

		I2C_AcknowledgeConfig(I2C1,ENABLE);

		return 1;
	}

	if(length == 2)
	{
		I2C_NACKPositionConfig(I2C1, I2C_NACKPosition_Next);
		I2C_AcknowledgeConfig(I2C1,DISABLE);
		I2C1_ClearADDR();

		if(!I2C1_WaitFlag(I2C_FLAG_BTF,SET))
		{
			I2C1_Stop();
			I2C_NACKPositionConfig(I2C1, I2C_NACKPosition_Current);
			return 0;
		}
		I2C_GenerateSTOP(I2C1,ENABLE);

		data[0] = I2C_ReceiveData(I2C1);
		data[1] = I2C_ReceiveData(I2C1);
		I2C_NACKPositionConfig(I2C1, I2C_NACKPosition_Current);
		I2C_AcknowledgeConfig(I2C1,ENABLE);

		return 1;
	}

	/* 3 字节及以上：先顺序读，最后 3 字节按 N-1/N 时序收尾 */
	I2C1_ClearADDR();

	while(remaining > 3)
	{
		if(!I2C1_WaitFlag(I2C_FLAG_RXNE,SET))
		{
			I2C1_Stop();
			I2C_AcknowledgeConfig(I2C1,ENABLE);
			return 0;
		}

		data[i++] = I2C_ReceiveData(I2C1);
		remaining--;
	}

	if(!I2C1_WaitFlag(I2C_FLAG_BTF,SET))
	{
		I2C1_Stop();
		I2C_AcknowledgeConfig(I2C1,ENABLE);
		return 0;
	}

	I2C_AcknowledgeConfig(I2C1,DISABLE);

	data[i++] = I2C_ReceiveData(I2C1);

	if(!I2C1_WaitFlag(I2C_FLAG_BTF,SET))
	{
		I2C1_Stop();
		I2C_AcknowledgeConfig(I2C1,ENABLE);
		return 0;
	}

	I2C_GenerateSTOP(I2C1,ENABLE);

	data[i++] = I2C_ReceiveData(I2C1);
	data[i++] = I2C_ReceiveData(I2C1);

	I2C_AcknowledgeConfig(I2C1,ENABLE);

	return 1;
}
