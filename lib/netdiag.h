#ifndef __NETDIAG_H__
#define __NETDIAG_H__

#include <stdint.h>

/*
 * 网络诊断开关。
 *   1 = 上电后只做一次链路/能力探测并把结果画在屏上，然后停在原地；
 *   0 = 正常业务流程（时钟 + 温湿度 + NTP 同步）。
 * 探测完成后请改回 0 重新编译，业务代码完全不受影响。
 */
#define NET_DIAG_ENABLE   0

void NetDiag_Run(void);

#endif
