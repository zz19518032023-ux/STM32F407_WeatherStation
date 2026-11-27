#ifndef __UI_THEME_H__
#define __UI_THEME_H__

/*
 * 界面配色与布局常量。
 *
 * 配色原则（128x160 小屏 + 普通 TN 屏，可视角度和背光都有限）：
 *   1. 底色不用纯黑：纯黑在这类屏上"吃掉"层次，卡片和分隔线全糊在一起；
 *   2. 三层只差一档亮度：底 < 卡片 < 卡片高亮，眼睛能分出块，但不抢字；
 *   3. 所有文字至少 #C6 亮度：低于这个值在斜视角下基本看不见；
 *   4. 每页一个主色，只用在标题条、状态点、关键数值上。
 *
 * 颜色为 RGB565：R 5 位 / G 6 位 / B 5 位。
 * 注释里写的是"屏上实际显示的颜色"（565 量化之后），不是设计稿色值。
 */

/* ---------- 底色与层次 ---------- */
#define UI_BG        0x0863      /* #080C18 极深蓝黑，比纯黑多一点层次 */
#define UI_PANEL     0x1928      /* #182441 卡片底 */
#define UI_PANEL_HI  0x29EB      /* #293C5A 选中行 / 高亮卡片 */
#define UI_LINE      0x3A8E      /* #395073 分隔线与边框 */

/* ---------- 文字 ---------- */
#define UI_TEXT      0xFFFF      /* #FFFFFF 正文 */
#define UI_DIM       0xC69C      /* #C5D2E6 次要标签（室内/室外、页脚提示） */
#define UI_MUTED     0x8495      /* #8391AC 占位符 / 禁用 / 未就绪 */

/* ---------- 强调色（每页一个主色） ---------- */
#define UI_CYAN      0x06DE      /* #00DAF6 青，时钟页 */
#define UI_AMBER     0xFD84      /* #FFB220 琥珀，天气页 */
#define UI_GREEN     0x2F0F      /* #29E27B 绿，环境页 */
#define UI_BLUE      0x7CFF      /* #7B9DFF 蓝紫，网络页 */
#define UI_RED       0xFA8A      /* #FF5052 红，异常 */

#define UI_CLOUD     0xD6BB      /* #D5D6DE 云朵 */
#define UI_SUN       0xFE40      /* #FFCA00 太阳 */
#define UI_HAZE_A    0xB5F6      /* #B4BCC4 霾线（亮） */
#define UI_HAZE_B    0x9D55      /* #9BA8B4 霾线（暗），两道交替才有层次 */

/* ---------- 布局 ---------- */
#define UI_HEADER_LINE_Y   17    /* 页眉分隔线 */
#define UI_CONTENT_Y       20    /* 正文起始行 */
#define UI_FOOTER_LINE_Y   141   /* 页脚分隔线 */
#define UI_FOOTER_TEXT_Y   144   /* 页脚提示文字 */

#endif
