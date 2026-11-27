
#include "stm32f4xx.h"
#include "cpu_tick.h"
#include "st7735s.h"
#include "rtc.h"
#include "aht20.h"
#include "key.h"
#include "esp32.h"
#include "esp32_http.h"
#include "weather_service.h"
#include "page.h"
#include "app_state.h"
#include "netdiag.h"
#include "watchdog.h"

#include <stdio.h>
#include <string.h>

/* ==================== 编译开关 ==================== */

/*
 * 看门狗自测：
 * 每次上电后，进主页 10 秒主动死循环一次，
 * 用来确认 IWDG 真的会在 2.5 秒内把板子拉回来。
 * 被咬重启后 g_reset_cause 变成 IWDG，条件不再成立，
 * 所以只会死这一次，不会来回重启。
 * 验证通过后改成 0。
 */
#define WDG_SELFTEST   0

/* ==================== 调试变量 ==================== */

/* NTP解析得到的时间 */
RTC_TimeTypeDef g_ntp_time;
RTC_DateTypeDef g_ntp_date;

/* 写入RTC后重新读取的时间 */
RTC_TimeTypeDef g_rtc_check_time;
RTC_DateTypeDef g_rtc_check_date;

/* 调试状态 */
volatile uint8_t g_ntp_sync_ok = 0;
volatile uint8_t g_rtc_set_ok = 0;
volatile uint8_t g_esp32_ready = 0;
volatile uint8_t g_aht20_ready = 0;
volatile uint8_t g_wifi_connected = 0;
volatile uint8_t g_rtc_ok = 0;

volatile uint32_t g_ntp_retry_count = 0;

/* 上次复位原因，开机时读一次，调试器 Watch 窗口可直接看 */
volatile WDG_ResetCause g_reset_cause = WDG_RST_UNKNOWN;

/* ==================== 定时参数 ==================== */

/* NTP同步成功后，每隔6小时重新校准一次 */
#define NTP_RESYNC_INTERVAL_MS   (6u * 60u * 60u * 1000u)

/* Wi-Fi状态检测周期 */
#define WIFI_CHECK_INTERVAL_MS   5000u

/* ESP32 AT通信恢复检测周期 */
#define ESP32_RETRY_INTERVAL_MS  5000u

/* NTP同步失败后的重试周期 */
#define NTP_RETRY_INTERVAL_MS    5000u

/* 天气刷新周期：成功 10 分钟一次（144 次/天，远低于免费额度 1000 次/天） */
#define WEATHER_REFRESH_MS       (10u * 60u * 1000u)

/* 天气获取失败后的重试周期 */
#define WEATHER_RETRY_MS         30000u

/* AHT20 掉线后的重新初始化周期 */
#define AHT20_RETRY_MS           5000u

/* AHT20 连续读失败多少次判定为掉线 */
#define AHT20_FAIL_LIMIT         3u

/* ==================== 静态数据 ==================== */

static RTC_TimeTypeDef rtc_time;
static RTC_DateTypeDef rtc_date;

static uint32_t boot_ms;

/* ==================== RTC数据更新 ==================== */

static void UpdateRTCData(void)
{
    AppState *st = App_GetState();

    st->rtc_ok = g_rtc_ok;

    /* RTC 外设没起来（LSE/LSI 都失败）时不显示假时间 */
    if(!g_rtc_ok)
    {
        return;
    }

    /*
     * 先读取时间，再读取日期。
     * STM32 RTC读取日期时会解除相关寄存器锁定。
     */
    My_RTC_GetTime(&rtc_time);
    My_RTC_GetDate(&rtc_date);

    st->hour    = rtc_time.RTC_Hours;
    st->minute  = rtc_time.RTC_Minutes;
    st->second  = rtc_time.RTC_Seconds;

    st->year    = (uint16_t)(2000 + rtc_date.RTC_Year);
    st->month   = rtc_date.RTC_Month;
    st->day     = rtc_date.RTC_Date;
    st->weekday = rtc_date.RTC_WeekDay;
}

/* ==================== AHT20数据更新 ==================== */

/*
 * 传感器失效自恢复：
 *   未就绪 → 每 5 秒重新初始化一次（热插拔、上电时序抖动都能自愈）；
 *   连续读失败 3 次 → 判定掉线，退回未就绪状态，交给上面重初始化。
 * 掉线期间页面显示 "--"，不保留上一条读数，避免误读成当前环境。
 */
static void UpdateAHT20Data(void)
{
    static uint8_t  fail_count = 0;
    static uint32_t last_retry_ms = 0;
    float temp_f = 0.0f;
    float hum_f  = 0.0f;
    uint32_t now;
    AppState *st = App_GetState();

    if(!g_aht20_ready)
    {
        st->aht_ok = 0;

        now = (uint32_t)cpu_get_ms();

        if((uint32_t)(now - last_retry_ms) >= AHT20_RETRY_MS)
        {
            last_retry_ms = now;

            if(AHT20_Init())
            {
                g_aht20_ready = 1;
                fail_count = 0;
            }
        }

        return;
    }

    if(AHT20_ReadData(&temp_f, &hum_f))
    {
        fail_count = 0;

        st->indoor_temp = temp_f;

        /* 页面湿度字段为整数，进行四舍五入 */
        st->indoor_hum  = (int32_t)(hum_f + 0.5f);
        st->aht_ok      = 1;

        return;
    }

    if(++fail_count >= AHT20_FAIL_LIMIT)
    {
        fail_count = 0;
        g_aht20_ready = 0;
        st->aht_ok = 0;
    }
}

/* ==================== 网络状态同步 ==================== */

static void SyncNetworkState(void)
{
    ESP32_DataTypeDef *d = ESP32_GetData();
    AppState *st = App_GetState();

    st->esp_ok  = g_esp32_ready;
    st->wifi_ok = g_wifi_connected;

    strncpy(st->ip, d->ip_address, sizeof(st->ip) - 1);
    st->ip[sizeof(st->ip) - 1] = '\0';

    strncpy(st->ssid, d->wifi_ssid, sizeof(st->ssid) - 1);
    st->ssid[sizeof(st->ssid) - 1] = '\0';
}

/* ==================== 网络天气更新 ==================== */

/*
 * 失败退避：30s → 60s → 120s → 240s → 480s → 上限 10 分钟。
 *
 * 为什么需要：和风的 401/403 这类失败也会计入配额，
 * 固定 30 秒重试在 key 写错或欠费时会一天打满 2880 次，
 * 直接把免费额度（1000 次/天）耗光。
 */
static uint32_t WeatherBackoffMs(void)
{
    uint16_t fails = WeatherService_Get()->fail_count;
    uint32_t delay = WEATHER_RETRY_MS;

    while(fails > 1u && delay < WEATHER_REFRESH_MS)
    {
        delay <<= 1;
        fails--;
    }

    return (delay > WEATHER_REFRESH_MS) ? WEATHER_REFRESH_MS : delay;
}

/*
 * 取一次实时天气并写入共享状态。
 * 失败时保留上一次的天气（旧值比 "--" 有用），只更新失败计数与错误码。
 */
static uint8_t UpdateWeatherData(void)
{
    WeatherNow *now;
    AppState *st = App_GetState();

    if(!g_wifi_connected)
    {
        return 0;
    }

    if(!WeatherService_Update())
    {
        now = WeatherService_Get();

        st->weather_result   = now->last_result;
        st->weather_fail_cnt = now->fail_count;

        /*
         * 从来没取到过数据时保持 weather_valid = 0，
         * 页面会把失败原因（TOF/CNT/RCV/GZ…）画在天气那一行。
         */
        return 0;
    }

    now = WeatherService_Get();

    st->weather_valid    = 1;
    st->weather_cat      = now->category;
    st->outdoor_temp     = now->temp;
    st->outdoor_hum      = now->humidity;
    st->weather_result   = now->last_result;
    st->weather_ok_cnt   = now->ok_count;
    st->weather_fail_cnt = now->fail_count;

    strncpy(st->weather_text, now->text, sizeof(st->weather_text) - 1);
    st->weather_text[sizeof(st->weather_text) - 1] = '\0';

    /* 记下这次成功的时刻，天气页显示"更新 hh:mm" */
    st->weather_upd_hour = st->hour;
    st->weather_upd_min  = st->minute;

    return 1;
}

/* ==================== ESP32网络时间同步 ==================== */

static uint8_t ESP32_SyncRTC(void)
{
    g_ntp_sync_ok = 0;
    g_rtc_set_ok = 0;

    g_ntp_retry_count++;

    /*
     * RTC 外设没起来时先补一次初始化，
     * 否则 SetTime 会“成功”但 RTC 根本不在走，屏幕上是一个冻住的时间。
     */
    if(!g_rtc_ok)
    {
        g_rtc_ok = My_RTC_Init();

        if(!g_rtc_ok)
        {
            App_GetState()->ntp_ok = 0;

            return 0;
        }
    }

    /* 获取ESP32的NTP时间 */
    if(!ESP32_GetNetworkTime(&g_ntp_time, &g_ntp_date))
    {
        App_GetState()->ntp_ok = 0;

        return 0;
    }

    g_ntp_sync_ok = 1;

    /* 写入STM32 RTC，不额外增加8小时 */
    if(!My_RTC_SetDateTime(&g_ntp_time, &g_ntp_date))
    {
        g_ntp_sync_ok = 0;
        App_GetState()->ntp_ok = 0;

        return 0;
    }

    /* 写入后立即回读 */
    My_RTC_GetTime(&g_rtc_check_time);
    My_RTC_GetDate(&g_rtc_check_date);

    /*
     * 回读校验：
     * 如果小时不一致，则重新写入一次。
     */
    if(g_rtc_check_time.RTC_Hours != g_ntp_time.RTC_Hours)
    {
        if(!My_RTC_SetDateTime(&g_ntp_time, &g_ntp_date))
        {
            g_ntp_sync_ok = 0;
            App_GetState()->ntp_ok = 0;

            return 0;
        }

        My_RTC_GetTime(&g_rtc_check_time);
        My_RTC_GetDate(&g_rtc_check_date);

        if(g_rtc_check_time.RTC_Hours != g_ntp_time.RTC_Hours)
        {
            g_ntp_sync_ok = 0;
            App_GetState()->ntp_ok = 0;

            return 0;
        }
    }

    g_rtc_set_ok = 1;

    App_GetState()->ntp_ok = 1;

    return 1;
}

/* ==================== ESP32链路维护 ==================== */

/*
 * 发送AT握手，确认ESP32串口通信正常。
 */
static uint8_t ESP32_BringUp(void)
{
    if(ESP32_SendCommand("AT", 1000) != ESP32_RESULT_OK)
    {
        g_esp32_ready = 0;
        return 0;
    }

    g_esp32_ready = 1;

    return 1;
}

/*
 * 刷新网络状态。
 * 在ESP32首次连接成功或串口恢复时调用。
 */
static void ESP32_RefreshNetworkState(void)
{
    /* 配置NTP东八区 */
    ESP32_ConfigNTP();

    /* 查询Wi-Fi、IP等信息 */
    ESP32_RunDiagnostics();

    if(ESP32_GetData()->wifi_connected)
    {
        g_wifi_connected = 1;

        /* 已连接路由器后，设置自动重连参数 */
        ESP32_ConfigWiFiReconnect();
    }
    else
    {
        g_wifi_connected = 0;
    }

    SyncNetworkState();
}

/*
 * 轻量检测Wi-Fi连接状态。
 *
 * 注意：
 * 如果AT查询本身失败，不立即认定Wi-Fi已经断开，
 * 避免串口偶发超时造成网络状态误判。
 */
static void ESP32_MonitorWiFi(void)
{
    uint8_t wifi_state;

    if(!g_esp32_ready)
    {
        return;
    }

    wifi_state = ESP32_CheckWiFi();

    /* 查询指令执行失败，保留之前的网络状态 */
    if(!ESP32_GetData()->wifi_state_query_ok)
    {
        return;
    }

    /* 查询成功后更新实际状态 */
    g_wifi_connected = wifi_state;

    SyncNetworkState();
}

/*
 * 处理Wi-Fi连接状态变化。
 * 连接恢复后立即重新同步RTC。
 */
static void ESP32_HandleWiFiChange(uint8_t previous_state)
{
    if(previous_state == g_wifi_connected)
    {
        return;
    }

    if(g_wifi_connected)
    {
        /* 重新配置NTP */
        ESP32_ConfigNTP();

        /* 重新设置自动重连参数 */
        ESP32_ConfigWiFiReconnect();

        /* 网络恢复后立即同步RTC */
        if(ESP32_SyncRTC())
        {
            UpdateRTCData();
        }
    }
    else
    {
        /*
         * 原来的NTP同步状态不再用于后续调度。
         * RTC继续依靠自身晶振走时。
         */
        g_ntp_sync_ok = 0;

        App_GetState()->ntp_ok = 0;
    }

    SyncNetworkState();
}

/* ==================== 阻塞期钩子 ==================== */

/*
 * AT 指令和 TLS 请求期间主循环是停住的，
 * 这里借 esp32.c 里每一毫秒一次的等待点扫描按键、刷新界面，
 * 否则按一下键要等好几秒才有反应。
 */
void App_BlockingHook(void)
{
    /*
     * AT 指令和 TLS 握手期间主循环是停住的，
     * 这里不只是刷界面，还是看门狗在长等待里唯一的续命点。
     * 少这一行，一次 6 秒的 HttpExpect 超时就会把板子咬复位。
     */
    WDG_Feed();

    Key_Scan();
    Page_Tick((uint32_t)cpu_get_ms());
}

/* ==================== 主函数 ==================== */

int main(void)
{
    uint8_t at_retry;
    uint8_t at_ok = 0;
    uint8_t k;
    uint8_t event;

    uint8_t previous_wifi_state = 0;

    uint32_t now_ms;
    uint32_t last_time_ms;
    uint32_t last_sensor_ms;
    uint32_t last_esp32_ms;
    uint32_t last_ntp_ms;
    uint32_t last_wifi_check_ms;
    uint32_t last_weather_ms;

    uint32_t ntp_period_ms;
    uint32_t weather_period_ms;

    AppState *st;

    /* 1. 初始化系统节拍 */
    cpu_tick_init();

    /*
     * 读上次复位原因。
     * 必须早于任何 RCC_ClearFlag，也早于看门狗启动，
     * 否则上一次复位的信息会被这次开机的流程盖掉。
     */
    g_reset_cause = WDG_GetResetCause();

    /* 2. 初始化LCD与按键 */
    st7735s_Init();

    App_StateReset();

    Key_Init();
    Page_Init();

    /* 开机画面：先给一张"环境气象站"，后面每推进一步就换一次状态行 */
    Ui_Splash(0);

    /* 上次是被看门狗咬的，就在开机画面底部留个记号，便于现场判断 */
    if(g_reset_cause == WDG_RST_IWDG)
    {
        st7735s_ClearArea(0, 130, 127, 146, UI_BG);
        Ui_TextCenter(136, "RST: IWDG", UI_AMBER, UI_BG);
    }

    /* 3. 初始化RTC（LSE 失败时自动退回 LSI，仍有时间可显示） */
    g_rtc_ok = My_RTC_Init();
    UpdateRTCData();

    /* 4. 初始化AHT20 */
    g_aht20_ready = AHT20_Init();
    UpdateAHT20Data();

    /* 5. 初始化ESP32串口 */
    ESP32_Init(115200);

    st = App_GetState();
    SyncNetworkState();

    Ui_Splash(1);       /* 连接中 */

#if NET_DIAG_ENABLE
    /*
     * 网络诊断模式：
     * 等模块启动完成后探测 AT 链路、固件版本、Wi-Fi、IP、
     * 被动接收 / TLS 能力、NTP 时间和 TCP 连通性，结果直接画在屏上。
     * 探测完停在这里，方便逐个核对接线。
     */
    cpu_delay_ms(1500);

    NetDiag_Run();

    while(1)
    {
        cpu_delay_ms(1000);
    }
#endif

    /* 6. 等待ESP32启动 */
    cpu_delay_ms(1000);

    for(at_retry = 0; at_retry < 5; at_retry++)
    {
        if(ESP32_BringUp())
        {
            at_ok = 1;
            break;
        }

        cpu_delay_ms(1000);
    }

    /* 7. 首次网络检测、NTP同步与天气获取 */
    if(at_ok)
    {
        ESP32_RefreshNetworkState();

        if(g_wifi_connected)
        {
            /* 先校时（快），再取天气（TLS 握手较慢，可能几秒） */
            Ui_Splash(2);       /* 校时中 */

            ESP32_SyncRTC();
            UpdateRTCData();

            Ui_Splash(3);       /* 天气 */

            UpdateWeatherData();
        }
    }

    /* 数据齐了再进主页，避免先闪一屏 "--" */
    Page_Show(PAGE_CLOCK);

    /*
     * 看门狗放在这里启动，而不是 main() 开头。
     * 开机阶段有一串 cpu_delay_ms(1000) 和 5 次 AT 重试，
     * 这些延迟本身不喂狗，提前启动会在网络不顺时反复复位，
     * 现象是"网络差就重启"，反而更难查。
     */
    WDG_Init();

    /* 8. 初始化定时器 */
    boot_ms = (uint32_t)cpu_get_ms();
    now_ms  = boot_ms;

    last_time_ms = now_ms;
    last_sensor_ms = now_ms;
    last_esp32_ms = now_ms;
    last_ntp_ms = now_ms;
    last_wifi_check_ms = now_ms;
    last_weather_ms = now_ms;

    previous_wifi_state = g_wifi_connected;

    /* ==================== 主循环 ==================== */

    while(1)
    {
        cpu_delay_ms(10);

        now_ms = (uint32_t)cpu_get_ms();

        /* ================= 按键 ================= */

        Key_Scan();

        for(k = 0; k < KEY_COUNT; k++)
        {
            event = Key_GetEvent(k);

            if(event != KEY_EVENT_NONE)
            {
                Page_HandleKey(k, event);
            }
        }

        /* 页面局部刷新（内部 200ms 限流） */
        Page_Tick(now_ms);

        /* 主循环还活着。10ms 一圈，远小于 1.7s 的最短超时 */
        WDG_Feed();

#if WDG_SELFTEST
        /*
         * 一次性自测：
         * 上次复位不是看门狗咬的，说明这次上电还没验证过，
         * 进主页 10 秒后主动装死；被咬重启后 g_reset_cause
         * 已经是 WDG_RST_IWDG，条件不成立，不会反复重启。
         */
        if(g_reset_cause != WDG_RST_IWDG &&
           (uint32_t)(now_ms - boot_ms) > 10000u)
        {
            while(1);
        }
#endif

        /* 运行时长 */
        st->uptime_s = (now_ms - boot_ms) / 1000u;

        /* ================= 数据采集 ================= */

        /* 每秒更新一次RTC */
        if((uint32_t)(now_ms - last_time_ms) >= 1000u)
        {
            last_time_ms = now_ms;

            UpdateRTCData();
        }

        /* 每2秒读取一次AHT20 */
        if((uint32_t)(now_ms - last_sensor_ms) >= 2000u)
        {
            last_sensor_ms = now_ms;

            UpdateAHT20Data();
        }

        /* ================= 手动刷新天气 ================= */

        /*
         * K3 短按置位，这里消费。
         * 请求会阻塞几秒，所以不能放在按键处理里做。
         */
        if(st->weather_refresh_req)
        {
            st->weather_refresh_req = 0;

            if(g_wifi_connected && g_esp32_ready)
            {
                UpdateWeatherData();

                last_weather_ms = (uint32_t)cpu_get_ms();
            }
        }

        /* ================= ESP32串口恢复 ================= */

        if(!g_esp32_ready)
        {
            if((uint32_t)(now_ms - last_esp32_ms) >= ESP32_RETRY_INTERVAL_MS)
            {
                last_esp32_ms = now_ms;

                if(ESP32_BringUp())
                {
                    ESP32_RefreshNetworkState();

                    if(g_wifi_connected)
                    {
                        ESP32_SyncRTC();
                        UpdateRTCData();
                    }

                    previous_wifi_state = g_wifi_connected;

                    last_ntp_ms = (uint32_t)cpu_get_ms();
                    last_wifi_check_ms = last_ntp_ms;
                }
                else
                {
                    SyncNetworkState();
                }
            }
        }
        else
        {
            /* ================= Wi-Fi状态监测 ================= */

            if((uint32_t)(now_ms - last_wifi_check_ms) >= WIFI_CHECK_INTERVAL_MS)
            {
                last_wifi_check_ms = now_ms;

                previous_wifi_state = g_wifi_connected;

                ESP32_MonitorWiFi();

                /* 处理Wi-Fi连接状态变化 */
                ESP32_HandleWiFiChange(previous_wifi_state);

                /*
                 * 网络重新连接后，重置NTP计时起点，
                 * 避免立即重复同步。
                 */
                if(previous_wifi_state != g_wifi_connected)
                {
                    last_ntp_ms = (uint32_t)cpu_get_ms();

                    /*
                     * 网络状态刚变化：缓存天气作废、退避计数清零，
                     * 恢复连接时下一个循环立刻重新取一次。
                     */
                    WeatherService_Get()->valid = 0;
                    WeatherService_Get()->fail_count = 0;

                    st->weather_valid = 0;

                    last_weather_ms = last_ntp_ms - WEATHER_RETRY_MS;
                }
            }

            /* ================= NTP定时同步 ================= */

            if(g_wifi_connected)
            {
                /*
                 * 尚未同步成功：每5秒重试。
                 * 已同步成功：每6小时重新校准。
                 */
                ntp_period_ms = g_ntp_sync_ok ?
                                NTP_RESYNC_INTERVAL_MS :
                                NTP_RETRY_INTERVAL_MS;

                if((uint32_t)(now_ms - last_ntp_ms) >= ntp_period_ms)
                {
                    last_ntp_ms = now_ms;

                    if(ESP32_SyncRTC())
                    {
                        UpdateRTCData();
                    }
                }

                /* ================= 天气定时刷新 ================= */

                /*
                 * 成功过一次就 10 分钟刷一次（144 次/天），
                 * 失败则 30 秒后重试，避免断网时一直空转。
                 */
                weather_period_ms = WeatherService_Get()->valid ?
                                    WEATHER_REFRESH_MS :
                                    WeatherBackoffMs();

                if((uint32_t)(now_ms - last_weather_ms) >= weather_period_ms)
                {
                    last_weather_ms = (uint32_t)cpu_get_ms();
                    UpdateWeatherData();
                }
            }
        }
    }
}
