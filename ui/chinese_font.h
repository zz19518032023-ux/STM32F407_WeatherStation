
#ifndef __CHINESE_FONT_H__
#define __CHINESE_FONT_H__

#include <stdint.h>

/* 汉字数量：61 */
#define CHINESE_FONT_COUNT 61

/* 汉字索引 */
#define FONT_TIAN   0
#define FONT_QI     1
#define FONT_WEN    2
#define FONT_DU     3
#define FONT_SHI    4
#define FONT_SHI2   5
#define FONT_JIAN   6
#define FONT_RI     7
#define FONT_QI2    8
#define FONT_XING   9
#define FONT_QING   10
#define FONT_DUO    11
#define FONT_YUN    12
#define FONT_XIA    13
#define FONT_YU     14
#define FONT_WANG   15
#define FONT_LUO    16
#define FONT_YI     17
#define FONT_LIAN   18
#define FONT_JIE    19
#define FONT_WEI    20

/* 天气现象补字：阴、雪、有、雾、霾、雷 */
#define FONT_YIN    21
#define FONT_XUE    22
#define FONT_YOU    23
#define FONT_WU2    24
#define FONT_MAI    25
#define FONT_LEI    26

/* 多页面补字：钟、环、境、设、置、室、内、外、翻、页、长、按 */
#define FONT_ZHONG  27
#define FONT_HUAN   28
#define FONT_JING   29
#define FONT_SHE    30
#define FONT_ZHI    31
#define FONT_SHI3   32
#define FONT_NEI    33
#define FONT_WAI    34
#define FONT_FAN    35
#define FONT_YE     36
#define FONT_CHANG  37
#define FONT_AN     38

/* 界面美化补字：
 *   一二三四五六  —— 星期用中文显示（星期四）
 *   更新          —— 天气页的"更新 12:30"
 *   气象站        —— 开机画面标题
 *   启动中        —— 开机画面状态
 *   校            —— 校时
 *   舒适干燥潮闷热低 —— 环境页舒适度提示
 */
#define FONT_YI2    39
#define FONT_ER     40
#define FONT_SAN    41
#define FONT_SI     42
#define FONT_WU     43
#define FONT_LIU    44
#define FONT_GENG   45
#define FONT_XIN    46
#define FONT_XIANG  47
#define FONT_ZHAN   48
#define FONT_QI3    49
#define FONT_DONG   50
#define FONT_ZHONG2 51
#define FONT_JIAO   52
#define FONT_SHU    53
#define FONT_SHI4   54
#define FONT_GAN    55
#define FONT_ZAO    56
#define FONT_CHAO   57
#define FONT_MEN    58
#define FONT_RE     59
#define FONT_DI     60

extern const uint8_t ChineseFont[CHINESE_FONT_COUNT][32];

#endif
