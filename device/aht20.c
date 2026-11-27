#include "stm32f4xx.h"                  // Device header
#include "aht20.h"
#include "i2c.h"
#include "cpu_tick.h"

#define AHT20_STATUS_BUSY    0X80
#define AHT20_STATUS_CAL     0X08 //校准使能位

#define AHT20_CMD_INIT       0XBE
#define AHT20_CMD_MEASURE    0XAC

#define AHT20_RAW_MAX        1048576.0f


static uint8_t AHT20_ReadStatus(uint8_t *status)
{
	if(status == 0)
	{
		return 0;
	}
	
	return I2C1_ReadBytes(AHT20_I2C_ADDRESS,status,1);
}

uint8_t AHT20_Init(void)
{
	uint8_t status;
	uint8_t command[3];
	
	/* 初始化 I2C1（GPIO/外设时钟/I2C 时序），必须在任何 I2C 访问之前 */
	AHT20_I2C_Init();
	
	//等待传感器上电稳定
	cpu_delay_ms(40);
	
	if(!AHT20_ReadStatus(&status))
	{
		return 0;
	}
	if((status &AHT20_STATUS_CAL) == 0)
	{
		command[0] = AHT20_CMD_INIT;
		command[1] = 0x08;
		command[2] = 0x00;
		
		if(!I2C1_WriteBytes(AHT20_I2C_ADDRESS,command,3))
		{
			return 0;
		}
		//等待校准初始化完成
		cpu_delay_ms(10);
		//再次检查校准
		if(!AHT20_ReadStatus(&status))
		{
			return 0;
		}
		if((status & AHT20_STATUS_CAL) == 0)
		{
			return 0;
		}
	}
	return 1;
}
uint8_t AHT20_ReadData(float *temperature,float *humidity)
{
	uint8_t command[3];
	uint8_t data[6];
	uint8_t status;
	uint8_t i;
	
	uint32_t raw_humidity;
	uint32_t raw_temperature;
	
	if(temperature == 0 || humidity == 0)
	{
		return 0;
	}
	command[0] = AHT20_CMD_MEASURE;
	command[1] = 0x33;
	command[2] = 0x00;
	
	if(!I2C1_WriteBytes(AHT20_I2C_ADDRESS,command,3))
	{
		return 0;
	}
	
	cpu_delay_ms(80);
	
	for(i = 0; i < 20; i++)
	{
		if(!AHT20_ReadStatus(&status))
		{
			return 0;
		}

		if((status & AHT20_STATUS_BUSY) == 0)
		{
			break;
		}

		cpu_delay_ms(5);
	}

	/* 判断测量是否超时 */
	if(status & AHT20_STATUS_BUSY)
	{
		return 0;
	}

	/* 读取6字节数据 */
	if(!I2C1_ReadBytes(AHT20_I2C_ADDRESS, data, 6))
	{
		return 0;
	}

	/* 检查本次读取的数据状态 */
	if(data[0] & AHT20_STATUS_BUSY)
	{
		return 0;
	}
	raw_humidity =((uint32_t)data[1] << 12 | (uint32_t)data[2] << 4 |(uint32_t)data[3] >> 4);
	raw_temperature = (((uint32_t)data[3] & 0x0F) << 16 | (uint32_t)data[4] << 8 | (uint32_t)data[5]);
	
	*humidity = (float)raw_humidity * 100.0f / AHT20_RAW_MAX;
	*temperature = (float)raw_temperature * 200.0f / AHT20_RAW_MAX - 50.0f;
	
	return 1;


}







