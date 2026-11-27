#ifndef __INFLATE_H
#define __INFLATE_H

#include <stdint.h>

/*
 * 极简解压（DEFLATE / gzip）
 *
 * 为什么需要它：
 *   和风天气的 CDN 对 /v7/weather/now 一律返回 Content-Encoding: gzip
 *   （实测即使请求头带 Accept-Encoding: identity 也一样压缩），
 *   所以 STM32 收到的 310 字节正文是二进制压缩数据，不是 JSON。
 *   板子上必须自己解压才能解析。
 *
 * 特点：
 *   - 只用输出缓冲区本身当滑动窗口（DEFLATE 的回溯距离不可能超过
 *     已解出的字节数），因此不需要 32 KB 的 ring buffer；
 *   - 覆盖 stored / 固定 Huffman / 动态 Huffman 三种块类型；
 *   - 大约 2 KB 代码、约 1.1 KB 静态 RAM。
 *
 * 返回值：解压出的字节数（>0）；失败时返回负值，绝对值即错误码。
 */

/* 自动识别 gzip / zlib / 裸 deflate 并解压 */
int Inflate_Unpack(const uint8_t *src, uint16_t src_len, char *dst, uint16_t dst_max);

/* 裸 deflate 流 */
int Inflate_Raw(const uint8_t *src, uint16_t src_len, char *dst, uint16_t dst_max);

#endif
