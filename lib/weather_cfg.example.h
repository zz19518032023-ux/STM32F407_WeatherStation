#ifndef __WEATHER_CFG_H__
#define __WEATHER_CFG_H__

/*
 * 和风天气（QWeather）接入参数 —— 配置模板
 *
 * 用法：
 *   1. cp lib/weather_cfg.example.h lib/weather_cfg.h
 *   2. 把下面的 HOST / KEY 换成你自己控制台里的值
 *
 * 说明：
 *   - HOST 是账号专属域名（形如 abcdefg.re.qweatherapi.com），
 *     在控制台「设置 - API Host」里可以看到，它本身带账号标识，同样属于敏感信息
 *   - KEY 免费订阅即可，日额度 1000 次；本工程每 10 分钟取一次 ≈ 144 次/天
 *   - weather_cfg.h 已在 .gitignore 中，真实配置不会进仓库
 */

/* ↓↓↓ 换成你自己的值 ↓↓↓ */
#define QWEATHER_HOST        "abcdefghij.re.qweatherapi.com"
#define QWEATHER_KEY         "YOUR_API_KEY_HERE"

/* ↓↓↓ 一般不用改：城市 LocationID，秦皇岛 = 101091101 ↓↓↓ */
#define QWEATHER_LOCATION    "101091101"      /* 秦皇岛 */

#define QWEATHER_PORT        443

/* 实时天气请求路径 */
#define QWEATHER_PATH_NOW    "/v7/weather/now?location=" QWEATHER_LOCATION "&key=" QWEATHER_KEY
/* 三天预报请求路径 */
#define QWEATHER_PATH_3D     "/v7/weather/3d?location=" QWEATHER_LOCATION "&key=" QWEATHER_KEY

#endif
