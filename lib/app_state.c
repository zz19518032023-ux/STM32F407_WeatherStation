#include "app_state.h"
#include <string.h>

static AppState s_state;

AppState *App_GetState(void)
{
    return &s_state;
}

void App_StateReset(void)
{
    memset(&s_state, 0, sizeof(s_state));

    /* 上电时网络/天气都没就绪，页面上要显示 "--" 而不是 0 */
    s_state.weather_cat = 0;    /* WEATHER_UNKNOWN */
}
