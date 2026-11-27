#ifndef __JSON_LITE_H__
#define __JSON_LITE_H__

#include <stdint.h>

/*
 * 极简 JSON 取值：只按 "key" 找第一个匹配，不建语法树。
 * 适合和风天气这种结构固定、字段少、内存紧张的场合。
 * 不处理嵌套同名 key，也不做转义还原（只处理 \" 和 \\）。
 */

/* 取字符串或数字的原文。成功返回 1，失败返回 0 并置 out[0]='\0' */
uint8_t Json_GetString(const char *json, const char *key, char *out, uint16_t out_size);

/* 取整数。找不到时返回 def */
int32_t Json_GetInt(const char *json, const char *key, int32_t def);

#endif
