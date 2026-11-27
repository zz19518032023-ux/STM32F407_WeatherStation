#ifndef __SETTINGS_PAGE_H__
#define __SETTINGS_PAGE_H__

#include <stdint.h>

void SettingsPage_Init(void);

/* 进入设置页（整屏重绘） */
void SettingsPage_Enter(void);

/* 离开设置页：只置状态，屏幕由调用方重绘 */
void SettingsPage_Leave(void);

uint8_t SettingsPage_IsActive(void);

void SettingsPage_Show(void);
void SettingsPage_Update(void);

/* 按键处理；返回 1 表示要求退出设置页 */
uint8_t SettingsPage_OnKey(uint8_t key, uint8_t event);

#endif
