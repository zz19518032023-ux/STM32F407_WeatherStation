#include "weather_service.h"

#include "esp32_http.h"
#include "weather_cfg.h"
#include "json_lite.h"

#include <string.h>

/*
 * 和风实时天气的 JSON 约 445 字节（gzip 前 310），
 * 留到 700 足够，也避免白占 RAM。
 */
#define WEATHER_BODY_SIZE   700u

static WeatherNow weather_now;
static char weather_body[WEATHER_BODY_SIZE];

/*
 * 和风天气图标编号 → 屏幕上的天气分类。
 *
 * 之所以要归类，是因为字库只有有限的汉字：
 * 直接把 "小雨转多云" 这种原文画出来会缺字，
 * 归类后用固定两字标签（晴天/多云/下雨…）就不会缺。
 *
 * 编号规则见 QWeather 官方 docs/weather-code：
 *   100/150 晴      101~103 多云    104 阴
 *   300~399 雨（302/303 雷阵雨）
 *   400~499 雪
 *   500 薄雾 501 雾 509 浓雾
 *   502 霾   503 扬沙 504 浮尘 507/508 沙尘暴
 */
static uint8_t WeatherService_MapIcon(int32_t icon)
{
    switch(icon)
    {
        case 100:
        case 150:
            return WEATHER_SUNNY;

        case 101:
        case 102:
        case 103:
        case 151:
        case 152:
        case 153:
            return WEATHER_CLOUDY;

        case 104:
        case 154:
            return WEATHER_OVERCAST;

        case 302:
        case 303:
        case 304:
        case 352:
        case 353:
            return WEATHER_THUNDER;

        case 500:
        case 501:
        case 509:
        case 510:
        case 514:
        case 515:
            return WEATHER_FOG;

        case 502:
        case 503:
        case 504:
        case 507:
        case 508:
        case 511:
        case 512:
        case 513:
            return WEATHER_HAZE;

        default:
            break;
    }

    if(icon >= 300 && icon <= 399)
    {
        return WEATHER_RAINY;
    }

    if(icon >= 400 && icon <= 499)
    {
        return WEATHER_SNOW;
    }

    return WEATHER_UNKNOWN;
}

void WeatherService_Init(void)
{
    memset(&weather_now, 0, sizeof(weather_now));
    weather_now.http_status = -1;
}

WeatherNow *WeatherService_Get(void)
{
    return &weather_now;
}

uint8_t WeatherService_Update(void)
{
    HTTP_Result result;
    uint16_t body_len = 0;
    int status = -1;
    char code[8];
    int32_t icon;

    result = HTTP_Get(QWEATHER_HOST,
                      QWEATHER_PORT,
                      1,
                      QWEATHER_PATH_NOW,
                      weather_body,
                      sizeof(weather_body),
                      &body_len,
                      &status);

    weather_now.last_result = (uint8_t)result;
    weather_now.http_status = (int16_t)status;
    weather_now.body_len = body_len;

    if(result != HTTP_RESULT_OK || status != 200)
    {
        weather_now.valid = 0;
        weather_now.fail_count++;
        return 0;
    }

    /* 和风在 HTTP 200 里还可能嵌一层业务错误码（401/402/403…） */
    code[0] = '\0';

    if(!Json_GetString(weather_body, "code", code, sizeof(code)) ||
       strcmp(code, "200") != 0)
    {
        weather_now.valid = 0;
        weather_now.fail_count++;
        return 0;
    }

    icon = Json_GetInt(weather_body, "icon", -1);

    weather_now.temp = (int16_t)Json_GetInt(weather_body, "temp", 0);
    weather_now.humidity = (int32_t)Json_GetInt(weather_body, "humidity", 0);
    weather_now.category = WeatherService_MapIcon(icon);

    Json_GetString(weather_body, "text", weather_now.text, sizeof(weather_now.text));
    Json_GetString(weather_body, "updateTime", weather_now.update_time,
                   sizeof(weather_now.update_time));

    weather_now.valid = 1;
    weather_now.ok_count++;

    return 1;
}
