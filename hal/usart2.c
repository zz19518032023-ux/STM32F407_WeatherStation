
#include "usart2.h"

/* USART2 接收环形缓冲区 */
#define USART2_RX_BUFFER_SIZE 256

static volatile uint8_t usart2_rx_buffer[USART2_RX_BUFFER_SIZE];

static volatile uint16_t usart2_rx_head = 0;
static volatile uint16_t usart2_rx_tail = 0;

static volatile uint32_t usart2_rx_overflow_count = 0;

/*
 * USART2 初始化
 *
 * PA2 -> USART2_TX
 * PA3 -> USART2_RX
 *
 * 默认假设系统时钟配置正确，
 * USART2 外设时钟位于 APB1。
 */
void USART2_Init(uint32_t baudrate)
{
    GPIO_InitTypeDef GPIO_InitStructure;
    USART_InitTypeDef USART_InitStructure;
    NVIC_InitTypeDef NVIC_InitStructure;

    /* 1. 开启 GPIOA 和 USART2 时钟 */
    RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOA, ENABLE);
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_USART2, ENABLE);

    /* 2. 配置 PA2、PA3 为复用功能 */
    GPIO_PinAFConfig(GPIOA, GPIO_PinSource2, GPIO_AF_USART2);
    GPIO_PinAFConfig(GPIOA, GPIO_PinSource3, GPIO_AF_USART2);

    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_2 | GPIO_Pin_3;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_InitStructure.GPIO_OType = GPIO_OType_PP;
    GPIO_InitStructure.GPIO_PuPd = GPIO_PuPd_UP;
    GPIO_Init(GPIOA, &GPIO_InitStructure);

    /* 3. USART2 参数配置 */
    USART_InitStructure.USART_BaudRate = baudrate;
    USART_InitStructure.USART_WordLength = USART_WordLength_8b;
    USART_InitStructure.USART_StopBits = USART_StopBits_1;
    USART_InitStructure.USART_Parity = USART_Parity_No;
    USART_InitStructure.USART_Mode = USART_Mode_Rx | USART_Mode_Tx;
    USART_InitStructure.USART_HardwareFlowControl =
        USART_HardwareFlowControl_None;

    USART_Init(USART2, &USART_InitStructure);

    /* 4. 配置中断优先级 */
    NVIC_InitStructure.NVIC_IRQChannel = USART2_IRQn;
    NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 2;
    NVIC_InitStructure.NVIC_IRQChannelSubPriority = 2;
    NVIC_InitStructure.NVIC_IRQChannelCmd = ENABLE;
    NVIC_Init(&NVIC_InitStructure);

    /* 5. 开启接收非空中断 */
    USART_ITConfig(USART2, USART_IT_RXNE, ENABLE);

    /* 6. 使能 USART2 */
    USART_Cmd(USART2, ENABLE);
}

/* 发送一个字节 */
void USART2_SendByte(uint8_t data)
{
    while (USART_GetFlagStatus(USART2, USART_FLAG_TXE) == RESET)
    {
    }

    USART_SendData(USART2, data);
}

/* 发送指定长度的数据 */
void USART2_SendData(const uint8_t *data, uint16_t length)
{
    uint16_t i;

    if (data == 0)
    {
        return;
    }

    for (i = 0; i < length; i++)
    {
        USART2_SendByte(data[i]);
    }

    /* 等待最后一个字节真正发送完成 */
    while (USART_GetFlagStatus(USART2, USART_FLAG_TC) == RESET)
    {
    }
}

/* 发送字符串 */
void USART2_SendString(const char *str)
{
    if (str == 0)
    {
        return;
    }

    while (*str != '\0')
    {
        USART2_SendByte((uint8_t)*str);
        str++;
    }

    while (USART_GetFlagStatus(USART2, USART_FLAG_TC) == RESET)
    {
    }
}

/* 接收缓冲区读取一个字节 */
uint8_t USART2_ReadByte(uint8_t *data)
{
    uint16_t tail;

    if (data == 0)
    {
        return 0;
    }

    tail = usart2_rx_tail;

    if (tail == usart2_rx_head)
    {
        return 0;
    }

    *data = usart2_rx_buffer[tail];

    tail++;
    if (tail >= USART2_RX_BUFFER_SIZE)
    {
        tail = 0;
    }

    usart2_rx_tail = tail;

    return 1;
}

/* 获取接收缓冲区溢出次数 */
uint32_t USART2_GetRxOverflowCount(void)
{
    return usart2_rx_overflow_count;
}

/*
 * USART2 中断服务函数
 *
 * 收到数据后，将字节放入环形缓冲区。
 * 主循环通过 USART2_ReadByte() 取出数据。
 */
void USART2_IRQHandler(void)
{
    uint8_t data;
    uint16_t next_head;

    if (USART_GetITStatus(USART2, USART_IT_RXNE) != RESET)
    {
        data = (uint8_t)USART_ReceiveData(USART2);

        next_head = usart2_rx_head + 1;

        if (next_head >= USART2_RX_BUFFER_SIZE)
        {
            next_head = 0;
        }

        if (next_head != usart2_rx_tail)
        {
            usart2_rx_buffer[usart2_rx_head] = data;
            usart2_rx_head = next_head;
        }
        else
        {
            /* 缓冲区已满，丢弃新数据并记录 */
            usart2_rx_overflow_count++;
        }
    }

    /*
     * 发生过载或噪声错误时，读取 DR 可以清除
     * 部分接收错误状态；正常接收流程不受影响。
     */
    if (USART_GetFlagStatus(USART2, USART_FLAG_ORE) != RESET)
    {
        data = (uint8_t)USART_ReceiveData(USART2);
    }
}
