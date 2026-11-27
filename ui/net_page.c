#include "net_page.h"
#include "page.h"
#include "st7735s.h"
#include "chinese_font.h"
#include "app_state.h"
#include "esp32_http.h"

#include <stdio.h>
#include <string.h>

/*
 * 网络状态页布局（128x160）
 *
 *   y=1    网络  ·  ·  ·  ●
 *   y=17   ─────────────────────
 *   y=20   ● WiFi   已连接
 *   y=39           192.168.1.100      ← IP 单独一行，最长 15 字符
 *   y=58   ● NTP    OK
 *   y=77   ● API    OK
 *   y=96   ● 计数   12 / 0            ← 成功 / 失败，长跑测试看这里
 *   y=115  ● UP     0:12:35
 *   y=141  ── 页脚 ──
 *
 * 每行前面一个小圆点做状态灯：绿=正常，红=异常，灰=未就绪，
 * 这样不用读文字也能一眼看出哪一环断了。
 */

static const uint8_t txt_ok[] = { FONT_YI,  FONT_LIAN, FONT_JIE };
static const uint8_t txt_ng[] = { FONT_WEI, FONT_LIAN, FONT_JIE };

static uint8_t  s_wifi    = 0xFF;
static uint8_t  s_ntp     = 0xFF;
static uint8_t  s_api     = 0xFF;
static char     s_ip[20]  = "";
static uint32_t s_uptime  = 0xFFFFFFFF;
static uint16_t s_ok_cnt  = 0xFFFF;
static uint16_t s_err_cnt = 0xFFFF;

/* 一行 = 状态点 + 标签 + 值 */
static void DrawRow(uint16_t y, uint16_t dot, const char *label,
                    const char *value, uint16_t color)
{
    st7735s_ClearArea(0, y, 127, (uint16_t)(y + 17), UI_BG);

    Ui_Dot(6, (uint16_t)(y + 7), dot);
    st7735s_ShowString(14, y, label, UI_DIM, UI_BG);
    st7735s_ShowString(56, y, value, color, UI_BG);
}

static void DrawWifiRow(void)
{
    AppState *st = App_GetState();

    st7735s_ClearArea(0, 20, 127, 37, UI_BG);

    Ui_Dot(6, 27, st->wifi_ok ? UI_GREEN : UI_RED);
    st7735s_ShowString(14, 20, "WiFi", UI_DIM, UI_BG);

    if(st->wifi_ok)
    {
        st7735s_ShowChineseString(56, 20, txt_ok, 3, UI_GREEN, UI_BG);
    }
    else
    {
        st7735s_ShowChineseString(56, 20, txt_ng, 3, UI_RED, UI_BG);
    }
}

static void DrawIpRow(void)
{
    st7735s_ClearArea(0, 39, 127, 56, UI_BG);

    if(s_ip[0] != '\0')
    {
        st7735s_ShowString(6, 39, s_ip, UI_CYAN, UI_BG);
    }
    else
    {
        st7735s_ShowString(6, 39, "no ip", UI_MUTED, UI_BG);
    }
}

void NetPage_Show(void)
{
    Page_DrawHeader(PAGE_NET);

    s_wifi    = 0xFF;
    s_ntp     = 0xFF;
    s_api     = 0xFF;
    s_ip[0]   = '\0';
    s_uptime  = 0xFFFFFFFF;
    s_ok_cnt  = 0xFFFF;
    s_err_cnt = 0xFFFF;

    NetPage_Update();

    Ui_Footer();
}

void NetPage_Update(void)
{
    AppState *st = App_GetState();
    char buf[24];

    /* ---------- WiFi ---------- */
    if(s_wifi != st->wifi_ok)
    {
        s_wifi = st->wifi_ok;

        DrawWifiRow();
    }

    /* ---------- IP ---------- */
    if(strcmp(s_ip, st->ip) != 0)
    {
        strcpy(s_ip, st->ip);

        DrawIpRow();
    }

    /* ---------- NTP ---------- */
    if(s_ntp != st->ntp_ok)
    {
        s_ntp = st->ntp_ok;

        DrawRow(58, st->ntp_ok ? UI_GREEN : UI_MUTED, "NTP",
                st->ntp_ok ? "OK" : "--",
                st->ntp_ok ? UI_GREEN : UI_MUTED);
    }

    /* ---------- API ---------- */
    if(s_api != st->weather_valid)
    {
        s_api = st->weather_valid;

        if(st->weather_valid)
        {
            DrawRow(77, UI_GREEN, "API", "OK", UI_GREEN);
        }
        else
        {
            DrawRow(77, UI_RED, "API",
                    HTTP_ResultStr((HTTP_Result)st->weather_result), UI_RED);
        }
    }

    /* ---------- 成功 / 失败次数 ---------- */
    if(s_ok_cnt != st->weather_ok_cnt || s_err_cnt != st->weather_fail_cnt)
    {
        s_ok_cnt  = st->weather_ok_cnt;
        s_err_cnt = st->weather_fail_cnt;

        sprintf(buf, "%u / %u", (unsigned)s_ok_cnt, (unsigned)s_err_cnt);

        DrawRow(96, (s_err_cnt == 0u) ? UI_GREEN : UI_AMBER, "CNT", buf,
                (s_err_cnt == 0u) ? UI_TEXT : UI_AMBER);
    }

    /* ---------- 运行时长 ---------- */
    if(s_uptime != st->uptime_s)
    {
        s_uptime = st->uptime_s;

        sprintf(buf, "%lu:%02lu:%02lu",
                (unsigned long)(s_uptime / 3600u),
                (unsigned long)((s_uptime / 60u) % 60u),
                (unsigned long)(s_uptime % 60u));

        DrawRow(115, UI_BLUE, "UP", buf, UI_TEXT);
    }
}
