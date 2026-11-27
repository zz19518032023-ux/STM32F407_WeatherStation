#ifndef __ESP32_HTTP_H__
#define __ESP32_HTTP_H__

#include <stdint.h>

typedef enum
{
    HTTP_RESULT_OK = 0,
    HTTP_RESULT_CONNECT,      /* CIPSTART 失败：域名解析 / 网络不通 / TLS 握手失败 */
    HTTP_RESULT_SEND,         /* CIPSEND 失败：没等到 '>' 或 SEND OK */
    HTTP_RESULT_RECV,         /* CIPRECVDATA 失败或被对端关闭 */
    HTTP_RESULT_NO_BODY,      /* 收到了数据，但找不到 HTTP 头体分隔符 */
    HTTP_RESULT_INFLATE       /* 正文是 gzip/deflate，但解压失败或编码不支持 */
} HTTP_Result;

/*
 * 通过 ESP32-AT 发起一次 HTTP/HTTPS GET，只把响应体拷到 body。
 *
 * host        : 域名，例如 "me33jtht5a.re.qweatherapi.com"
 * port        : 80 或 443
 * use_ssl     : 1 走 TLS（AT+CIPSTART="SSL"），0 走明文
 * path        : 请求路径，含查询串，例如 "/v7/weather/now?location=...&key=..."
 * body        : 输出缓冲，调用方保证至少 body_size 字节
 * body_len    : 返回实际写入的字节数（不含结尾 '\0'）
 * status_code : 返回 HTTP 状态码，失败时置 -1，可为 NULL
 */
HTTP_Result HTTP_Get(const char *host,
                     uint16_t port,
                     uint8_t use_ssl,
                     const char *path,
                     char *body,
                     uint16_t body_size,
                     uint16_t *body_len,
                     int *status_code);

/* 结果码转短字符串，方便直接画在屏上 */
const char *HTTP_ResultStr(HTTP_Result result);

/*
 * 收数据过程的诊断信息，供诊断页显示。
 * 用来区分「模块推了 +IPD 我没取到」和「对端根本没回数据」。
 */
typedef struct
{
    uint8_t  recv_mode;      /* 0=主动(+IPD)，1=被动(CIPRECVDATA) */
    uint8_t  saw_ipd;        /* 流里是否出现过 +IPD 帧头 */
    uint8_t  recvdata_ok;    /* CIPRECVDATA 是否成功取到过数据 */
    uint8_t  chunked;        /* 响应是否为 chunked 编码 */
    uint8_t  ipd_frames;     /* 剥离掉的 +IPD 帧头个数（判断是否被分包） */
    uint8_t  truncated;      /* 正文没拿满 Content-Length */
    uint8_t  salvaged;       /* 正文走的是 {"code" 兜底捞回 */
    uint16_t nonprint;       /* 正文/头部里出现的控制字符数（0x00 之类，能证明是二进制） */
    uint16_t raw_bytes;      /* 串口原始流字节数（含 +IPD 头） */
    uint16_t clean_bytes;    /* 剥掉 +IPD 头后的 HTTP 文本字节数 */
    uint16_t content_len;    /* 解析到的 Content-Length，0 表示没有 */
    uint16_t rx_overflow;    /* 接收期间的串口溢出增量 */
    uint8_t  encoding;       /* 0=明文 1=gzip 2=deflate 3=其它（br 等不支持） */
    uint16_t packed_len;     /* 压缩体字节数（解压前） */
    uint16_t plain_len;      /* 解压后字节数 */
    uint16_t inflate_err;    /* 解压失败时的错误码，0 表示成功 */
} HTTP_Diag;

HTTP_Diag *HTTP_GetDiag(void);

/* 最近一次请求的原始串口流（含 +IPD 帧头），只读，供诊断页显示 */
const char *HTTP_GetRaw(void);

/* 剥掉 +IPD 帧头后的 HTTP 文本（状态行 + 头 + 正文） */
const char *HTTP_GetClean(void);

#endif
