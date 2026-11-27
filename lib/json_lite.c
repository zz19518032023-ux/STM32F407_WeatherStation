#include "json_lite.h"

#include <string.h>

/*
 * 把 key 包成带引号的形式去找，避免 "temp" 误命中 "updateTime" 这类字段。
 * key 最长 20 字符，够用。
 */
static const char *Json_FindKey(const char *json, const char *key, char *pattern, uint16_t pattern_size)
{
    const char *p;
    uint16_t i = 0;

    if(json == 0 || key == 0 || pattern_size < 6)
    {
        return 0;
    }

    pattern[i++] = '"';

    while(*key != '\0' && i < (uint16_t)(pattern_size - 3))
    {
        pattern[i++] = *key++;
    }

    pattern[i++] = '"';
    pattern[i] = '\0';

    p = strstr(json, pattern);

    if(p == 0)
    {
        return 0;
    }

    p += i;

    /* 跳过冒号和空白 */
    while(*p == ':' || *p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
    {
        p++;
    }

    return p;
}

uint8_t Json_GetString(const char *json, const char *key, char *out, uint16_t out_size)
{
    char pattern[26];
    const char *p;
    uint16_t i = 0;

    if(out == 0 || out_size < 2)
    {
        return 0;
    }

    out[0] = '\0';

    p = Json_FindKey(json, key, pattern, sizeof(pattern));

    if(p == 0)
    {
        return 0;
    }

    if(*p == '"')
    {
        p++;

        while(*p != '\0' && *p != '"' && i < (uint16_t)(out_size - 1))
        {
            /* 只还原最常用的两个转义，够天气数据用 */
            if(*p == '\\' && (*(p + 1) == '"' || *(p + 1) == '\\'))
            {
                p++;
            }

            out[i++] = *p++;
        }
    }
    else
    {
        while(*p != '\0' && *p != ',' && *p != '}' && *p != ']' &&
              *p != ' ' && *p != '\r' && *p != '\n' && i < (uint16_t)(out_size - 1))
        {
            out[i++] = *p++;
        }
    }

    out[i] = '\0';

    return (i > 0) ? 1 : 0;
}

int32_t Json_GetInt(const char *json, const char *key, int32_t def)
{
    char text[16];
    int32_t value = 0;
    int8_t sign = 1;
    uint8_t i = 0;

    if(!Json_GetString(json, key, text, sizeof(text)))
    {
        return def;
    }

    if(text[0] == '-')
    {
        sign = -1;
        i = 1;
    }

    if(text[i] < '0' || text[i] > '9')
    {
        return def;
    }

    while(text[i] >= '0' && text[i] <= '9')
    {
        value = value * 10 + (int32_t)(text[i] - '0');
        i++;
    }

    return value * sign;
}
