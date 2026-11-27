#include "page.h"
#include "key.h"
#include "st7735s.h"
#include "chinese_font.h"
#include "app_state.h"
#include "weather_icon.h"

#include "clock_page.h"
#include "weather_page.h"
#include "env_page.h"
#include "net_page.h"
#include "settings_page.h"

#include <stdio.h>
#include <string.h>

typedef struct
{
    void (*show)(void);
    void (*update)(void);
    const uint8_t *title;      /* 页眉两字标题 */
    uint16_t       accent;     /* 本页主色 */
} PageOps;

/* 页眉标题字模 */
static const uint8_t s_title_clock[]   = { FONT_SHI2, FONT_ZHONG };
static const uint8_t s_title_weather[] = { FONT_TIAN, FONT_QI };
static const uint8_t s_title_env[]     = { FONT_HUAN, FONT_JING };
static const uint8_t s_title_net[]     = { FONT_WANG, FONT_LUO };

static const PageOps s_pages[PAGE_COUNT] =
{
    { ClockPage_Show,   ClockPage_Update,   s_title_clock,   UI_CYAN  },
    { WeatherPage_Show, WeatherPage_Update, s_title_weather, UI_AMBER },
    { EnvPage_Show,     EnvPage_Update,     s_title_env,     UI_GREEN },
    { NetPage_Show,     NetPage_Update,     s_title_net,     UI_BLUE  },
};

static uint8_t s_current;
static uint8_t s_last_page;     /* 从设置页返回时用 */
static uint8_t s_tick_ms_base;

/*
 * 是否已经进过主界面。
 *
 * 开机阶段（splash + 等 ESP32 握手 + 取天气）主循环还没跑起来，
 * 但 AT 等待里有 App_BlockingHook 在按毫秒回调 Page_Tick ——
 * 而 s_current 在 Page_Init 里已经指向时钟页，于是时钟页的内容会
 * 一层层画到开机画面上，看起来就是"复位后页面重叠"。
 * 这里加闸门：Page_Show 之前一律不刷新。
 */
static uint8_t s_active;

/* ==================== 通用绘制 ==================== */

void Ui_Clear(void)
{
    st7735s_Clear(UI_BG);
}

void Ui_Header(const uint8_t *title, uint8_t index, uint8_t total)
{
    uint16_t accent = UI_CYAN;
    uint16_t x;
    uint8_t  i;

    if(index < PAGE_COUNT)
    {
        accent = s_pages[index].accent;
    }

    /* 左侧竖色条：给每页一个可识别的颜色标记 */
    st7735s_FillRect(0, 3, 2, 14, accent);

    st7735s_ShowChineseString(7, 1, title, 2, UI_TEXT, UI_BG);

    /*
     * 右侧页码圆点：当前页用主色点亮，其余为暗色。
     * 比 "1/4" 更轻，也不会和数据抢位置。
     */
    x = (uint16_t)(128 - 3 - (total * 4u + (total - 1u) * 5u));

    for(i = 0; i < total; i++)
    {
        st7735s_FillRect(x, 7, (uint16_t)(x + 3), 10,
                         (i == index) ? accent : UI_LINE);

        x = (uint16_t)(x + 9);
    }

    st7735s_DrawLine(0, UI_HEADER_LINE_Y, 127, UI_HEADER_LINE_Y, UI_LINE);
}

void Ui_Footer(void)
{
    static const uint8_t hint_hold[] = { FONT_CHANG, FONT_AN };
    static const uint8_t hint_set[]  = { FONT_SHE, FONT_ZHI };

    st7735s_DrawLine(0, UI_FOOTER_LINE_Y, 127, UI_FOOTER_LINE_Y, UI_LINE);

    /* 总宽 88 像素：长按(32) + 空隙 + K3(16) + 空隙 + 设置(32) */
    st7735s_ShowChineseString(20, UI_FOOTER_TEXT_Y, hint_hold, 2, UI_DIM, UI_BG);
    st7735s_ShowString(56, UI_FOOTER_TEXT_Y, "K3", UI_CYAN, UI_BG);
    st7735s_ShowChineseString(76, UI_FOOTER_TEXT_Y, hint_set, 2, UI_DIM, UI_BG);
}

void Ui_Card(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1, uint16_t accent)
{
    st7735s_FillRect(x0, y0, x1, y1, UI_PANEL);

    /* 左侧 2px 强调条，比整圈描边更干净 */
    st7735s_FillRect(x0, y0, (uint16_t)(x0 + 1), y1, accent);
}

void Ui_Dot(uint16_t x, uint16_t y, uint16_t color)
{
    st7735s_FillRect(x, y, (uint16_t)(x + 2), (uint16_t)(y + 2), color);
}

void Ui_Label(uint16_t x, uint16_t y, const uint8_t *text)
{
    st7735s_ShowChineseString(x, y, text, 2, UI_TEXT, UI_BG);
    st7735s_ShowChar((uint16_t)(x + 32), y, ':', UI_DIM, UI_BG);
}

void Ui_Text(uint16_t x, uint16_t y, const char *s, uint16_t color, uint16_t bg)
{
    st7735s_ShowString(x, y, s, color, bg);
}

void Ui_TextCenter(uint16_t y, const char *s, uint16_t color, uint16_t bg)
{
    uint16_t len = (uint16_t)strlen(s);
    uint16_t w   = (uint16_t)(len * 8u);

    if(w >= 128u)
    {
        st7735s_ShowString(0, y, s, color, bg);

        return;
    }

    st7735s_ShowString((uint16_t)((128u - w) / 2u), y, s, color, bg);
}

void Ui_Chinese(uint16_t x, uint16_t y, const uint8_t *text, uint8_t n,
                uint16_t color, uint16_t bg)
{
    st7735s_ShowChineseString(x, y, text, n, color, bg);
}

void Ui_ChineseCenter(uint16_t y, const uint8_t *text, uint8_t n,
                      uint16_t color, uint16_t bg)
{
    uint16_t w = (uint16_t)(n * 16u);

    if(w >= 128u)
    {
        st7735s_ShowChineseString(0, y, text, n, color, bg);

        return;
    }

    st7735s_ShowChineseString((uint16_t)((128u - w) / 2u), y, text, n, color, bg);
}

void Ui_Bar(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1,
            uint16_t permille, uint16_t color)
{
    uint16_t inner_w;
    uint16_t fill_w;

    if(permille > 1000u)
    {
        permille = 1000u;
    }

    /* 外框 */
    st7735s_FillRect(x0, y0, x1, y1, UI_LINE);
    st7735s_FillRect((uint16_t)(x0 + 1), (uint16_t)(y0 + 1),
                     (uint16_t)(x1 - 1), (uint16_t)(y1 - 1), UI_PANEL);

    inner_w = (uint16_t)(x1 - x0 - 1u);
    fill_w  = (uint16_t)((uint32_t)inner_w * permille / 1000u);

    if(fill_w > 0u)
    {
        st7735s_FillRect((uint16_t)(x0 + 1), (uint16_t)(y0 + 1),
                         (uint16_t)(x0 + fill_w), (uint16_t)(y1 - 1), color);
    }
}

void Ui_ArrowUp(uint16_t x, uint16_t y, uint16_t color)
{
    st7735s_FillRect((uint16_t)(x + 2), y, (uint16_t)(x + 2), y, color);
    st7735s_FillRect((uint16_t)(x + 1), (uint16_t)(y + 1), (uint16_t)(x + 3), (uint16_t)(y + 1), color);
    st7735s_FillRect(x, (uint16_t)(y + 2), (uint16_t)(x + 4), (uint16_t)(y + 2), color);
    st7735s_FillRect((uint16_t)(x + 1), (uint16_t)(y + 3), (uint16_t)(x + 3), (uint16_t)(y + 5), color);
}

void Ui_ArrowDown(uint16_t x, uint16_t y, uint16_t color)
{
    st7735s_FillRect((uint16_t)(x + 1), y, (uint16_t)(x + 3), (uint16_t)(y + 2), color);
    st7735s_FillRect(x, (uint16_t)(y + 3), (uint16_t)(x + 4), (uint16_t)(y + 3), color);
    st7735s_FillRect((uint16_t)(x + 1), (uint16_t)(y + 4), (uint16_t)(x + 3), (uint16_t)(y + 4), color);
    st7735s_FillRect((uint16_t)(x + 2), (uint16_t)(y + 5), (uint16_t)(x + 2), (uint16_t)(y + 5), color);
}

/* ==================== 开机画面 ==================== */

void Ui_Splash(uint8_t step)
{
    static const uint8_t title[] = { FONT_HUAN, FONT_JING, FONT_QI, FONT_XIANG, FONT_ZHAN };
    static const uint8_t st_boot[] = { FONT_QI3, FONT_DONG, FONT_ZHONG2 };  /* 启动中 */
    static const uint8_t st_net[]  = { FONT_LIAN, FONT_JIE, FONT_ZHONG2 };  /* 连接中 */
    static const uint8_t st_ntp[]  = { FONT_JIAO, FONT_SHI2, FONT_ZHONG2 }; /* 校时中 */
    static const uint8_t st_wx[]   = { FONT_TIAN, FONT_QI };                /* 天气 */

    const uint8_t *st = st_boot;
    uint8_t        n  = 3;

    if(step == 0)
    {
        Ui_Clear();

        WeatherIcon_Draw(42, 22, WEATHER_CLOUDY);

        /* 标题：环境气象站 */
        st7735s_ShowChineseString(24, 76, title, 5, UI_TEXT, UI_BG);

        /* 标题下的一条短色条，视觉上把标题和状态分开 */
        st7735s_FillRect(54, 98, 73, 99, UI_CYAN);

        Ui_TextCenter(136, "STM32F407 v1.0", UI_MUTED, UI_BG);
    }

    switch(step)
    {
        case 1: st = st_net; n = 3; break;
        case 2: st = st_ntp; n = 3; break;
        case 3: st = st_wx;  n = 2; break;
        default: break;
    }

    /* 状态行单独擦除，避免整屏重绘闪烁 */
    st7735s_ClearArea(0, 110, 127, 129, UI_BG);

    st7735s_ShowChineseString((uint16_t)((128 - n * 16) / 2), 112, st, n,
                              (step == 0) ? UI_CYAN : UI_AMBER, UI_BG);
}

/* ==================== 页面调度 ==================== */

void Page_Init(void)
{
    s_current   = PAGE_CLOCK;
    s_last_page = PAGE_CLOCK;
    s_tick_ms_base = 0;
    s_active    = 0;

    SettingsPage_Init();
}

void Page_Show(uint8_t index)
{
    if(index >= PAGE_COUNT)
    {
        index = 0;
    }

    s_current = index;
    s_active  = 1;

    Ui_Clear();

    if(s_pages[index].show != 0)
    {
        s_pages[index].show();
    }
}

void Page_Next(void)
{
    Page_Show((uint8_t)((s_current + 1u) % PAGE_COUNT));

    /* 翻页后清掉长按连发产生的事件，避免串到新页面 */
    Key_Flush();
}

void Page_Prev(void)
{
    Page_Show((uint8_t)((s_current + PAGE_COUNT - 1u) % PAGE_COUNT));

    Key_Flush();
}

void Page_HandleKey(uint8_t key, uint8_t event)
{
    /* ---------- 设置页优先 ---------- */
    if(SettingsPage_IsActive())
    {
        if(SettingsPage_OnKey(key, event))
        {
            SettingsPage_Leave();

            Page_Show(s_last_page);
            Key_Flush();
        }

        return;
    }

    /* ---------- 主页面 ---------- */

    if(key == KEY_OK && event == KEY_EVENT_LONG)
    {
        s_last_page = s_current;

        SettingsPage_Enter();

        return;
    }

    if(event != KEY_EVENT_SHORT)
    {
        return;
    }

    if(key == KEY_PREV)
    {
        Page_Prev();
    }
    else if(key == KEY_NEXT)
    {
        Page_Next();
    }
    else if(key == KEY_OK)
    {
        /*
         * K3 短按：请求立即刷新一次天气。
         * 只置标志，实际请求放在主循环里做 —— TLS 握手要几秒，
         * 在按键处理里直接调用会把整个界面卡住。
         */
        App_GetState()->weather_refresh_req = 1;
    }
}

void Page_Tick(uint32_t now_ms)
{
    /* 还没进主界面：开机画面别被页面内容盖住 */
    if(!s_active)
    {
        return;
    }

    if(SettingsPage_IsActive())
    {
        SettingsPage_Update();
        return;
    }

    if((uint32_t)(now_ms - s_tick_ms_base) < 200u)
    {
        return;
    }

    s_tick_ms_base = now_ms;

    if(s_pages[s_current].update != 0)
    {
        s_pages[s_current].update();
    }
}

uint8_t Page_Current(void)
{
    return s_current;
}

uint8_t Page_InSettings(void)
{
    return SettingsPage_IsActive();
}

/* 页面内部使用：拿自己的标题和页码，保证五处页眉格式一致 */
void Page_DrawHeader(uint8_t index)
{
    Ui_Header(s_pages[index].title, index, PAGE_COUNT);
}
