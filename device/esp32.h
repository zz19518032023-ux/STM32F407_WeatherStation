
#ifndef __ESP32_H__
#define __ESP32_H__

#include "stm32f4xx.h"
#include <stdint.h>
#include "rtc.h"
#define ESP32_RESPONSE_SIZE 512

typedef enum
{
    ESP32_RESULT_OK = 0,
    ESP32_RESULT_ERROR,
    ESP32_RESULT_TIMEOUT,
    ESP32_RESULT_OVERFLOW,
    ESP32_RESULT_INVALID
} ESP32_Result;

typedef struct
{
    uint8_t at_ready;

    uint8_t firmware_query_ok;

    uint8_t wifi_state_query_ok;
    uint8_t wifi_connected;
    uint8_t wifi_info_query_ok;

    uint8_t ip_query_ok;
    uint8_t ntp_config_query_ok;
    uint8_t ntp_time_query_ok;

    /* 模块实际生效的 SNTP 时区（小时），由 AT+CIPSNTPCFG? 回读，调试用 */
    int8_t  ntp_timezone;

    char wifi_ssid[32];

    char ip_address[20];
    char gateway[20];
    char netmask[20];

    char ntp_time[40];

    uint32_t rx_overflow_count;

} ESP32_DataTypeDef;

/* 初始化 */
void ESP32_Init(uint32_t baudrate);

/* 发送AT指令并等待响应 */
ESP32_Result ESP32_SendCommand(const char *command,uint32_t timeout_ms);

/* 获取最近一次AT响应 */
const char *ESP32_GetLastResponse(void);

/* 执行七项基础检测 */
void ESP32_RunDiagnostics(void);

/* 设置SNTP时区（东八区）与服务器，避免模块返回UTC时间 */
uint8_t ESP32_ConfigNTP(void);

/* 获取ESP32解析后的数据 */
ESP32_DataTypeDef *ESP32_GetData(void);

uint8_t ESP32_GetNetworkTime(RTC_TimeTypeDef *time,RTC_DateTypeDef *date);
/* 配置并保存 Wi-Fi 自动重连参数 */
uint8_t ESP32_ConfigWiFiReconnect(void);

/* 轻量查询 Wi-Fi 连接状态 */
uint8_t ESP32_CheckWiFi(void);

#endif
