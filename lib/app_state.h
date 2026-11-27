#ifndef __APP_STATE_H__
#define __APP_STATE_H__

#include <stdint.h>

/*
 * 全局只读数据快照。
 *
 * main.c 负责采集（读 RTC / AHT20 / ESP32 状态 / 天气结果）并写进来，
 * 各个页面只从这里读，不再直接操作外设 —— 页面刷新就不会触发 I2C 或 AT 指令。
 */
typedef struct
{
    /* ---------- 时间 ---------- */
    uint8_t  rtc_ok;        /* RTC 外设在走 */
    uint8_t  ntp_ok;        /* 最近一次网络校时成功 */
    uint8_t  hour;
    uint8_t  minute;
    uint8_t  second;
    uint16_t year;
    uint8_t  month;
    uint8_t  day;
    uint8_t  weekday;       /* 1 = 周一 ... 7 = 周日 */

    /* ---------- 室内环境（AHT20） ---------- */
    uint8_t  aht_ok;
    float    indoor_temp;
    int32_t  indoor_hum;

    /* ---------- 网络 ---------- */
    uint8_t  esp_ok;        /* AT 链路正常 */
    uint8_t  wifi_ok;
    char     ssid[24];
    char     ip[16];

    /* ---------- 室外天气（和风） ---------- */
    uint8_t  weather_valid;
    uint8_t  weather_cat;       /* WeatherCategory */
    int16_t  outdoor_temp;
    int32_t  outdoor_hum;
    char     weather_text[16];
    uint8_t  weather_result;    /* HTTP_Result，失败时用于显示短码 */
    uint16_t weather_ok_cnt;
    uint16_t weather_fail_cnt;
    uint8_t  weather_upd_hour;  /* 最近一次取到天气的时刻，用于显示"更新 hh:mm" */
    uint8_t  weather_upd_min;

    /* ---------- 系统 ---------- */
    uint32_t uptime_s;

    /* ---------- 请求标志 ---------- */
    uint8_t  weather_refresh_req;   /* 按键要求立即刷新天气，由主循环消费 */
} AppState;

AppState *App_GetState(void);

/* 上电清零（保留 memset 语义，避免各字段漏初始化） */
void App_StateReset(void);

#endif
