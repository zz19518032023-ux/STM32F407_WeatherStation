#include "weather_page.h"
#include "page.h"
#include "st7735s.h"
#include "bignum.h"
#include "chinese_font.h"
#include "app_state.h"
#include "esp32_http.h"
#include "weather_icon.h"

#include <stdio.h>
#include <string.h>

/*
 * 天气页布局（128x160）
 *
 *   y=1    天气  ·  ●  ·  ·
 *   y=17   ─────────────────────
 *   y=20   ┌──────┐  多云            ← 44x44 手绘图标 + 现象
 *          │ 图标 │   3C             ← 室外温度用 15x28 大字
 *          └──────┘
 *   y=74   ─────────────────────
 *   y=78   室外湿度  40%
 *   y=98   室内温度  23.7C
 *   y=118  更新时间  12:30           ← 数据多旧，一眼看得到
 *   y=141  ── 页脚 ──
 *
 * 这一页只讲"外面怎么样"：时间/日期/星期在时钟页已有，不再重复。
 */

static const uint8_t lab_out[]     = { FONT_SHI3, FONT_WAI };
static const uint8_t lab_out_hum[] = { FONT_SHI3, FONT_WAI, FONT_SHI,  FONT_DU };
static const uint8_t lab_in_temp[] = { FONT_SHI3, FONT_NEI, FONT_WEN,  FONT_DU };
static const uint8_t lab_update[]  = { FONT_GENG, FONT_XIN, FONT_SHI2, FONT_JIAN };

/* 天气现象标签：每个分类固定两个字，保证字库里都能找到 */
static const uint8_t *WeatherLabel(uint8_t cat)
{
    static const uint8_t sunny[]    = { FONT_QING, FONT_TIAN };
    static const uint8_t cloudy[]   = { FONT_DUO,  FONT_YUN  };
    static const uint8_t overcast[] = { FONT_YIN,  FONT_TIAN };
    static const uint8_t rainy[]    = { FONT_XIA,  FONT_YU   };
    static const uint8_t snowy[]    = { FONT_XIA,  FONT_XUE  };
    static const uint8_t foggy[]    = { FONT_YOU,  FONT_WU2  };
    static const uint8_t hazy[]     = { FONT_WU2,  FONT_MAI  };
    static const uint8_t thunder[]  = { FONT_LEI,  FONT_YU   };
    static const uint8_t none[]     = { FONT_WEI,  FONT_ZHI  };

    switch(cat)
    {
        case WEATHER_SUNNY:    return sunny;
        case WEATHER_CLOUDY:   return cloudy;
        case WEATHER_OVERCAST: return overcast;
        case WEATHER_RAINY:    return rainy;
        case WEATHER_SNOW:     return snowy;
        case WEATHER_FOG:      return foggy;
        case WEATHER_HAZE:     return hazy;
        case WEATHER_THUNDER:  return thunder;
        default:               return none;
    }
}

/* 现象文字颜色：按天气给不同色调，扫一眼能分出好天气和坏天气 */
static uint16_t WeatherColor(uint8_t cat)
{
    switch(cat)
    {
        case WEATHER_SUNNY:   return UI_SUN;
        case WEATHER_RAINY:
        case WEATHER_SNOW:    return UI_CYAN;
        case WEATHER_HAZE:    return UI_AMBER;
        case WEATHER_THUNDER: return UI_RED;
        default:              return UI_TEXT;
    }
}

/* 上一次绘制的值 */
static uint8_t s_cat       = 0xFF;
static int16_t s_temp      = 0x7FFF;
static uint8_t s_valid     = 0xFF;
static uint8_t s_err       = 0xFF;
static int32_t s_outhum    = -1;
static char    s_intemp[12] = "";
static char    s_upd[8]    = "";

/* ---------- 上半屏：图标 + 现象 + 室外温度 ---------- */

static void DrawHero(void)
{
    AppState *st = App_GetState();
    char buf[8];
    uint16_t x;
    uint16_t color = WeatherColor(st->weather_cat);

    st7735s_ClearArea(0, 20, 127, 71, UI_BG);

    WeatherIcon_Draw(6, 20, st->weather_valid ? st->weather_cat : WEATHER_UNKNOWN);

    /* "室外 + 现象"：补上"室外"两个字，顺便把右侧的空白填匀 */
    st7735s_ShowChineseString(56, 24, lab_out, 2, UI_DIM, UI_BG);
    st7735s_ShowChineseString(92, 24, WeatherLabel(st->weather_cat), 2, color, UI_BG);

    /* 温度：大字 + 小号单位 */
    if(st->weather_valid)
    {
        sprintf(buf, "%d", (int)st->outdoor_temp);
    }
    else
    {
        strcpy(buf, "--");
    }

    BigNum_Draw(56, 40, buf, st->weather_valid ? UI_TEXT : UI_MUTED, UI_BG);

    x = (uint16_t)(56 + strlen(buf) * BIGNUM_W + 2);

    if(st->weather_valid)
    {
        /* C 的底边和数字底边对齐（数字 40..67，C 高 16） */
        st7735s_ShowChar(x, 52, 'C', UI_DIM, UI_BG);
    }
}

/* ---------- 三段信息行 ---------- */

static void DrawRow(uint16_t y, const uint8_t *label, const char *value, uint16_t color)
{
    st7735s_ClearArea(0, y, 127, (uint16_t)(y + 17), UI_BG);

    st7735s_ShowChineseString(2, y, label, 4, UI_DIM, UI_BG);
    st7735s_ShowChar(68, y, ':', UI_MUTED, UI_BG);

    st7735s_ShowString(78, y, value, color, UI_BG);
}

void WeatherPage_Show(void)
{
    Page_DrawHeader(PAGE_WEATHER);

    /* 清空缓存，让 Update 把每一段都重画一遍 */
    s_cat    = 0xFF;
    s_temp   = 0x7FFF;
    s_valid  = 0xFF;
    s_err    = 0xFF;
    s_outhum = -1;
    strcpy(s_intemp, "");
    strcpy(s_upd, "");

    st7735s_DrawLine(0, 74, 127, 74, UI_LINE);

    WeatherPage_Update();

    Ui_Footer();
}

void WeatherPage_Update(void)
{
    AppState *st = App_GetState();
    char buf[12];

    /* ---------- 图标 / 现象 / 室外温度 ---------- */
    if(s_cat != st->weather_cat || s_temp != st->outdoor_temp ||
       s_valid != st->weather_valid)
    {
        s_cat   = st->weather_cat;
        s_temp  = st->outdoor_temp;
        s_valid = st->weather_valid;

        DrawHero();
    }

    /* ---------- 室外湿度 ---------- */
    if(st->weather_valid)
    {
        sprintf(buf, "%d%%", (int)st->outdoor_hum);
    }
    else
    {
        /*
         * 从来没取到过天气时把失败原因画出来（TOF/CNT/RCV/GZ…），
         * 不用重烧诊断固件也能判断卡在哪一步。
         */
        strcpy(buf, HTTP_ResultStr((HTTP_Result)st->weather_result));
    }

    if(s_outhum != st->outdoor_hum || s_err != st->weather_result ||
       s_valid != st->weather_valid || buf[0] == '\0')
    {
        s_outhum = st->outdoor_hum;
        s_err    = st->weather_result;

        DrawRow(78, lab_out_hum, buf, st->weather_valid ? UI_CYAN : UI_RED);
    }

    /* ---------- 室内温度（本地传感器，和上面的室外值区分开） ---------- */
    if(st->aht_ok)
    {
        sprintf(buf, "%.1fC", st->indoor_temp);
    }
    else
    {
        strcpy(buf, "--");
    }

    if(strcmp(buf, s_intemp) != 0)
    {
        strcpy(s_intemp, buf);

        DrawRow(98, lab_in_temp, s_intemp, st->aht_ok ? UI_AMBER : UI_MUTED);
    }

    /* ---------- 数据更新时间 ---------- */
    if(st->weather_valid)
    {
        sprintf(buf, "%02d:%02d", st->weather_upd_hour, st->weather_upd_min);
    }
    else
    {
        strcpy(buf, "--:--");
    }

    if(strcmp(buf, s_upd) != 0)
    {
        strcpy(s_upd, buf);
        DrawRow(118, lab_update, s_upd, UI_DIM);
    }
}
