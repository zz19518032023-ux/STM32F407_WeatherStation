#include "clock_page.h"
#include "page.h"
#include "st7735s.h"
#include "bignum.h"
#include "chinese_font.h"
#include "app_state.h"
#include "weather_page.h"

#include <stdio.h>
#include <string.h>

/*
 * 时钟页布局（128x160）
 *
 *   y=1    时钟  ·  ·  ·  ●          ← 页眉：色条 + 标题 + 页码点
 *   y=17   ─────────────────────
 *   y=20   23:00:19                  ← 15x28 数字，时分为白色、秒为青色
 *   y=52   2026-11-26                ← 日期，居中
 *   y=70   星期四                    ← 中文星期
 *   y=92   ┃室内  23.7C    28%       ← 卡片：左侧青色条 + 深色底
 *   y=116  ┃室外  3C   晴
 *   y=141  ── 页脚 ──
 *
 * 排版要点：
 *   - 主视觉（时间）独占上半屏，日期星期作为次级信息；
 *   - 室内 / 室外放进同一个卡片，视觉上成组，避免六行文字平铺；
 *   - 秒用青色单独强调，扫一眼就知道时钟在走。
 */

static const uint8_t wd_glyph[7] =
{
    FONT_YI2, FONT_ER, FONT_SAN, FONT_SI, FONT_WU, FONT_LIU, FONT_RI
};

/* 天气分类标签（两字） */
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

/* 卡片里的两字标签：室内 / 室外 */
static const uint8_t lab_in[]  = { FONT_SHI3, FONT_NEI };
static const uint8_t lab_out[] = { FONT_SHI3, FONT_WAI };

/* 缓存上一次画的内容，值没变就不重画（避免闪） */
static char     s_hh[4]       = "";
static char     s_mm[4]       = "";
static char     s_ss[4]       = "";
static char     s_date[12]    = "";
static uint8_t  s_wd          = 0xFF;
static int32_t  s_in_t        = 0x7FFFFFFF;
static int32_t  s_in_h        = -1;
static uint8_t  s_aht         = 0xFF;
static int16_t  s_out_t       = 0x7FFF;
static uint8_t  s_out_cat     = 0xFF;
static uint8_t  s_out_valid   = 0xFF;

static int32_t TempTenths(float v)
{
    return (int32_t)(v * 10.0f + (v >= 0.0f ? 0.5f : -0.5f));
}

/* ---------- 底部卡片：室内 / 室外 ---------- */

static void DrawInfoCard(void)
{
    AppState *st = App_GetState();
    char buf[12];

    /* 卡片底 + 左侧强调条 */
    Ui_Card(2, 92, 125, 136, UI_CYAN);

    /* 室内 */
    st7735s_ShowChineseString(8, 96, lab_in, 2, UI_DIM, UI_PANEL);

    if(st->aht_ok)
    {
        sprintf(buf, "%.1fC", st->indoor_temp);
    }
    else
    {
        strcpy(buf, "--");
    }

    st7735s_ShowString(46, 96, buf, UI_AMBER, UI_PANEL);

    if(st->aht_ok)
    {
        sprintf(buf, "%d%%", (int)st->indoor_hum);
    }
    else
    {
        strcpy(buf, "--");
    }

    st7735s_ShowString(98, 96, buf, UI_CYAN, UI_PANEL);

    /* 室外 */
    st7735s_ShowChineseString(8, 116, lab_out, 2, UI_DIM, UI_PANEL);

    if(st->weather_valid)
    {
        sprintf(buf, "%dC", (int)st->outdoor_temp);
    }
    else
    {
        strcpy(buf, "--");
    }

    st7735s_ShowString(46, 116, buf, UI_CYAN, UI_PANEL);
    st7735s_ShowChineseString(72, 116, WeatherLabel(st->weather_cat), 2,
                              st->weather_valid ? UI_TEXT : UI_MUTED, UI_PANEL);
}

/* ---------- 页面入口 ---------- */

void ClockPage_Show(void)
{
    Page_DrawHeader(PAGE_CLOCK);

    /* 清空缓存，让 Update 全部重画一遍 */
    strcpy(s_hh, "");
    strcpy(s_mm, "");
    strcpy(s_ss, "");
    strcpy(s_date, "");
    s_wd        = 0xFF;
    s_in_t      = 0x7FFFFFFF;
    s_in_h      = -1;
    s_aht       = 0xFF;
    s_out_t     = 0x7FFF;
    s_out_cat   = 0xFF;
    s_out_valid = 0xFF;

    /*
     * 两个冒号只画一次，数字块不会覆盖到它们。
     * 用白色而不是灰色：灰色在纯白数字旁边看着像"断了"，反而更抢眼。
     */
    BigNum_Draw(34, 20, ":", UI_TEXT, UI_BG);
    BigNum_Draw(79, 20, ":", UI_TEXT, UI_BG);

    /* 分隔线只画一次 */
    st7735s_DrawLine(0, 88, 127, 88, UI_LINE);

    ClockPage_Update();

    Ui_Footer();
}

void ClockPage_Update(void)
{
    AppState *st = App_GetState();
    char hh[4];
    char mm[4];
    char ss[4];
    char date[12];
    uint8_t redraw_card = 0;

    /*
     * 时间拆成 时 / 分 / 秒 三段分别绘制：
     *   秒每秒钟都要重画，时分只在跨分钟时重画，SPI 少写一半；
     *   冒号是固定不动的，只在进页面时画一次。
     */
    if(st->rtc_ok)
    {
        sprintf(hh, "%02d", st->hour);
        sprintf(mm, "%02d", st->minute);
        sprintf(ss, "%02d", st->second);
        sprintf(date, "%04d-%02d-%02d", st->year, st->month, st->day);
    }
    else
    {
        /* RTC 没起来时不要显示一个冻结的假时间 */
        strcpy(hh, "--");
        strcpy(mm, "--");
        strcpy(ss, "--");
        strcpy(date, "---- -- --");
    }

    if(strcmp(hh, s_hh) != 0)
    {
        strcpy(s_hh, hh);
        BigNum_Draw(4, 20, s_hh, UI_TEXT, UI_BG);
    }

    if(strcmp(mm, s_mm) != 0)
    {
        strcpy(s_mm, mm);
        BigNum_Draw(49, 20, s_mm, UI_TEXT, UI_BG);
    }

    if(strcmp(ss, s_ss) != 0)
    {
        strcpy(s_ss, ss);
        BigNum_Draw(94, 20, s_ss, UI_CYAN, UI_BG);
    }

    /* ---------- 日期 ---------- */
    if(strcmp(date, s_date) != 0)
    {
        strcpy(s_date, date);
        Ui_TextCenter(52, s_date, UI_TEXT, UI_BG);
    }

    /* ---------- 星期（中文） ---------- */
    if(s_wd != st->weekday || !st->rtc_ok)
    {
        s_wd = st->rtc_ok ? st->weekday : 0;

        if(st->rtc_ok && st->weekday >= 1 && st->weekday <= 7)
        {
            uint8_t wd[3];

            /* 固定前缀"星期" + 日名，凑成完整的"星期五" */
            wd[0] = FONT_XING;
            wd[1] = FONT_QI2;
            wd[2] = wd_glyph[st->weekday - 1];

            Ui_ChineseCenter(70, wd, 3, UI_AMBER, UI_BG);
        }
    }

    /* ---------- 室内 / 室外 ---------- */
    if(st->aht_ok)
    {
        if(s_in_h != st->indoor_hum || s_in_t != TempTenths(st->indoor_temp))
        {
            redraw_card = 1;
        }
    }
    else if(s_aht != 0)
    {
        redraw_card = 1;
    }

    if(s_out_valid != st->weather_valid || s_out_t != st->outdoor_temp ||
       s_out_cat != st->weather_cat)
    {
        redraw_card = 1;
    }

    if(redraw_card)
    {
        s_aht       = st->aht_ok;
        s_in_h      = st->aht_ok ? st->indoor_hum : -1;
        s_in_t      = TempTenths(st->indoor_temp);
        s_out_valid = st->weather_valid;
        s_out_t     = st->outdoor_temp;
        s_out_cat   = st->weather_cat;

        DrawInfoCard();
    }
}
