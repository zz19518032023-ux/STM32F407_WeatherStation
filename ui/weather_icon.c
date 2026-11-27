#include "weather_icon.h"
#include "ui_theme.h"
#include "st7735s.h"
#include "chinese_font.h"

/*
 * 天气图标：44x44 的方框，中心 (x+22, y+22)。
 *
 * 为什么手绘而不是用图片：
 *   - 一张 44x44 的 RGB565 位图要 3872 字节，八个图标就 30KB，
 *     而这个 Flash 一直很紧张；
 *   - 用圆形/矩形拼出来的图标天然是矢量的，换尺寸、换配色都不用重做。
 */

/* 蓬松云朵：三个实心圆 + 一条底边，宽约 28、高约 16 */
static void DrawCloud(uint16_t cx, uint16_t cy, uint16_t color)
{
    st7735s_DrawCircle((uint16_t)(cx - 8), (uint16_t)(cy + 2), 6, color, 1);
    st7735s_DrawCircle(cx, (uint16_t)(cy - 2), 8, color, 1);
    st7735s_DrawCircle((uint16_t)(cx + 9), (uint16_t)(cy + 3), 5, color, 1);

    st7735s_FillRect((uint16_t)(cx - 13), (uint16_t)(cy + 2),
                     (uint16_t)(cx + 13), (uint16_t)(cy + 7), color);
}

/* 太阳光线：八个方向，正交长一点、斜向短一点，视觉上才等长 */
static void DrawSunRays(uint16_t cx, uint16_t cy, uint16_t color)
{
    static const int8_t ray[8][4] =
    {
        {  12,  0,  18,  0 }, { -12,  0, -18,  0 },
        {   0, 12,   0, 18 }, {   0,-12,   0, -18 },
        {   9,  9,  14,  14 }, {  -9,  9, -14,  14 },
        {   9, -9,  14, -14 }, {  -9, -9, -14, -14 }
    };

    uint8_t i;

    for(i = 0; i < 8; i++)
    {
        st7735s_DrawLine((uint16_t)(cx + ray[i][0]), (uint16_t)(cy + ray[i][1]),
                         (uint16_t)(cx + ray[i][2]), (uint16_t)(cy + ray[i][3]),
                         color);
    }
}

/* 雨滴：三道 2 像素宽的斜线 */
static void DrawRain(uint16_t cx, uint16_t cy)
{
    uint8_t i;

    for(i = 0; i < 3; i++)
    {
        uint16_t dx = (uint16_t)(cx - 9 + i * 9);

        st7735s_DrawLine(dx, (uint16_t)(cy + 2), (uint16_t)(dx - 2), (uint16_t)(cy + 8), UI_CYAN);
        st7735s_DrawLine((uint16_t)(dx + 1), (uint16_t)(cy + 2),
                         (uint16_t)(dx - 1), (uint16_t)(cy + 8), UI_CYAN);
    }
}

/* 雪花：三个小十字 */
static void DrawSnow(uint16_t cx, uint16_t cy)
{
    uint8_t i;

    for(i = 0; i < 3; i++)
    {
        uint16_t dx = (uint16_t)(cx - 9 + i * 9);

        st7735s_DrawLine(dx, (uint16_t)(cy + 2), dx, (uint16_t)(cy + 7), UI_CYAN);
        st7735s_DrawLine((uint16_t)(dx - 2), (uint16_t)(cy + 4),
                         (uint16_t)(dx + 2), (uint16_t)(cy + 4), UI_CYAN);
    }
}

/* 闪电：三段折线拼出来的锯齿 */
static void DrawBolt(uint16_t cx, uint16_t cy)
{
    st7735s_FillRect((uint16_t)(cx + 2), cy, (uint16_t)(cx + 5), (uint16_t)(cy + 4), UI_AMBER);
    st7735s_FillRect((uint16_t)(cx), (uint16_t)(cy + 4), (uint16_t)(cx + 5), (uint16_t)(cy + 6), UI_AMBER);
    st7735s_FillRect(cx, (uint16_t)(cy + 6), (uint16_t)(cx + 3), (uint16_t)(cy + 11), UI_AMBER);
}

void WeatherIcon_Draw(uint16_t x, uint16_t y, uint8_t category)
{
    uint16_t cx = (uint16_t)(x + 22);
    uint16_t cy = (uint16_t)(y + 22);

    switch(category)
    {
        case WEATHER_SUNNY:
            st7735s_DrawCircle(cx, cy, 9, UI_SUN, 1);
            DrawSunRays(cx, cy, UI_SUN);
            break;

        case WEATHER_CLOUDY:
            /* 太阳露半个头 + 前面一朵云 */
            st7735s_DrawCircle((uint16_t)(x + 14), (uint16_t)(y + 15), 8, UI_SUN, 1);
            DrawSunRays((uint16_t)(x + 14), (uint16_t)(y + 15), UI_SUN);
            DrawCloud((uint16_t)(x + 21), (uint16_t)(y + 24), UI_CLOUD);
            break;

        case WEATHER_OVERCAST:
            /* 后面一朵暗云，前面一朵亮云，表示"阴" */
            DrawCloud((uint16_t)(x + 18), (uint16_t)(y + 16), UI_HAZE_B);
            DrawCloud((uint16_t)(x + 24), (uint16_t)(y + 26), UI_CLOUD);
            break;

        case WEATHER_RAINY:
            DrawCloud((uint16_t)(x + 22), (uint16_t)(y + 16), UI_CLOUD);
            DrawRain(cx, (uint16_t)(y + 26));
            break;

        case WEATHER_SNOW:
            DrawCloud((uint16_t)(x + 22), (uint16_t)(y + 16), UI_CLOUD);
            DrawSnow(cx, (uint16_t)(y + 26));
            break;

        case WEATHER_FOG:
            st7735s_FillRect((uint16_t)(x + 5), (uint16_t)(y + 14),
                             (uint16_t)(x + 38), (uint16_t)(y + 16), UI_CLOUD);
            st7735s_FillRect((uint16_t)(x + 10), (uint16_t)(y + 21),
                             (uint16_t)(x + 34), (uint16_t)(y + 23), UI_HAZE_B);
            st7735s_FillRect((uint16_t)(x + 5), (uint16_t)(y + 28),
                             (uint16_t)(x + 38), (uint16_t)(y + 30), UI_CLOUD);
            st7735s_FillRect((uint16_t)(x + 12), (uint16_t)(y + 35),
                             (uint16_t)(x + 30), (uint16_t)(y + 37), UI_HAZE_B);
            break;

        case WEATHER_HAZE:
            /*
             * 一个被霾压住的太阳：灰调的圆 + 三道横线从下缘扫过去，
             * 比"圆 + 两条杠"更像"看不清太阳"。
             */
            st7735s_DrawCircle(cx, (uint16_t)(y + 16), 9, UI_HAZE_A, 1);

            st7735s_FillRect((uint16_t)(x + 3), (uint16_t)(y + 22),
                             (uint16_t)(x + 40), (uint16_t)(y + 23), UI_HAZE_A);
            st7735s_FillRect((uint16_t)(x + 7), (uint16_t)(y + 28),
                             (uint16_t)(x + 36), (uint16_t)(y + 29), UI_HAZE_B);
            st7735s_FillRect((uint16_t)(x + 3), (uint16_t)(y + 34),
                             (uint16_t)(x + 40), (uint16_t)(y + 35), UI_HAZE_A);
            break;

        case WEATHER_THUNDER:
            DrawCloud((uint16_t)(x + 22), (uint16_t)(y + 16), UI_CLOUD);
            DrawBolt(cx, (uint16_t)(y + 26));
            break;

        default:
            /* 未知：留一个问号，别画成空白让人以为是没刷新 */
            st7735s_ShowChar((uint16_t)(x + 18), (uint16_t)(y + 14), '?', UI_DIM, UI_BG);
            break;
    }
}
