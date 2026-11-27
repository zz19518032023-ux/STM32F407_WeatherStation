#ifndef __WEATHER_SERVICE_H__
#define __WEATHER_SERVICE_H__

#include <stdint.h>

/*
 * 天气现象分类。
 * 屏幕字库只有有限的汉字，所以把和风的几十个图标编号
 * 归到这几个分类里，每个分类对应固定的两字标签。
 *
 * 定义放在业务层而不是页面层：分类是和风图标号到"语义"的映射，
 * 属于业务判断；页面只负责按分类选字模。
 */
#define WEATHER_UNKNOWN    0
#define WEATHER_SUNNY      1
#define WEATHER_CLOUDY     2
#define WEATHER_OVERCAST   3
#define WEATHER_RAINY      4
#define WEATHER_SNOW       5
#define WEATHER_FOG        6
#define WEATHER_HAZE       7
#define WEATHER_THUNDER    8

/*
 * 网络天气（和风天气 实时天气 v7/weather/now）
 *
 * 只保留屏幕上用得到、以及排障需要的字段：
 *   温度 / 湿度 / 天气现象分类 / 原始文本 / 数据更新时间
 */

typedef struct
{
    uint8_t  valid;        /* 1 = 下面这些字段都是本次成功取到的 */

    int16_t  temp;         /* 室外温度，整数℃（和风返回的就是整数串） */
    int32_t  humidity;     /* 室外相对湿度 % */
    uint8_t  category;     /* WEATHER_xxx，用于选字模 */

    char     text[16];     /* 和风原文，例如 "霾" / "多云" / "小雨" */
    char     update_time[20];  /* "2026-11-26T22:45+08:00" */

    /* 排障用 */
    uint8_t  last_result;  /* HTTP_Result */
    int16_t  http_status;  /* HTTP 状态码，-1 表示没拿到 */
    uint16_t body_len;     /* 正文长度 */
    uint16_t ok_count;     /* 累计成功次数 */
    uint16_t fail_count;   /* 累计失败次数 */
} WeatherNow;

/* 清空状态，上电调用一次 */
void WeatherService_Init(void);

/*
 * 立即请求一次实时天气并解析。
 * 成功返回 1（此时 WeatherService_Get()->valid 为 1），失败返回 0。
 * 注意：内部走 TLS，首次握手可能耗时数秒，调用期间会阻塞主循环。
 */
uint8_t WeatherService_Update(void);

/* 只读访问最近一次结果 */
WeatherNow *WeatherService_Get(void);

#endif
