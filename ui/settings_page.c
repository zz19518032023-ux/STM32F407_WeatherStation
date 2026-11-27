#include "settings_page.h"
#include "page.h"
#include "key.h"
#include "rtc.h"
#include "st7735s.h"
#include "chinese_font.h"

#include <stdio.h>

/*
 * 设置页（长按 K3 进入）
 *
 *   y=1    设置              SET
 *   y=17   ─────────────────────
 *   y=21   ┃HOUR        23        ← 选中行：深色卡片 + 左侧色条
 *   y=40    MIN         00
 *   y=59    YEAR      2026
 *   y=78    MONTH       11
 *   y=97    DAY         26
 *   y=116   EXIT        OK
 *   y=141  ── 页脚 ──
 *          K1/K2:SEL  K3:OK
 *
 * 操作：
 *   K1/K2 短按或长按   移动选项 / 加减数值
 *   K3   短按          进入编辑 / 结束编辑（立即写回 RTC）
 *   K3   长按          保存并退出
 *
 * 编辑中的行整条变成琥珀底黑字，和"只是选中"区分开，
 * 避免按错了还在那儿加减数值。
 */

#define ITEM_HOUR   0
#define ITEM_MIN    1
#define ITEM_YEAR   2
#define ITEM_MONTH  3
#define ITEM_DAY    4
#define ITEM_EXIT   5
#define ITEM_COUNT  6

#define ROW_Y0      21
#define ROW_H       19

static const char * const s_labels[ITEM_COUNT] =
{
    "HOUR", "MIN", "YEAR", "MONTH", "DAY", "EXIT"
};

static uint8_t          s_active;
static uint8_t          s_item;
static uint8_t          s_editing;
static uint8_t          s_dirty;

static RTC_TimeTypeDef  s_time;
static RTC_DateTypeDef  s_date;

/* ==================== 内部工具 ==================== */

static uint8_t DaysInMonth(uint16_t year, uint8_t month)
{
    static const uint8_t days[12] = {31,28,31,30,31,30,31,31,30,31,30,31};

    if(month < 1 || month > 12)
    {
        return 31;
    }

    if(month == 2 && ((year % 4u == 0u && year % 100u != 0u) || year % 400u == 0u))
    {
        return 29;
    }

    return days[month - 1];
}

/* Sakamoto 算法：返回 1=周一 ... 7=周日，与 RTC_WeekDay 一致 */
static uint8_t WeekdayFromYMD(uint16_t year, uint8_t month, uint8_t day)
{
    static const uint8_t t[12] = {0,3,2,5,0,3,5,1,4,6,2,4};
    uint16_t y = year;

    if(month < 3)
    {
        y -= 1;
    }

    {
        uint8_t w = (uint8_t)((y + y / 4u - y / 100u + y / 400u + t[month - 1] + day) % 7u);

        return (w == 0) ? 7 : w;
    }
}

static int16_t WrapInt(int16_t value, int16_t delta, int16_t lo, int16_t hi)
{
    int16_t range = (int16_t)(hi - lo + 1);

    value = (int16_t)(value + delta);

    while(value > hi)
    {
        value -= range;
    }

    while(value < lo)
    {
        value += range;
    }

    return value;
}

/* ==================== 绘制 ==================== */

static void DrawRow(uint8_t item)
{
    uint16_t y  = (uint16_t)(ROW_Y0 + item * ROW_H);
    uint16_t bg;
    uint16_t fg;
    uint16_t vg;
    char     buf[12];

    if(item == s_item && s_editing)
    {
        /* 编辑中：整行琥珀底黑字 */
        bg = UI_AMBER;
        fg = BLACK;
        vg = BLACK;
    }
    else if(item == s_item)
    {
        /* 选中未编辑：深色卡片 + 白字 + 琥珀数值 */
        bg = UI_PANEL_HI;
        fg = UI_TEXT;
        vg = UI_AMBER;

        st7735s_FillRect(0, y, 1, (uint16_t)(y + ROW_H - 1), UI_CYAN);
    }
    else
    {
        /* 普通行：隔行深浅，形成表格感 */
        bg = (item & 1u) ? UI_PANEL : UI_BG;
        fg = UI_DIM;
        vg = UI_TEXT;
    }

    st7735s_FillRect(2, y, 125, (uint16_t)(y + ROW_H - 1), bg);

    st7735s_ShowString(10, (uint16_t)(y + 1), s_labels[item], fg, bg);

    buf[0] = '\0';

    switch(item)
    {
        case ITEM_HOUR:
            sprintf(buf, "%02d", s_time.RTC_Hours);
            break;

        case ITEM_MIN:
            sprintf(buf, "%02d", s_time.RTC_Minutes);
            break;

        case ITEM_YEAR:
            sprintf(buf, "%d", 2000 + s_date.RTC_Year);
            break;

        case ITEM_MONTH:
            sprintf(buf, "%02d", s_date.RTC_Month);
            break;

        case ITEM_DAY:
            sprintf(buf, "%02d", s_date.RTC_Date);
            break;

        case ITEM_EXIT:
            sprintf(buf, "OK");
            break;

        default:
            break;
    }

    st7735s_ShowString(78, (uint16_t)(y + 1), buf, vg, bg);

    /* 编辑中给出可加减的暗示 */
    if(item == s_item && s_editing && item != ITEM_EXIT)
    {
        st7735s_ShowString(62, (uint16_t)(y + 1), "<", BLACK, bg);
        st7735s_ShowString(102, (uint16_t)(y + 1), ">", BLACK, bg);
    }
}

static void DrawAll(void)
{
    static const uint8_t title[] = { FONT_SHE, FONT_ZHI };
    uint8_t i;

    st7735s_Clear(UI_BG);

    /* 页眉：和主页一样的样式，右侧标注 SET */
    st7735s_FillRect(0, 3, 2, 14, UI_CYAN);
    st7735s_ShowChineseString(7, 1, title, 2, UI_TEXT, UI_BG);
    st7735s_ShowString(104, 1, "SET", UI_CYAN, UI_BG);
    st7735s_DrawLine(0, UI_HEADER_LINE_Y, 127, UI_HEADER_LINE_Y, UI_LINE);

    for(i = 0; i < ITEM_COUNT; i++)
    {
        DrawRow(i);
    }

    st7735s_DrawLine(0, UI_FOOTER_LINE_Y, 127, UI_FOOTER_LINE_Y, UI_LINE);
    st7735s_ShowString(4, UI_FOOTER_TEXT_Y, "K1/K2", UI_DIM, UI_BG);
    st7735s_ShowString(48, UI_FOOTER_TEXT_Y, "SEL", UI_MUTED, UI_BG);
    st7735s_ShowString(80, UI_FOOTER_TEXT_Y, "K3", UI_CYAN, UI_BG);
    st7735s_ShowString(100, UI_FOOTER_TEXT_Y, "OK", UI_MUTED, UI_BG);
}

/* ==================== 数据保存 ==================== */

static void SaveIfDirty(void)
{
    if(!s_dirty)
    {
        return;
    }

    /* 秒归零：手动设置的都是整分 */
    s_time.RTC_Seconds = 0;

    if(s_date.RTC_Date > DaysInMonth((uint16_t)(2000 + s_date.RTC_Year), s_date.RTC_Month))
    {
        s_date.RTC_Date = DaysInMonth((uint16_t)(2000 + s_date.RTC_Year), s_date.RTC_Month);
    }

    /* 星期必须按年月日重算，否则写进 RTC 的星期是错的 */
    s_date.RTC_WeekDay = WeekdayFromYMD((uint16_t)(2000 + s_date.RTC_Year),
                                        s_date.RTC_Month,
                                        s_date.RTC_Date);

    My_RTC_SetDateTime(&s_time, &s_date);

    s_dirty = 0;
}

/* ==================== 数值调整 ==================== */

static void Adjust(int16_t delta)
{
    switch(s_item)
    {
        case ITEM_HOUR:
            s_time.RTC_Hours = (uint8_t)WrapInt(s_time.RTC_Hours, delta, 0, 23);
            break;

        case ITEM_MIN:
            s_time.RTC_Minutes = (uint8_t)WrapInt(s_time.RTC_Minutes, delta, 0, 59);
            break;

        case ITEM_YEAR:
            s_date.RTC_Year = (uint8_t)WrapInt(s_date.RTC_Year, delta, 0, 99);
            break;

        case ITEM_MONTH:
            s_date.RTC_Month = (uint8_t)WrapInt(s_date.RTC_Month, delta, 1, 12);
            break;

        case ITEM_DAY:
            s_date.RTC_Date = (uint8_t)WrapInt(s_date.RTC_Date, delta, 1,
                                               DaysInMonth((uint16_t)(2000 + s_date.RTC_Year),
                                                           s_date.RTC_Month));
            break;

        default:
            return;
    }

    s_dirty = 1;

    DrawRow(s_item);
}

static void Select(uint8_t item)
{
    uint8_t old = s_item;

    s_item = item;

    DrawRow(old);
    DrawRow(s_item);
}

/* ==================== 对外接口 ==================== */

void SettingsPage_Init(void)
{
    s_active  = 0;
    s_item    = ITEM_HOUR;
    s_editing = 0;
    s_dirty   = 0;
}

void SettingsPage_Enter(void)
{
    My_RTC_GetTime(&s_time);
    My_RTC_GetDate(&s_date);

    /*
     * 日期读回来可能是 0（未校时的板子），写 RTC 会被拒绝，
     * 这里兜一个合法值，保证界面能操作。
     */
    if(s_date.RTC_Month < 1 || s_date.RTC_Month > 12)
    {
        s_date.RTC_Month = 1;
    }

    if(s_date.RTC_Date < 1 || s_date.RTC_Date > 31)
    {
        s_date.RTC_Date = 1;
    }

    s_active  = 1;
    s_item    = ITEM_HOUR;
    s_editing = 0;
    s_dirty   = 0;

    DrawAll();
}

void SettingsPage_Leave(void)
{
    SaveIfDirty();

    s_active  = 0;
    s_editing = 0;
}

uint8_t SettingsPage_IsActive(void)
{
    return s_active;
}

void SettingsPage_Show(void)
{
    if(s_active)
    {
        DrawAll();
    }
}

void SettingsPage_Update(void)
{
    /* 设置页内容只在按键时变化，不需要周期刷新 */
}

uint8_t SettingsPage_OnKey(uint8_t key, uint8_t event)
{
    if(event == KEY_EVENT_NONE)
    {
        return 0;
    }

    /*
     * 长按 K3 进来后手指还没松，模块会持续报 REPEAT。
     * 这里丢掉 K3 的连发，否则刚进设置页选项就自己往下跳。
     * K1/K2 的连发要保留 —— 设置里靠它快速加减数值。
     */
    if(key == KEY_OK && event == KEY_EVENT_REPEAT)
    {
        return 0;
    }

    /* 长按 K3：保存并退出，任何时候都生效 */
    if(key == KEY_OK && event == KEY_EVENT_LONG)
    {
        SaveIfDirty();

        return 1;
    }

    if(s_editing)
    {
        if(key == KEY_OK && event == KEY_EVENT_SHORT)
        {
            s_editing = 0;

            SaveIfDirty();
            DrawRow(s_item);

            return 0;
        }

        if(key == KEY_PREV)
        {
            Adjust(-1);
        }
        else if(key == KEY_NEXT)
        {
            Adjust(1);
        }

        return 0;
    }

    if(key == KEY_PREV)
    {
        Select((uint8_t)((s_item + ITEM_COUNT - 1u) % ITEM_COUNT));
    }
    else if(key == KEY_NEXT)
    {
        Select((uint8_t)((s_item + 1u) % ITEM_COUNT));
    }
    else if(key == KEY_OK && event == KEY_EVENT_SHORT)
    {
        if(s_item == ITEM_EXIT)
        {
            SaveIfDirty();

            return 1;
        }

        s_editing = 1;
        DrawRow(s_item);
    }

    return 0;
}
