#include "env_page.h"
#include "page.h"
#include "st7735s.h"
#include "bignum.h"
#include "chinese_font.h"
#include "app_state.h"

#include <stdio.h>
#include <string.h>

/*
 * 环境页布局（128x160）
 *
 *   y=1    环境  ·  ·  ●  ·
 *   y=17   ─────────────────────
 *   y=18   室内 ● 已连接
 *   y=34   23.7C                    ← 15x28 大字，本页主角
 *   y=66   ─────────────────────
 *   y=70   湿度 : 28%
 *   y=90   ├───────────────┤        ← 湿度条，湿度是个比例，用条比数字直观
 *   y=104  舒适度 : 舒适
 *   y=124  室外 : 3C ↓              ← 箭头表示比室内冷/热
 *   y=141  ── 页脚 ──
 *
 * 舒适度不是传感器给的，是按温度和湿度估的常见区间，
 * 写在这里只是给个"体感参考"，不参与任何控制。
 */

static const uint8_t lab_in[]     = { FONT_SHI3, FONT_NEI };
static const uint8_t lab_hum[]    = { FONT_SHI,  FONT_DU  };
static const uint8_t lab_comfort[] = { FONT_SHU, FONT_SHI4, FONT_DU };
static const uint8_t lab_out[]    = { FONT_SHI3, FONT_WAI };

static const uint8_t txt_ok[]     = { FONT_YI,  FONT_LIAN, FONT_JIE };
static const uint8_t txt_ng[]     = { FONT_WEI, FONT_LIAN, FONT_JIE };

static const uint8_t txt_dry[]    = { FONT_GAN, FONT_ZAO };
static const uint8_t txt_humid[]  = { FONT_CHAO, FONT_SHI };
static const uint8_t txt_hot[]    = { FONT_MEN, FONT_RE };
static const uint8_t txt_cold[]   = { FONT_DI, FONT_WEN };
static const uint8_t txt_ok2[]    = { FONT_SHU, FONT_SHI4 };

static char     s_big[12]    = "";
static char     s_hum[12]    = "";
static char     s_out[12]    = "";
static uint8_t  s_aht        = 0xFF;
static uint8_t  s_comfort    = 0xFF;
static int16_t  s_out_temp   = 0x7FFF;
static uint8_t  s_out_valid  = 0xFF;

/* 舒适度：0 舒适 1 干燥 2 潮湿 3 闷热 4 低温 */
static uint8_t ComfortOf(float t, int32_t h)
{
    if(t < 18.0f)
    {
        return 4;
    }

    if(t > 28.0f)
    {
        return 3;
    }

    if(h < 35)
    {
        return 1;
    }

    if(h > 70)
    {
        return 2;
    }

    return 0;
}

static void DrawHeaderRows(void)
{
    AppState *st = App_GetState();

    /*
     * 左边"室内"，右边传感器在线状态：
     * 状态贴着右边缘，这一行才有"两头有内容"的平衡感，
     * 而不是全部挤在左边、右边空一大块。
     */
    st7735s_ClearArea(0, 18, 127, 33, UI_BG);
    st7735s_ShowChineseString(4, 18, lab_in, 2, UI_DIM, UI_BG);

    if(st->aht_ok)
    {
        st7735s_ShowChineseString(76, 18, txt_ok, 3, UI_GREEN, UI_BG);
    }
    else
    {
        st7735s_ShowChineseString(76, 18, txt_ng, 3, UI_RED, UI_BG);
    }
}

static void DrawBigTemp(void)
{
    AppState *st = App_GetState();
    uint16_t color = st->aht_ok ? UI_TEXT : UI_MUTED;

    st7735s_ClearArea(0, 34, 127, 63, UI_BG);

    BigNum_Draw(6, 34, s_big, color, UI_BG);

    /* 单位跟在数字后面，小两号 */
    st7735s_ShowChar((uint16_t)(6 + strlen(s_big) * BIGNUM_W + 2), 46,
                     'C', UI_DIM, UI_BG);
}

static void DrawHumidity(void)
{
    AppState *st = App_GetState();
    uint16_t permille = 0;

    /* 数值行 */
    st7735s_ClearArea(0, 70, 127, 86, UI_BG);
    st7735s_ShowChineseString(4, 70, lab_hum, 2, UI_DIM, UI_BG);
    st7735s_ShowChar(36, 70, ':', UI_MUTED, UI_BG);
    st7735s_ShowString(44, 70, s_hum, UI_CYAN, UI_BG);

    /* 湿度条 */
    if(st->aht_ok)
    {
        permille = (uint16_t)((uint32_t)st->indoor_hum * 10u);

        if(permille > 1000u)
        {
            permille = 1000u;
        }
    }

    Ui_Bar(4, 90, 123, 99, permille, UI_CYAN);
}

static void DrawComfort(void)
{
    const uint8_t *txt = txt_ok2;
    uint16_t       color = UI_GREEN;
    uint8_t        id = ComfortOf(App_GetState()->indoor_temp,
                                  App_GetState()->indoor_hum);

    switch(id)
    {
        case 1: txt = txt_dry;   color = UI_AMBER; break;
        case 2: txt = txt_humid; color = UI_CYAN;  break;
        case 3: txt = txt_hot;   color = UI_RED;   break;
        case 4: txt = txt_cold;  color = UI_BLUE;  break;
        default: break;
    }

    st7735s_ClearArea(0, 104, 127, 120, UI_BG);
    st7735s_ShowChineseString(4, 104, lab_comfort, 3, UI_DIM, UI_BG);
    st7735s_ShowChar(54, 104, ':', UI_MUTED, UI_BG);
    st7735s_ShowChineseString(62, 104, txt, 2, color, UI_BG);
}

static void DrawOutdoor(void)
{
    AppState *st = App_GetState();

    st7735s_ClearArea(0, 124, 127, 139, UI_BG);

    st7735s_ShowChineseString(4, 124, lab_out, 2, UI_DIM, UI_BG);
    st7735s_ShowChar(36, 124, ':', UI_MUTED, UI_BG);

    if(st->weather_valid)
    {
        st7735s_ShowString(44, 124, s_out, UI_CYAN, UI_BG);

        /* 箭头表示室外比室内热还是冷 */
        if(st->aht_ok)
        {
            if(st->outdoor_temp > (int)st->indoor_temp)
            {
                Ui_ArrowUp(70, 129, UI_RED);
            }
            else
            {
                Ui_ArrowDown(70, 129, UI_CYAN);
            }
        }
    }
    else
    {
        st7735s_ShowString(44, 124, "--", UI_MUTED, UI_BG);
    }
}

void EnvPage_Show(void)
{
    Page_DrawHeader(PAGE_ENV);

    strcpy(s_big, "");
    strcpy(s_hum, "");
    strcpy(s_out, "");
    s_aht       = 0xFF;
    s_comfort   = 0xFF;
    s_out_temp  = 0x7FFF;
    s_out_valid = 0xFF;

    st7735s_DrawLine(0, 66, 127, 66, UI_LINE);

    EnvPage_Update();

    Ui_Footer();
}

void EnvPage_Update(void)
{
    AppState *st = App_GetState();
    char buf[16];
    uint8_t comfort;

    /* ---------- 传感器状态 ---------- */
    if(s_aht != st->aht_ok)
    {
        s_aht = st->aht_ok;

        DrawHeaderRows();
    }

    /* ---------- 室内温度大字 ---------- */
    if(st->aht_ok)
    {
        sprintf(buf, "%.1f", st->indoor_temp);
    }
    else
    {
        strcpy(buf, "--");
    }

    if(strcmp(buf, s_big) != 0)
    {
        strcpy(s_big, buf);

        DrawBigTemp();
    }

    /* ---------- 湿度 + 湿度条 ---------- */
    if(st->aht_ok)
    {
        sprintf(buf, "%d%%", (int)st->indoor_hum);
    }
    else
    {
        strcpy(buf, "--");
    }

    if(strcmp(buf, s_hum) != 0)
    {
        strcpy(s_hum, buf);

        DrawHumidity();
    }

    /* ---------- 舒适度 ---------- */
    comfort = st->aht_ok ? ComfortOf(st->indoor_temp, st->indoor_hum) : 0xFF;

    if(comfort != s_comfort)
    {
        s_comfort = comfort;

        if(comfort != 0xFF)
        {
            DrawComfort();
        }
    }

    /* ---------- 室外温度 ---------- */
    if(st->weather_valid)
    {
        sprintf(buf, "%dC", (int)st->outdoor_temp);
    }
    else
    {
        strcpy(buf, "--");
    }

    if(strcmp(buf, s_out) != 0 ||
       s_out_valid != st->weather_valid ||
       s_out_temp  != st->outdoor_temp)
    {
        strcpy(s_out, buf);
        s_out_valid = st->weather_valid;
        s_out_temp  = st->outdoor_temp;

        DrawOutdoor();
    }
}
