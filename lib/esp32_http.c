/*
 * 基于 ESP32-AT 的 HTTP/HTTPS 客户端
 *
 * 与 esp32.c 的分工：
 *   esp32.c      —— 短命令收发（AT / CWJAP / CIPSNTPTIME 等），响应 < 512 字节
 *   本文件        —— 长数据收发（HTTP 响应可能上千字节，不能整段塞进 esp32_response）
 *
 * 收包策略（重要）：
 *   不再依赖 "+IPD,<len>:" 里的长度字段去切分数据。
 *   早期版本按长度解析，一旦模块把响应拆成多帧、或帧边界正好落在
 *   HTTP 头部结尾，长度算错就会把后面的正文整段丢掉（实测只剩 3 字节）。
 *   现在的做法是「先全收、再清洗」：
 *     1. 连续读串口，直到出现 1 秒静默或超时，原样存进 http_raw；
 *     2. 从流里找到 "HTTP/" 起点，把混在里面的 "+IPD,<id>,<len>:" 头剥掉，
 *        得到干净的 HTTP 文本 http_clean；
 *     3. 按 Content-Length 切正文，没有这个头就按 chunked 解码。
 *   这样无论模块怎么分包，正文都不会少字节。
 */
#include "esp32_http.h"
#include "esp32.h"

/* 由 main.c 提供、esp32.c 里有弱默认实现：阻塞期间扫描按键/刷新界面 */
void App_BlockingHook(void);
#include "inflate.h"
#include "usart2.h"
#include "cpu_tick.h"

#include <stdio.h>
#include <string.h>

/* 原始流缓冲（含 +IPD 头）与清洗后的 HTTP 文本缓冲 */
#define HTTP_RAW_SIZE        2000u
#define HTTP_CHUNK_SIZE      128u

/* 压缩正文单独放一块，解压时不能和输出缓冲重叠 */
#define HTTP_GZ_SIZE         900u

#define HTTP_CONNECT_TIMEOUT 20000u   /* TLS 握手在 C3 上可能 5~10 秒 */
#define HTTP_SEND_TIMEOUT    5000u
#define HTTP_RECV_TIMEOUT    6000u
#define HTTP_CMD_TIMEOUT     3000u
#define HTTP_TOTAL_RECV_TIMEOUT 15000u  /* 整个接收阶段的上限 */
#define HTTP_SILENCE_MS      1000u      /* 连续 1 秒没有新字节，认为数据收完 */

static char http_raw[HTTP_RAW_SIZE];
static char http_clean[HTTP_RAW_SIZE];
static char http_req[320];
static uint8_t http_gz[HTTP_GZ_SIZE];

static HTTP_Diag http_diag;

HTTP_Diag *HTTP_GetDiag(void)
{
    return &http_diag;
}

const char *HTTP_GetRaw(void)
{
    return http_raw;
}

const char *HTTP_GetClean(void)
{
    return http_clean;
}

const char *HTTP_ResultStr(HTTP_Result result)
{
    switch(result)
    {
        case HTTP_RESULT_OK:        return "OK";
        case HTTP_RESULT_CONNECT:   return "CNT";
        case HTTP_RESULT_SEND:      return "SND";
        case HTTP_RESULT_RECV:      return "RCV";
        case HTTP_RESULT_NO_BODY:   return "BDY";
        case HTTP_RESULT_INFLATE:   return "GZ";
        default:                    return "ERR";
    }
}

/* 清空串口接收缓冲，丢掉上一条命令的残留回显 */
static void HttpFlushRx(void)
{
    uint8_t data;

    while(USART2_ReadByte(&data))
    {
    }
}

/* 读一个字节，超时返回 0 */
static uint8_t HttpReadByte(uint8_t *data, uint32_t timeout_ms)
{
    uint32_t start = (uint32_t)cpu_get_ms();
    uint32_t next_hook = start;

    while((uint32_t)cpu_get_ms() - start < timeout_ms)
    {
        if(USART2_ReadByte(data))
        {
            return 1;
        }

        /*
         * 等数据期间每 20ms 让上层扫一次按键、刷一下屏。
         * TLS 握手与服务器响应可能几秒没有字节，不这么做界面会整段卡死。
         */
        if((uint32_t)cpu_get_ms() >= next_hook)
        {
            next_hook = (uint32_t)cpu_get_ms() + 20u;

            App_BlockingHook();
        }
    }

    return 0;
}

/*
 * 逐字节匹配一个字符串 token。
 * 用「当前字符 == token[0] 就置 1」的简化匹配，
 * 对 ">"、"SEND OK" 这类短 token 足够。
 */
static uint8_t HttpExpect(const char *token, uint32_t timeout_ms)
{
    uint8_t data;
    uint8_t index = 0;
    uint8_t length = (uint8_t)strlen(token);
    uint32_t start = (uint32_t)cpu_get_ms();
    uint32_t next_hook = start;

    if(length == 0)
    {
        return 1;
    }

    while((uint32_t)cpu_get_ms() - start < timeout_ms)
    {
        if(!USART2_ReadByte(&data))
        {
            /*
             * 空转期间也要把控制权借出去：扫键、刷屏、喂狗。
             * 这个 token 最长要等 6 秒（+CIPRECVDATA），
             * 不调钩子界面会整段冻住，看门狗也会被误触发。
             */
            if((uint32_t)cpu_get_ms() >= next_hook)
            {
                next_hook = (uint32_t)cpu_get_ms() + 20u;

                App_BlockingHook();
            }

            continue;
        }

        if(data == (uint8_t)token[index])
        {
            index++;

            if(index >= length)
            {
                return 1;
            }
        }
        else
        {
            index = (data == (uint8_t)token[0]) ? 1u : 0u;
        }
    }

    return 0;
}

/*
 * 发送一次 CIPSEND。
 * AT+CIPSEND=<len> 的应答是 "OK" 后紧跟 "> " 提示符，
 * 所以不能复用 ESP32_SendCommand（它只等 OK，不等提示符）。
 */
static uint8_t HttpSendPayload(const char *data, uint16_t length)
{
    char cmd[24];

    sprintf(cmd, "AT+CIPSEND=%u", (unsigned)length);

    HttpFlushRx();
    USART2_SendString(cmd);
    USART2_SendString("\r\n");

    if(!HttpExpect(">", HTTP_SEND_TIMEOUT))
    {
        return 0;
    }

    USART2_SendData((const uint8_t *)data, length);

    if(!HttpExpect("SEND OK", HTTP_SEND_TIMEOUT))
    {
        return 0;
    }

    return 1;
}

/*
 * 被动接收模式下取一片数据（只在主动模式收不到数据时兜底使用）。
 * 返回实际字节数；返回 -1 表示本次取不到。
 */
static int16_t HttpRecvChunk(char *dest, uint16_t max)
{
    char cmd[24];
    uint8_t data;
    uint16_t declared = 0;
    uint16_t got = 0;

    sprintf(cmd, "AT+CIPRECVDATA=%u", (unsigned)max);

    HttpFlushRx();
    USART2_SendString(cmd);
    USART2_SendString("\r\n");

    if(!HttpExpect("+CIPRECVDATA:", HTTP_RECV_TIMEOUT))
    {
        /* 连接已关闭时模块只回 OK 或 ERROR，不再带 +CIPRECVDATA */
        return -1;
    }

    /* 读声明长度，直到遇到 ','（有数据）或其它字符（长度为 0） */
    while(1)
    {
        if(!HttpReadByte(&data, 2000))
        {
            return -1;
        }

        if(data >= '0' && data <= '9')
        {
            declared = (uint16_t)(declared * 10u + (uint16_t)(data - '0'));
        }
        else
        {
            break;
        }
    }

    if(data == ',' && declared > 0)
    {
        while(got < declared && got < max)
        {
            if(!HttpReadByte(&data, HTTP_RECV_TIMEOUT))
            {
                break;
            }

            dest[got++] = (char)data;
        }
    }

    /* 吃掉尾部 OK，保持命令同步 */
    HttpExpect("OK", 2000);

    return (int16_t)got;
}

/*
 * 连续收取串口流，直到出现 silence_ms 的静默、缓冲满或总超时。
 * 不解析任何帧结构，纯字节搬运。
 */
static uint16_t HttpCollect(char *dest, uint16_t max, uint8_t *saw_closed)
{
    uint32_t start = (uint32_t)cpu_get_ms();
    uint16_t n = 0;
    uint8_t ch;

    *saw_closed = 0;

    while(n < (uint16_t)(max - 1))
    {
        if((uint32_t)cpu_get_ms() - start > HTTP_TOTAL_RECV_TIMEOUT)
        {
            break;
        }

        if(!HttpReadByte(&ch, HTTP_SILENCE_MS))
        {
            break;      /* 静默 = 数据已经收完 */
        }

        dest[n++] = (char)ch;

        /* 连接已关闭，后面不会再有数据，不必再等静默 */
        if(n >= 8 && memcmp(&dest[n - 8], "\r\nCLOSED", 8) == 0)
        {
            *saw_closed = 1;
            break;
        }
    }

    dest[n] = '\0';

    return n;
}

/*
 * 把原始流清洗成纯 HTTP 文本：
 *   1. 前面可能有 "\r\nRecv ... bytes\r\n"、"SEND OK\r\n" 之类的杂音，对齐到 "HTTP/"；
 *   2. 中间夹着的 "+IPD,<len>:" / "+IPD,<id>,<len>:" 帧头全部剥掉。
 * 返回清洗后的长度；找不到 "HTTP/" 返回 0。
 */
static uint16_t HttpCleanStream(const char *src, uint16_t src_len,
                                char *dst, uint16_t dst_max)
{
    uint16_t i = 0;
    uint16_t o = 0;

    while((uint16_t)(i + 5) <= src_len)
    {
        if(src[i] == 'H' && src[i + 1] == 'T' && src[i + 2] == 'T' &&
           src[i + 3] == 'P' && src[i + 4] == '/')
        {
            break;
        }

        i++;
    }

    if((uint16_t)(i + 5) > src_len)
    {
        dst[0] = '\0';
        return 0;
    }

    while(i < src_len && o < (uint16_t)(dst_max - 1))
    {
        if(src[i] == '+' && (uint16_t)(i + 5) <= src_len &&
           strncmp(&src[i], "+IPD,", 5) == 0)
        {
            /*
             * 只往前走最多 12 个字符找 ':'。
             * 这是刻意的防护：万一正文里出现 "+IPD," 这样的巧合，
             * 无上限地往前找冒号会把整段正文吃掉（曾经因此只剩 3 字节）。
             * 找不到冒号就当作普通字符拷贝。
             */
            uint16_t j = (uint16_t)(i + 5);

            while(j < src_len && src[j] != ':' && (uint16_t)(j - i) < 12u)
            {
                j++;
            }

            if(j < src_len && src[j] == ':')
            {
                http_diag.saw_ipd = 1;

                if(http_diag.ipd_frames < 255)
                {
                    http_diag.ipd_frames++;
                }

                i = (uint16_t)(j + 1);
                continue;
            }
        }

        dst[o] = src[i];

        /* 统计控制字符：正文里混进 0x00 会让所有字符串函数提前收尾 */
        if((uint8_t)src[i] < 0x20 && src[i] != '\r' && src[i] != '\n')
        {
            if(http_diag.nonprint < 0xFFFF)
            {
                http_diag.nonprint++;
            }
        }

        o++;
        i++;
    }

    dst[o] = '\0';

    return o;
}

/*
 * 判断响应体的编码方式。
 * 和风的 CDN 对 /v7/weather/now 一律回 Content-Encoding: gzip，
 * 即使用请求头声明 Accept-Encoding: identity 也一样（实测），
 * 所以这里必须按实际响应头来处理，不能假设拿到的是明文 JSON。
 *
 * 返回 0=明文 1=gzip 2=deflate 3=其它（br 等，板子上不支持）
 */
static uint8_t HttpDetectEncoding(const char *http_text)
{
    const char *p = strstr(http_text, "ontent-Encoding");

    if(p == 0)
    {
        return 0;
    }

    p += 15;    /* 跳过 "ontent-Encoding" */

    while(*p == ' ' || *p == ':' || *p == '\t')
    {
        p++;
    }

    if(strncmp(p, "gzip", 4) == 0)
    {
        return 1;
    }

    if(strncmp(p, "deflate", 7) == 0)
    {
        return 2;
    }

    if(strncmp(p, "identity", 8) == 0)
    {
        return 0;
    }

    return 3;
}

/*
 * 从响应头里读 Content-Length。
 * 返回 -1 表示没有这个头（可能是 chunked，也可能还没收到头）。
 */
static int32_t HttpParseContentLength(const char *raw)
{
    const char *p = strstr(raw, "Content-Length:");
    int32_t value = 0;
    uint8_t digits = 0;

    if(p == 0)
    {
        p = strstr(raw, "content-length:");
    }

    if(p == 0)
    {
        return -1;
    }

    p += 15;   /* strlen("Content-Length:") */

    while(*p == ' ')
    {
        p++;
    }

    while(*p >= '0' && *p <= '9')
    {
        value = value * 10 + (int32_t)(*p - '0');
        p++;
        digits++;
    }

    return (digits > 0) ? value : -1;
}

/*
 * chunked 解码：把 "<hex len>\r\n<data>\r\n...0\r\n\r\n" 还原成纯正文。
 * 返回写入 dst 的字节数。
 */
static uint16_t HttpDechunk(const char *src, char *dst, uint16_t dst_max)
{
    uint16_t i = 0;
    uint16_t o = 0;

    while(src[i] != '\0' && o < (uint16_t)(dst_max - 1))
    {
        int32_t size = 0;
        uint8_t digits = 0;
        int v;

        while(1)
        {
            char c = src[i];

            if(c >= '0' && c <= '9')
            {
                v = c - '0';
            }
            else if(c >= 'a' && c <= 'f')
            {
                v = c - 'a' + 10;
            }
            else if(c >= 'A' && c <= 'F')
            {
                v = c - 'A' + 10;
            }
            else
            {
                break;
            }

            size = size * 16 + v;
            digits++;
            i++;
        }

        if(digits == 0)
        {
            break;      /* 不是块长度，说明数据已经结束 */
        }

        /* 跳过块长度行剩余部分（扩展参数）与 CRLF */
        while(src[i] != '\0' && src[i] != '\n')
        {
            i++;
        }

        if(src[i] == '\n')
        {
            i++;
        }

        if(size <= 0)
        {
            break;      /* 结束块 */
        }

        while(size > 0 && src[i] != '\0' && o < (uint16_t)(dst_max - 1))
        {
            dst[o++] = src[i++];
            size--;
        }

        /* 吃掉块尾 CRLF */
        while(src[i] != '\0' && src[i] != '\n')
        {
            i++;
        }

        if(src[i] == '\n')
        {
            i++;
        }
    }

    dst[o] = '\0';

    return o;
}

/*
 * 兜底：极端情况下（正文里混进 0x00、头体分隔符判断错、分块编码没识别出来）
 * 正文切分可能只切出几个字符。此时直接在整段 HTTP 文本里找和风返回的
 * JSON 起点 {"code"，截到最后一个 '}'，把数据捞回来。
 * 返回捞到的长度，0 表示没找到。
 */
static uint16_t HttpSalvageJson(const char *clean, char *dst, uint16_t dst_max)
{
    const char *start = strstr(clean, "{\"code\"");
    const char *p;
    uint16_t end = 0;
    uint16_t o = 0;

    if(start == 0)
    {
        return 0;
    }

    for(p = start; *p != '\0'; p++)
    {
        if(*p == '}')
        {
            end = (uint16_t)((p - start) + 1);
        }
    }

    if(end == 0)
    {
        return 0;
    }

    for(o = 0; o < end && o < (uint16_t)(dst_max - 1); o++)
    {
        dst[o] = start[o];
    }

    dst[o] = '\0';

    return o;
}

HTTP_Result HTTP_Get(const char *host,
                     uint16_t port,
                     uint8_t use_ssl,
                     const char *path,
                     char *body,
                     uint16_t body_size,
                     uint16_t *body_len,
                     int *status_code)
{
    char cmd[96];
    uint16_t raw_len = 0;
    uint16_t clean_len = 0;
    uint16_t i;
    char *body_start;
    int32_t content_len = -1;
    uint8_t chunked = 0;
    uint8_t encoding = 0;

    if(body != 0 && body_size > 0)
    {
        body[0] = '\0';
    }

    if(body_len != 0)
    {
        *body_len = 0;
    }

    if(status_code != 0)
    {
        *status_code = -1;
    }

    if(host == 0 || path == 0 || body == 0 || body_size < 2)
    {
        return HTTP_RESULT_CONNECT;
    }

    /* 1. 单连接模式 + 主动接收（+IPD 推流），顺手关掉上一次可能残留的连接 */
    memset(&http_diag, 0, sizeof(http_diag));

    ESP32_SendCommand("AT+CIPCLOSE", 2000);
    ESP32_SendCommand("AT+CIPMUX=0", 2000);

    if(ESP32_SendCommand("AT+CIPRECVTYPE=0", 2000) == ESP32_RESULT_OK)
    {
        http_diag.recv_mode = 0;
    }
    else
    {
        ESP32_SendCommand("AT+CIPRECVTYPE=0,0", 2000);
        http_diag.recv_mode = 1;
        ESP32_SendCommand("AT+CIPRECVTYPE=1", 2000);
    }

    if(use_ssl)
    {
        /* 给 TLS 预留足够缓冲，失败也无所谓（部分版本不支持） */
        ESP32_SendCommand("AT+CIPSSLSIZE=4096", 2000);
    }

    /* 2. 建立连接 */
    sprintf(cmd, "AT+CIPSTART=\"%s\",\"%s\",%u",
            use_ssl ? "SSL" : "TCP", host, (unsigned)port);

    if(ESP32_SendCommand(cmd, HTTP_CONNECT_TIMEOUT) != ESP32_RESULT_OK)
    {
        ESP32_SendCommand("AT+CIPCLOSE", 2000);
        return HTTP_RESULT_CONNECT;
    }

    /* 3. 组 HTTP 请求并发送 */
    sprintf(http_req,
            "GET %s HTTP/1.1\r\n"
            "Host: %s\r\n"
            "Accept: */*\r\n"
            "Accept-Encoding: identity\r\n"
            "User-Agent: STM32F4\r\n"
            "Connection: close\r\n"
            "\r\n",
            path, host);

    if(!HttpSendPayload(http_req, (uint16_t)strlen(http_req)))
    {
        ESP32_SendCommand("AT+CIPCLOSE", 2000);
        return HTTP_RESULT_SEND;
    }

    /*
     * 4. 先全收，再清洗。
     *    主动模式直接收 +IPD 推流；一个字节都没收到时，
     *    说明模块其实在被动模式，再用 CIPRECVDATA 兜底取一次。
     */
    {
        uint32_t overflow_before = USART2_GetRxOverflowCount();
        uint8_t saw_closed = 0;

        raw_len = HttpCollect(http_raw, HTTP_RAW_SIZE, &saw_closed);

        if(raw_len == 0 && http_diag.recv_mode == 1)
        {
            uint16_t n = 0;
            int16_t chunk;

            while(n < (uint16_t)(HTTP_RAW_SIZE - 1))
            {
                chunk = HttpRecvChunk(&http_raw[n],
                                      (uint16_t)(HTTP_RAW_SIZE - 1 - n));

                if(chunk <= 0)
                {
                    break;
                }

                http_diag.recvdata_ok = 1;
                n = (uint16_t)(n + (uint16_t)chunk);
            }

            http_raw[n] = '\0';
            raw_len = n;
        }

        http_diag.raw_bytes = raw_len;

        clean_len = HttpCleanStream(http_raw, raw_len,
                                    http_clean, HTTP_RAW_SIZE);

        http_diag.clean_bytes = clean_len;

        /*
         * 万一清洗后还没到 "HTTP/"，说明流里根本没有 HTTP 响应
         * （例如模块只回了 CLOSED），把原始流给诊断页看。
         */
        if(clean_len == 0)
        {
            strncpy(http_clean, http_raw, HTTP_RAW_SIZE - 1);
            http_clean[HTTP_RAW_SIZE - 1] = '\0';
        }

        http_diag.rx_overflow =
            (uint16_t)(USART2_GetRxOverflowCount() - overflow_before);
    }

    ESP32_SendCommand("AT+CIPCLOSE", 2000);

    if(raw_len == 0 || clean_len == 0)
    {
        return HTTP_RESULT_RECV;
    }

    /* 5. 解析状态码与响应头 */
    if(status_code != 0)
    {
        char *space = strchr(http_clean, ' ');
        int code = -1;

        if(space != 0 && sscanf(space + 1, "%d", &code) == 1)
        {
            *status_code = code;
        }
    }

    body_start = strstr(http_clean, "\r\n\r\n");

    if(body_start == 0)
    {
        return HTTP_RESULT_NO_BODY;
    }

    body_start += 4;

    content_len = HttpParseContentLength(http_clean);

    http_diag.content_len = (content_len > 0) ? (uint16_t)content_len : 0;

    if(strstr(http_clean, "Transfer-Encoding: chunked") != 0 ||
       strstr(http_clean, "transfer-encoding: chunked") != 0)
    {
        chunked = 1;
    }

    http_diag.chunked = chunked;

    /* 正文是否少于 Content-Length 声明的长度（判断有没有被截断） */
    if(content_len > 0)
    {
        uint16_t body_offset = (uint16_t)(body_start - http_clean);
        uint16_t avail = (clean_len > body_offset) ?
                         (uint16_t)(clean_len - body_offset) : 0;

        if(avail < (uint16_t)content_len)
        {
            http_diag.truncated = 1;
        }
    }

    /*
     * 6. 切出正文。
     *    注意：正文可能是二进制（gzip），里面一定有 0x00，
     *    所以这里必须按 Content-Length 整段拷贝，不能用字符串函数判断结尾。
     */
    encoding = HttpDetectEncoding(http_clean);
    http_diag.encoding = encoding;

    if(encoding != 0)
    {
        uint16_t body_offset = (uint16_t)(body_start - http_clean);
        uint16_t avail = (clean_len > body_offset) ?
                         (uint16_t)(clean_len - body_offset) : 0;
        int plain;

        if(content_len > 0 && (uint16_t)content_len < avail)
        {
            avail = (uint16_t)content_len;
        }

        if(avail > (uint16_t)(HTTP_GZ_SIZE - 1u))
        {
            avail = (uint16_t)(HTTP_GZ_SIZE - 1u);
        }

        for(i = 0; i < avail; i++)
        {
            http_gz[i] = (uint8_t)body_start[i];
        }

        http_diag.packed_len = avail;

        plain = Inflate_Unpack(http_gz, avail, body, body_size);

        if(plain <= 0)
        {
            http_diag.inflate_err = (uint16_t)((plain < 0) ? -plain : 1);

            if(body_len != 0)
            {
                *body_len = 0;
            }

            return HTTP_RESULT_INFLATE;
        }

        i = (uint16_t)plain;
        http_diag.plain_len = i;
    }
    else if(chunked)
    {
        i = HttpDechunk(body_start, body, body_size);
    }
    else if(content_len > 0)
    {
        uint16_t body_offset = (uint16_t)(body_start - http_clean);
        uint16_t avail = (clean_len > body_offset) ?
                         (uint16_t)(clean_len - body_offset) : 0;
        uint16_t copy = (uint16_t)content_len;

        if(copy > avail)
        {
            copy = avail;
        }

        if(copy > (uint16_t)(body_size - 1))
        {
            copy = (uint16_t)(body_size - 1);
        }

        for(i = 0; i < copy; i++)
        {
            body[i] = body_start[i];
        }

        body[i] = '\0';
    }
    else
    {
        /*
         * 既没有 Content-Length 也不是 chunked：
         * 正文后面可能跟着 "\r\nOK" / "\r\nCLOSED"，按最后一个 '}' 截断。
         */
        uint16_t end = 0;
        uint16_t k = 0;

        while(body_start[k] != '\0' && k < (uint16_t)(body_size - 1))
        {
            body[k] = body_start[k];

            if(body_start[k] == '}')
            {
                end = (uint16_t)(k + 1);
            }

            k++;
        }

        if(end > 0)
        {
            k = end;
        }

        body[k] = '\0';
        i = k;
    }

    /* 切出来的正文异常短（<32 字节），尝试直接从 JSON 起点把数据捞回来 */
    if(i < 32 && encoding == 0)
    {
        uint16_t salvaged = HttpSalvageJson(http_clean, body, body_size);

        if(salvaged > i)
        {
            i = salvaged;
            http_diag.salvaged = 1;
        }
    }

    if(body_len != 0)
    {
        *body_len = i;
    }

    return (i > 0) ? HTTP_RESULT_OK : HTTP_RESULT_NO_BODY;
}
