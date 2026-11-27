#include "stm32f4xx.h"                  // Device header
#include "cpu_tick.h"
#include "font.h"
#include "st7735s.h"
#include <stdlib.h>
#include "chinese_font.h"
//cs pb0,dc pb1,rst pe7,blk pe8,scl pa5,sda pa7

void st7735s_spi_init(void)
{
	RCC_APB2PeriphClockCmd(RCC_APB2Periph_SPI1, ENABLE);
	RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOA,ENABLE);
	RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOB,ENABLE);
	RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOE,ENABLE);
	
	GPIO_PinAFConfig(GPIOA,GPIO_PinSource5,GPIO_AF_SPI1);
	GPIO_PinAFConfig(GPIOA,GPIO_PinSource7,GPIO_AF_SPI1);
	
	GPIO_InitTypeDef GPIO_InitStruct;
	GPIO_InitStruct.GPIO_Mode = GPIO_Mode_AF;
	GPIO_InitStruct.GPIO_OType = GPIO_OType_PP;
	GPIO_InitStruct.GPIO_Pin = GPIO_Pin_5 | GPIO_Pin_7;
	GPIO_InitStruct.GPIO_PuPd = GPIO_PuPd_NOPULL;
	GPIO_InitStruct.GPIO_Speed = GPIO_Speed_100MHz;
	
	GPIO_Init(GPIOA,&GPIO_InitStruct);
	
	GPIO_InitStruct.GPIO_Mode = GPIO_Mode_OUT;
	GPIO_InitStruct.GPIO_OType = GPIO_OType_PP;
	GPIO_InitStruct.GPIO_Pin = GPIO_Pin_0 | GPIO_Pin_1;
	GPIO_InitStruct.GPIO_PuPd = GPIO_PuPd_NOPULL;
	GPIO_InitStruct.GPIO_Speed = GPIO_Speed_100MHz;
	
	GPIO_Init(GPIOB,&GPIO_InitStruct);
	
	GPIO_InitStruct.GPIO_Mode = GPIO_Mode_OUT;
	GPIO_InitStruct.GPIO_OType = GPIO_OType_PP;
	GPIO_InitStruct.GPIO_Pin = GPIO_Pin_7 | GPIO_Pin_8;
	GPIO_InitStruct.GPIO_PuPd = GPIO_PuPd_NOPULL;
	GPIO_InitStruct.GPIO_Speed = GPIO_Speed_100MHz;
	
	GPIO_Init(GPIOE,&GPIO_InitStruct);
	
	SPI_InitTypeDef SPI_InitStruct;
	
	SPI_InitStruct.SPI_BaudRatePrescaler = SPI_BaudRatePrescaler_4;
	SPI_InitStruct.SPI_CPHA = SPI_CPHA_1Edge;
	SPI_InitStruct.SPI_CPOL = SPI_CPOL_Low;
	SPI_InitStruct.SPI_CRCPolynomial = 7;
	SPI_InitStruct.SPI_DataSize = SPI_DataSize_8b;
	SPI_InitStruct.SPI_Direction = SPI_Direction_1Line_Tx;
	SPI_InitStruct.SPI_FirstBit = SPI_FirstBit_MSB;
	SPI_InitStruct.SPI_Mode = SPI_Mode_Master;
	SPI_InitStruct.SPI_NSS = SPI_NSS_Soft;
	
	SPI_Init(SPI1,&SPI_InitStruct);
	
	SPI_NSSInternalSoftwareConfig(SPI1,SPI_NSSInternalSoft_Set);
	SPI_Cmd(SPI1,ENABLE);
	//拉高cs
	GPIO_SetBits(GPIOB,GPIO_Pin_0);
	//拉高blk
	GPIO_SetBits(GPIOE,GPIO_Pin_8);
}


//cs pb0,dc pb1,rst pe7,blk pe8,scl pa7,sda pa5

void spi_Writedata(uint8_t data)
{
	while(SPI_GetFlagStatus(SPI1,SPI_I2S_FLAG_TXE ) == RESET);
	SPI_SendData(SPI1,data);
	while(SPI_GetFlagStatus(SPI1,SPI_I2S_FLAG_BSY ) == SET);
	
}

void st7735s_WriteCmd(uint8_t cmd)
{
	GPIO_ResetBits(GPIOB,GPIO_Pin_0);
	GPIO_ResetBits(GPIOB,GPIO_Pin_1);
	spi_Writedata(cmd);
	GPIO_SetBits(GPIOB,GPIO_Pin_0);
}

void st7735s_Writedata(uint8_t data)
{
	GPIO_ResetBits(GPIOB,GPIO_Pin_0);
	GPIO_SetBits(GPIOB,GPIO_Pin_1);
	spi_Writedata(data);
	GPIO_SetBits(GPIOB,GPIO_Pin_0);
}
void st7735s_Writedata16(uint16_t data)
{
	GPIO_ResetBits(GPIOB,GPIO_Pin_0);
	GPIO_SetBits(GPIOB,GPIO_Pin_1);
	spi_Writedata((uint8_t)(data >> 8));
	spi_Writedata((uint8_t)(data & 0xFF));
	GPIO_SetBits(GPIOB,GPIO_Pin_0);
}

void st7735s_Reset(void)
{
	GPIO_ResetBits(GPIOE,GPIO_Pin_7);
	cpu_delay_ms(10);
	GPIO_SetBits(GPIOE,GPIO_Pin_7);
	cpu_delay_ms(120);
}

static void st7735s_InitReg(void)
{
    /* 软件复位 */
    st7735s_WriteCmd(0x01);
    cpu_delay_ms(120);

    /* 退出睡眠模式（必须加，否则屏不亮） */
    st7735s_WriteCmd(0x11);
    cpu_delay_ms(120);

    /* 帧率控制 */
    st7735s_WriteCmd(0xB1);
    st7735s_Writedata(0x01);
    st7735s_Writedata(0x2C);
    st7735s_Writedata(0x2D);

    /* 显示反转控制 */
    st7735s_WriteCmd(0xB4);
    st7735s_Writedata(0x07);

    /* 电源控制1 */
    st7735s_WriteCmd(0xC0);
    st7735s_Writedata(0xA2);
    st7735s_Writedata(0x02);
    st7735s_Writedata(0x84);

    /* 电源控制2 */
    st7735s_WriteCmd(0xC1);
    st7735s_Writedata(0xC5);

    /* 电源控制3 */
    st7735s_WriteCmd(0xC2);
    st7735s_Writedata(0x0A);
    st7735s_Writedata(0x00);

    /* VCOM电压控制 */
    st7735s_WriteCmd(0xC5);
    st7735s_Writedata(0x0E);

    /* 内存访问控制（显示方向）
       0x00 = 竖屏正常
       0x60 = 横屏90度
       0xC0 = 竖屏180度
       0xA0 = 横屏270度 */
    st7735s_WriteCmd(0x36);
    st7735s_Writedata(0x00);

    /* 像素格式：16位RGB565 */
    st7735s_WriteCmd(0x3A);
    st7735s_Writedata(0x05);

    /* 正伽马校正 */
    st7735s_WriteCmd(0xE0);
    st7735s_Writedata(0x0F); st7735s_Writedata(0x1A);
    st7735s_Writedata(0x0F); st7735s_Writedata(0x18);
    st7735s_Writedata(0x2F); st7735s_Writedata(0x28);
    st7735s_Writedata(0x20); st7735s_Writedata(0x22);
    st7735s_Writedata(0x1F); st7735s_Writedata(0x1B);
    st7735s_Writedata(0x23); st7735s_Writedata(0x3C);
    st7735s_Writedata(0x00); st7735s_Writedata(0x07);
    st7735s_Writedata(0x02); st7735s_Writedata(0x10);

    /* 负伽马校正 */
    st7735s_WriteCmd(0xE1);
    st7735s_Writedata(0x0F); st7735s_Writedata(0x1B);
    st7735s_Writedata(0x0F); st7735s_Writedata(0x17);
    st7735s_Writedata(0x33); st7735s_Writedata(0x2C);
    st7735s_Writedata(0x29); st7735s_Writedata(0x2E);
    st7735s_Writedata(0x30); st7735s_Writedata(0x30);
    st7735s_Writedata(0x39); st7735s_Writedata(0x3F);
    st7735s_Writedata(0x00); st7735s_Writedata(0x07);
    st7735s_Writedata(0x03); st7735s_Writedata(0x10);

    /* 正常显示模式 */
    st7735s_WriteCmd(0x13);
    cpu_delay_ms(10);

    /* 开启显示输出 */
    st7735s_WriteCmd(0x29);
    cpu_delay_ms(10);
}

void st7735s_Init(void)
{
	st7735s_spi_init();
	st7735s_Reset();
	st7735s_InitReg();
	//GPIO_ResetBits(GPIOE,GPIO_Pin_8);
}

void st7735s_SetWindow(uint16_t x0,uint16_t y0,uint16_t x1,uint16_t y1)
{
	//设置列地址
	st7735s_WriteCmd(0x2A);
	st7735s_Writedata(x0 >> 8);
	st7735s_Writedata(x0 & 0xFF);
	st7735s_Writedata(x1 >> 8);
	st7735s_Writedata(x1 & 0xFF);
	
	//设置行地址
	st7735s_WriteCmd(0x2B);
	st7735s_Writedata(y0 >> 8);
	st7735s_Writedata(y0 & 0xFF);
	st7735s_Writedata(y1 >> 8);
	st7735s_Writedata(y1 & 0xFF);
	
	//写入显存连续发送
	st7735s_WriteCmd(0x2C);
}

void st7735s_FillRect(uint16_t x0,uint16_t y0,uint16_t x1,uint16_t y1,uint16_t color)
{
	/* 复用带裁剪与合法性检查的 Fill，避免越界写入显存 */
	st7735s_Fill(x0,y0,x1,y1,color);
}
void st7735s_Clear(uint16_t color)
{
    // ST7735S 常用模组：宽128，高160
    st7735s_SetWindow(0, 0, 127, 159);
    uint32_t total = 128 * 160;
    for(uint32_t i = 0; i < total; i++)
    {
        st7735s_Writedata16(color);
    }
}
void st7735s_ShowChar(uint16_t x,uint16_t y,char ch,uint16_t color,uint16_t bgcolor)
{
	uint8_t row;
	uint8_t col;
	uint8_t data;
	
	if(ch < 32 || ch >126)
	{
		return;
	}
		if(x > ST7735S_WIDTH - 8 || y > ST7735S_HEIGHT - 16)
	{
		return;
	}
	
	st7735s_SetWindow(x,y,x + 7,y +15);

	for(row = 0;row < 16;row ++)
	{
		data = ascii_8x16[ch - 32][row];
		for(col = 0;col < 8;col ++)
		{
			if(data&(0x80 >> col))
			{
				st7735s_Writedata16(color);
			}
			else
			{
				st7735s_Writedata16(bgcolor);
			}
		}
	}
	
	
	
}
/*
 * 2 倍放大字符：每个源像素画成 2x2 的方块，
 * 一次性设置 16x32 的窗口连续写入，比逐点画快很多。
 */
void st7735s_ShowCharX2(uint16_t x,uint16_t y,char ch,uint16_t color,uint16_t bgcolor)
{
	uint8_t row;
	uint8_t col;
	uint8_t data;
	uint16_t px;
	uint8_t pass;

	if(ch < 32 || ch > 126)
	{
		return;
	}

	if(x > ST7735S_WIDTH - 16 || y > ST7735S_HEIGHT - 32)
	{
		return;
	}

	st7735s_SetWindow(x,y,x + 15,y + 31);

	/* 每个源行输出两遍，横向上每个点也写两次，得到 2x2 放大 */
	for(row = 0;row < 16;row ++)
	{
		data = ascii_8x16[ch - 32][row];

		for(pass = 0;pass < 2;pass ++)
		{
			for(col = 0;col < 8;col ++)
			{
				px = (data & (0x80 >> col)) ? color : bgcolor;

				st7735s_Writedata16(px);
				st7735s_Writedata16(px);
			}
		}
	}
}

void st7735s_ShowStringX2(uint16_t x,uint16_t y,const char *str,uint16_t color,uint16_t bgcolor)
{
	while(*str != '\0')
	{
		if(x > ST7735S_WIDTH - 16)
		{
			break;
		}

		st7735s_ShowCharX2(x, y, *str, color, bgcolor);

		x += 16;
		str++;
	}
}

void st7735s_ShowString(uint16_t x,uint16_t y,const char *str,uint16_t color,uint16_t bgcolor)
{
	while(*str !='\0')
	{
		if(x > ST7735S_WIDTH - 8)
		{
			break;
		}
		st7735s_ShowChar( x, y,*str, color,bgcolor);
		
		x += 8;
			
		str++;
		
	}
}
void st7735s_ShowNum(uint16_t x, uint16_t y,
                     int32_t num,
                     uint16_t color, uint16_t bgcolor)
{
    uint8_t i = 0;
    uint8_t j;
    char str[12];
    uint32_t temp;

    // 判断是否为负数
    if (num < 0)
    {
        str[i++] = '-';
        temp = (uint32_t)(-(int64_t)num);
    }
    else
    {
        temp = (uint32_t)num;
    }

    // 提取各位数字，逆序存储
    do
    {
        str[i++] = temp % 10 + '0';
        temp /= 10;
    } while (temp > 0);

    // 将数字顺序调整
    for (j = 0; j < (i - (num < 0 ? 1 : 0)) / 2; j++)
    {
        char t = str[j + (num < 0 ? 1 : 0)];
        str[j + (num < 0 ? 1 : 0)] =
        str[i - 1 - j];
        str[i - 1 - j] = t;
    }

    // 逐个显示字符
    for (j = 0; j < i; j++)
    {
        st7735s_ShowChar(x + j * 8, y, str[j],
                         color, bgcolor);
    }
}

/**
 * @brief 显示浮点数
 * @param x       起始X坐标
 * @param y       起始Y坐标
 * @param num     要显示的浮点数
 * @param decimal 小数位数（0~3）
 * @param color   字体颜色
 * @param bgcolor 背景颜色
 */
void st7735s_ShowFloat(uint16_t x, uint16_t y,
                       float num,
                       uint8_t decimal,
                       uint16_t color, uint16_t bgcolor)
{
    uint32_t scale = 1;
    uint64_t value;
    uint8_t i;

    // 限制小数位数
    if (decimal > 3)
    {
        decimal = 3;
    }

    // 计算小数倍率
    for (i = 0; i < decimal; i++)
    {
        scale *= 10;
    }

    // 处理负数并进行四舍五入
    if (num < 0)
    {
        st7735s_ShowChar(x, y, '-', color, bgcolor);
        x += 8;
        num = -num;
    }

    value = (uint64_t)(num * scale + 0.5f);

    // 显示整数部分
    st7735s_ShowNum(x, y, value / scale, color, bgcolor);

    // 显示小数点
    if (decimal > 0)
    {
        uint32_t integer = value / scale;
        uint8_t int_len = 1;

        while (integer >= 10)
        {
            integer /= 10;
            int_len++;
        }

        x += int_len * 8;

        st7735s_ShowChar(x, y, '.', color, bgcolor);

        // 显示小数部分，保留前导零
        x += 8;

        for (i = 0; i < decimal; i++)
        {
            uint32_t divisor = scale / 10;
            uint32_t digit = (value % scale) / divisor;

            st7735s_ShowChar(x, y, digit + '0',
                             color, bgcolor);

            x += 8;
            scale = divisor;
        }
    }
}
/**
 * @brief 绘制单个像素
 */
void st7735s_DrawPoint(uint16_t x, uint16_t y, uint16_t color)
{
    if(x >= ST7735S_WIDTH || y >= ST7735S_HEIGHT)
        return;

    st7735s_SetWindow(x, y, x, y);
    st7735s_Writedata16(color);
}


/**
 * @brief 填充矩形区域
 */
void st7735s_Fill(uint16_t x1, uint16_t y1,uint16_t x2, uint16_t y2,uint16_t color)
{
    uint32_t i;
	uint32_t count;

    if(x1 > x2 || y1 > y2)
        return;

    if(x1 >= ST7735S_WIDTH || y1 >= ST7735S_HEIGHT)
        return;

    if(x2 >= ST7735S_WIDTH)
        x2 = ST7735S_WIDTH - 1;

    if(y2 >= ST7735S_HEIGHT)
        y2 = ST7735S_HEIGHT - 1;

    st7735s_SetWindow(x1, y1, x2, y2);

    count = (uint32_t)(x2 - x1 + 1) * (y2 - y1 + 1);

    for(i = 0; i < count; i++)
	{
		st7735s_Writedata16(color);
	}
}


/**
 * @brief 清除指定区域
 */
void st7735s_ClearArea(uint16_t x1, uint16_t y1,uint16_t x2, uint16_t y2,uint16_t bgcolor)
{
    st7735s_Fill(x1, y1, x2, y2, bgcolor);
}


/**
 * @brief 绘制任意方向直线
 * 使用 Bresenham 算法
 */
void st7735s_DrawLine(uint16_t x1, uint16_t y1,uint16_t x2, uint16_t y2,uint16_t color)
{
    int32_t dx, dy;
    int32_t sx, sy;
    int32_t err, e2;

    int32_t x = x1;
    int32_t y = y1;

    dx = abs((int)x2 - (int)x1);
    dy = abs((int)y2 - (int)y1);

    sx = (x1 < x2) ? 1 : -1;
    sy = (y1 < y2) ? 1 : -1;

    err = dx - dy;

    while(1)
    {
        st7735s_DrawPoint((uint16_t)x, (uint16_t)y, color);

        if(x == x2 && y == y2)
            break;

        e2 = 2 * err;

        if(e2 > -dy)
        {
            err -= dy;
            x += sx;
        }

        if(e2 < dx)
        {
            err += dx;
            y += sy;
        }
    }
}


/**
 * @brief 绘制矩形
 * filled = 0：空心矩形
 * filled = 1：实心矩形
 */
void st7735s_DrawRectangle(uint16_t x1, uint16_t y1,uint16_t x2, uint16_t y2,uint16_t color, uint8_t filled)
{
    if(x1 > x2 || y1 > y2)
        return;

    if(filled)
    {
        st7735s_Fill(x1, y1, x2, y2, color);
    }
    else
    {
        st7735s_DrawLine(x1, y1, x2, y1, color);
        st7735s_DrawLine(x1, y2, x2, y2, color);
        st7735s_DrawLine(x1, y1, x1, y2, color);
        st7735s_DrawLine(x2, y1, x2, y2, color);
    }
}

/* 带边界检查的有符号坐标画点 */
static void st7735s_DrawPointSigned(int32_t x, int32_t y, uint16_t color)
{
    if(x < 0 || x >= ST7735S_WIDTH ||
       y < 0 || y >= ST7735S_HEIGHT)
    {
        return;
    }

    st7735s_DrawPoint((uint16_t)x, (uint16_t)y, color);
}


/* 绘制水平线段，自动裁剪屏幕边界 */
static void st7735s_DrawHLineSigned(int32_t x1,
                                    int32_t x2,
                                    int32_t y,
                                    uint16_t color)
{
    int32_t x;
    int32_t temp;

    if(y < 0 || y >= ST7735S_HEIGHT)
    {
        return;
    }

    if(x1 > x2)
    {
        temp = x1;
        x1 = x2;
        x2 = temp;
    }

    if(x1 < 0)
    {
        x1 = 0;
    }

    if(x2 >= ST7735S_WIDTH)
    {
        x2 = ST7735S_WIDTH - 1;
    }

    for(x = x1; x <= x2; x++)
    {
        st7735s_DrawPointSigned(x, y, color);
    }
}
/**
 * @brief 绘制圆形
 * filled = 0：空心圆
 * filled = 1：实心圆
 * 使用中点圆算法
 */
void st7735s_DrawCircle(uint16_t x, uint16_t y,
                        uint16_t radius,
                        uint16_t color, uint8_t filled)
{
    int32_t a = 0;
    int32_t b = radius;
    int32_t d = 1 - (int32_t)radius;

    int32_t cx = x;
    int32_t cy = y;

    while(a <= b)
    {
        if(filled)
        {
            st7735s_DrawHLineSigned(cx-a, cx+a, cy-b, color);
            st7735s_DrawHLineSigned(cx-a, cx+a, cy+b, color);

            st7735s_DrawHLineSigned(cx-b, cx+b, cy-a, color);
            st7735s_DrawHLineSigned(cx-b, cx+b, cy+a, color);
        }
        else
        {
            st7735s_DrawPointSigned(cx+a, cy+b, color);
            st7735s_DrawPointSigned(cx-a, cy+b, color);

            st7735s_DrawPointSigned(cx+a, cy-b, color);
            st7735s_DrawPointSigned(cx-a, cy-b, color);

            st7735s_DrawPointSigned(cx+b, cy+a, color);
            st7735s_DrawPointSigned(cx-b, cy+a, color);

            st7735s_DrawPointSigned(cx+b, cy-a, color);
            st7735s_DrawPointSigned(cx-b, cy-a, color);
        }

        a++;

        if(d < 0)
        {
            d += 2 * a + 1;
        }
        else
        {
            b--;
            d += 2 * (a-b) + 1;
        }
    }
}
void st7735s_ShowChinese(uint16_t x,uint16_t y,uint8_t index,uint16_t color,uint16_t bgcolor)
{
	uint8_t row;
	uint8_t col;
	uint8_t data;
	
	if(index >=CHINESE_FONT_COUNT)
		return;
	if(x > ST7735S_WIDTH - 16 || y > ST7735S_HEIGHT - 16)
		return;
	st7735s_SetWindow(x,y,x + 15,y +15);
	
	for(row = 0;row < 16;row++)
	{
		for(col = 0;col < 16;col ++)
		{
			data = ChineseFont[index][row * 2 + col /8];
			
			if(data & (0x80 >> (col % 8)))
				st7735s_Writedata16(color);
			else
				st7735s_Writedata16(bgcolor);
		}
	}
	
}	

void st7735s_ShowChineseString(uint16_t x,uint16_t y,const uint8_t *text,uint8_t length,uint16_t color,uint16_t bgcolor)
{
	uint8_t i;
	uint32_t current_x;
	
	if(text == 0)
		return;
	for(i = 0;i < length;i++)
	{
		current_x = (uint32_t)x + (uint32_t)i * 16;
		if(current_x + 16 > ST7735S_WIDTH)
			break;
	st7735s_ShowChinese((uint16_t)current_x,y, text[i],color, bgcolor);
	}
	
}

