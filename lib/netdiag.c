/*
 * ESP32-C3 链路与能力诊断页
 *
 * 上电后依次探测：
 *   AT            —— 串口链路是否通（TOF 表示一个字节都没收到，接线/波特率问题）
 *   AT+GMR        —— AT 固件版本
 *   AT+CWMODE?    —— Wi-Fi 工作模式
 *   AT+CWJAP?     —— 是否已连上路由器
 *   AT+CIFSR      —— 拿到的 IP
 *   AT+CIPRECVTYPE? —— 是否支持被动接收（HTTP 大响应必须用）
 *   AT+CIPSSLSIZE?  —— 是否支持 TLS（和风天气走 HTTPS 必须用）
 *   AT+CIPSNTPTIME? —— 模块侧时间（验证时区）
 *   AT+CIPSTART   —— 真实 TCP 连通性测试
 *
 * 每行 <= 16 个字符，8x16 点阵正好占满 128 像素宽。
 */
#include "netdiag.h"

#include "stm32f4xx.h"
#include <stdio.h>
#include <string.h>

#include "st7735s.h"
#include "esp32.h"
#include "esp32_http.h"
#include "json_lite.h"
#include "weather_cfg.h"
#include "usart2.h"
#include "cpu_tick.h"

/*
 * 关掉诊断开关时，整个文件编成空对象。
 * 只在 main.c 里加 #if 是不够的——那样 netdiag.c 照样会被编译链接，
 * 白白占着几 KB 固件，而且地图文件里还能看到死代码。
 */
#if NET_DIAG_ENABLE

#define DIAG_LINE_H   16

/* 和风天气响应体缓冲，放在静态区避免占用栈 */
static char diag_body[800];

static void DiagRow(uint8_t row, const char *text, uint16_t color)
{
    uint16_t y = (uint16_t)(row * DIAG_LINE_H);

    /* 先擦掉整行，避免上一次的长字符串残留 */
    st7735s_FillRect(0, y, ST7735S_WIDTH - 1, (uint16_t)(y + DIAG_LINE_H - 1), BLACK);
    st7735s_ShowString(0, y, text, color, BLACK);
}

static const char *DiagResultStr(ESP32_Result result)
{
    switch(result)
    {
        case ESP32_RESULT_OK:       return "OK";
        case ESP32_RESULT_ERROR:    return "ERR";   /* 收到 ERROR，命令被拒 */
        case ESP32_RESULT_TIMEOUT:  return "TOF";   /* 超时，可能一个字节都没回 */
        case ESP32_RESULT_OVERFLOW: return "OVF";   /* 响应超过 512 字节缓冲 */
        default:                    return "INV";
    }
}

/* 取 tag 之后、遇到分隔符为止的一小段文本，例如 "AT version:2.4.0.0(...)" */
static void DiagCopyToken(const char *resp, const char *tag, char *dst, uint8_t max)
{
    const char *p = strstr(resp, tag);
    uint8_t i = 0;

    dst[0] = '\0';

    if(p == 0 || max < 2)
    {
        return;
    }

    p += strlen(tag);

    while(*p == ':' || *p == ' ')
    {
        p++;
    }

    while(*p != '\0' && *p != '\r' && *p != '\n' &&
          *p != '(' && *p != ',' && i < (uint8_t)(max - 1))
    {
        dst[i++] = *p++;
    }

    dst[i] = '\0';
}

/* 取 tag 后面第一个引号里的内容，例如 +CIFSR:STAIP,"192.168.1.7" */
static void DiagCopyQuoted(const char *resp, const char *tag, char *dst, uint8_t max)
{
    const char *p = strstr(resp, tag);
    uint8_t i = 0;

    dst[0] = '\0';

    if(p == 0 || max < 2)
    {
        return;
    }

    p += strlen(tag);

    while(*p != '\0' && *p != '"')
    {
        p++;
    }

    if(*p == '"')
    {
        p++;
    }

    while(*p != '\0' && *p != '"' && i < (uint8_t)(max - 1))
    {
        dst[i++] = *p++;
    }

    dst[i] = '\0';
}

/*
 * 从 "+CIPSNTPTIME:Thu Nov 26 21:30:00 2026" 里取出 "21:30:00"
 * 跳掉 星期 月份 日 三个空白分隔的字段。
 */
static void DiagCopyClock(const char *resp, char *dst, uint8_t max)
{
    const char *p = strstr(resp, "+CIPSNTPTIME:");
    uint8_t i = 0;
    uint8_t spaces = 0;

    dst[0] = '\0';

    if(p == 0 || max < 2)
    {
        return;
    }

    p += strlen("+CIPSNTPTIME:");

    while(*p != '\0' && spaces < 3)
    {
        if(*p == ' ')
        {
            spaces++;
        }

        p++;
    }

    while(*p != '\0' && *p != '\r' && *p != '\n' && i < (uint8_t)(max - 1))
    {
        dst[i++] = *p++;
    }

    dst[i] = '\0';
}

/* 关键字存在则返回 1（用于判断 +CIPRECVTYPE / +CIPSSLSIZE 这类回报） */
static uint8_t DiagHas(const char *resp, const char *tag)
{
    return (strstr(resp, tag) != 0) ? 1 : 0;
}

/*
 * 按 16 字符自动换行地画一段长文本（JSON 是一整行，按行拆的写法会截断）
 */
static void DiagWrapText(const char *text, uint8_t row, uint8_t rows)
{
    char buf[17];
    uint8_t n;
    uint8_t i;

    if(text == 0)
    {
        return;
    }

    for(n = 0; n < rows; n++)
    {
        i = 0;

        while(i < 16 && *text != '\0' && *text != '\r' && *text != '\n')
        {
            buf[i++] = *text++;
        }

        while(*text == '\r' || *text == '\n')
        {
            text++;
        }

        buf[i] = '\0';

        DiagRow((uint8_t)(row + n), buf, WHITE);

        if(i == 0)
        {
            break;
        }
    }
}

/*
 * 第二页：HTTP 收包自检。
 *   R  = 串口收到的原始字节数（含 +IPD 帧头）
 *   C  = 剥掉帧头后的 HTTP 文本长度
 *   CL = 服务端声明的 Content-Length
 *   GZ = 1 表示响应体是 gzip（和风固定如此），0 表示明文
 *   IN = 压缩体字节数，OUT = 解压后字节数，IE 非 0 表示解压失败
 *   TR = 正文没拿满，OV = 串口溢出增量，NP = 控制字符数
 *   下面 5 行是解压后的 JSON 开头
 */
static void DiagProbePage(void)
{
    char line[24];
    HTTP_Diag *d = HTTP_GetDiag();
    const char *body = diag_body;

    st7735s_Clear(BLACK);
    DiagRow(0, "2.HTTP", WHITE);

    sprintf(line, "R:%u C:%u", (unsigned)d->raw_bytes, (unsigned)d->clean_bytes);
    DiagRow(1, line, d->salvaged ? YELLOW : ((d->clean_bytes > 0) ? GREEN : RED));

    sprintf(line, "CL:%u GZ:%u", (unsigned)d->content_len, (unsigned)d->encoding);
    DiagRow(2, line, WHITE);

    sprintf(line, "IN:%u OUT:%u", (unsigned)d->packed_len, (unsigned)d->plain_len);
    DiagRow(3, line, (d->inflate_err == 0) ? GREEN : RED);

    sprintf(line, "TR:%u OV:%u N:%u",
            (unsigned)d->truncated, (unsigned)d->rx_overflow, (unsigned)d->nonprint);
    DiagRow(4, line, d->truncated ? RED : WHITE);

    if(d->inflate_err != 0)
    {
        sprintf(line, "IE:%u", (unsigned)d->inflate_err);
        DiagRow(5, line, RED);
        return;
    }

    if(body != 0 && body[0] != '\0')
    {
        /* 解压出来的 JSON，直接看开头就知道解析器为什么不认 */
        DiagWrapText(body, 5, 5);
    }
    else
    {
        DiagRow(5, "NO BODY", RED);
    }
}

void NetDiag_Run(void)
{
    char line[24];
    char value[16];
    ESP32_Result result;
    uint8_t err_line8 = 0;

    st7735s_Clear(BLACK);

    /* ---------- 1. 链路 ---------- */
    result = ESP32_SendCommand("AT", 2000);

    sprintf(line, "1.AT:%s", DiagResultStr(result));
    DiagRow(0, line, (result == ESP32_RESULT_OK) ? GREEN : RED);

    /* 链路不通时后面全是无意义的，直接给出提示 */
    if(result != ESP32_RESULT_OK)
    {
        DiagRow(2, "NO LINK", RED);
        DiagRow(3, "PA2->G6 PA3<-G7", WHITE);
        DiagRow(4, "GND-GND", WHITE);
        DiagRow(6, "RXOVF:", WHITE);
        sprintf(line, "   %lu", (unsigned long)USART2_GetRxOverflowCount());
        DiagRow(7, line, WHITE);
        return;
    }

    /* ---------- 2. AT 固件版本 ---------- */
    result = ESP32_SendCommand("AT+GMR", 3000);
    DiagCopyToken(ESP32_GetLastResponse(), "AT version", value, sizeof(value));
    sprintf(line, "2.FW:%s", value[0] ? value : "?");
    DiagRow(1, line, WHITE);

    /* ---------- 3. Wi-Fi 模式 ---------- */
    result = ESP32_SendCommand("AT+CWMODE?", 2000);
    DiagCopyToken(ESP32_GetLastResponse(), "+CWMODE:", value, sizeof(value));
    sprintf(line, "3.MODE:%s", value[0] ? value : "?");
    DiagRow(2, line, WHITE);

    /* ---------- 4. Wi-Fi 是否已连接 ---------- */
    result = ESP32_SendCommand("AT+CWJAP?", 3000);
    sprintf(line, "4.WIFI:%s", (result == ESP32_RESULT_OK && DiagHas(ESP32_GetLastResponse(), "+CWJAP:")) ? "Y" : "N");
    DiagRow(3, line, (line[7] == 'Y') ? GREEN : RED);

    /* ---------- 5. IP ---------- */
    result = ESP32_SendCommand("AT+CIFSR", 3000);
    DiagCopyQuoted(ESP32_GetLastResponse(), "+CIFSR:STAIP", value, sizeof(value));
    sprintf(line, "5.IP:%s", value[0] ? value : "?");
    DiagRow(4, line, WHITE);

    /* ---------- 6. 被动接收能力（HTTP 大响应必需） ---------- */
    result = ESP32_SendCommand("AT+CIPRECVTYPE?", 2000);
    sprintf(line, "6.RCVT:%s", DiagHas(ESP32_GetLastResponse(), "+CIPRECVTYPE:") ? "Y" : "N");
    DiagRow(5, line, (line[7] == 'Y') ? GREEN : RED);

    /* ---------- 7. TLS 能力（和风天气 HTTPS 必需） ---------- */
    result = ESP32_SendCommand("AT+CIPSSLSIZE?", 2000);
    DiagCopyToken(ESP32_GetLastResponse(), "+CIPSSLSIZE:", value, sizeof(value));
    sprintf(line, "7.SSL:%s", DiagHas(ESP32_GetLastResponse(), "+CIPSSLSIZE:") ? value : "N");
    DiagRow(6, line, DiagHas(ESP32_GetLastResponse(), "+CIPSSLSIZE:") ? GREEN : RED);

    /* ---------- 8. 模块时间（顺带确认时区） ---------- */
    ESP32_ConfigNTP();
    result = ESP32_SendCommand("AT+CIPSNTPTIME?", 3000);
    DiagCopyClock(ESP32_GetLastResponse(), value, sizeof(value));
    sprintf(line, "8.NTP:%s", value[0] ? value : "?");
    DiagRow(7, line, WHITE);

    /* ---------- 9~10. 真实 HTTPS 请求和风天气 ---------- */
    {
        HTTP_Result http_result;
        int status = -1;
        uint16_t body_len = 0;
        char temp[12];
        char hum[12];
        char icon[12];

        temp[0] = '\0';
        hum[0] = '\0';
        icon[0] = '\0';

        http_result = HTTP_Get(QWEATHER_HOST,
                               QWEATHER_PORT,
                               1,
                               QWEATHER_PATH_NOW,
                               diag_body,
                               sizeof(diag_body),
                               &body_len,
                               &status);

        if(http_result == HTTP_RESULT_OK)
        {
            Json_GetString(diag_body, "temp", temp, sizeof(temp));
            Json_GetString(diag_body, "humidity", hum, sizeof(hum));
            Json_GetString(diag_body, "icon", icon, sizeof(icon));

            sprintf(line, "9.H:%d", status);
            DiagRow(8, line, (status == 200) ? GREEN : RED);

            if(temp[0] != '\0')
            {
                /* 例：10.3C 98% #501 —— 温度 / 湿度 / 天气图标编号 */
                sprintf(line, "10.%sC %s%% #%s", temp, hum, icon);
            }
            else
            {
                /* B:<正文字节数>/<串口原始字节数>，用来判断是收得少还是解析丢 */
                sprintf(line, "10.B%u/%u",
                        (unsigned)body_len,
                        (unsigned)HTTP_GetDiag()->raw_bytes);
            }

            DiagRow(9, line, (temp[0] != '\0') ? GREEN : WHITE);

            if(status != 200 || temp[0] == '\0')
            {
                err_line8 = 1;
            }
        }
        else
        {
            sprintf(line, "9.H:%s", HTTP_ResultStr(http_result));
            DiagRow(8, line, RED);

            sprintf(line, "10.LEN:%u", (unsigned)body_len);
            DiagRow(9, line, RED);

            err_line8 = 1;
        }
    }

    /*
     * 天气没拿到时，短暂停留后切到第二页 HTTP 自检，
     * 显示实际生效的接收模式、+IPD 字节数和响应的开头。
     */
    if(err_line8 != 0)
    {
        cpu_delay_ms(300);
        DiagProbePage();
    }
}

#endif /* NET_DIAG_ENABLE */
