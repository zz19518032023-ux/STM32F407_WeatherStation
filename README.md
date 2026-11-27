# 环境气象站 · STM32F407 Weather Station

一块 1.8 寸（128×160）小屏上的桌面气象站。STM32F407 负责界面、传感器和逻辑，ESP32-C3 通过 AT 指令负责 Wi-Fi 与 HTTPS，整机三个按键操作，界面全中文。

![整机](docs/images/overview.jpg)

- 时间：RTC 走时，开机自动 NTP 校时，LSE 不起振时自动退回 LSI
- 室内：AHT20 每 2 秒采样温湿度
- 室外：和风天气实时数据，失败指数退避重试
- 交互：三键翻页 / 刷新 / 进设置改时间

---

## 功能

| 页面 | 内容 |
|---|---|
| 时钟 | 15×28 大数字时:分:秒、日期、星期、室内外温度湿度卡片 |
| 天气 | 44×44 手绘天气图标、天气现象、室外温度、室外湿度、更新时间 |
| 环境 | 室内温湿度、湿度条、舒适度提示、室内外温差箭头 |
| 网络 | Wi-Fi / NTP / API 三段状态灯、IP、请求成功失败计数、运行时长 |
| 设置 | 长按 K3 进入，改年/月/日/时/分，写回 RTC |

实际显示（128×160，实拍）：

| 时钟 | 天气 | 环境 |
|:---:|:---:|:---:|
| ![](docs/images/screen-clock.jpg) | ![](docs/images/screen-weather.jpg) | ![](docs/images/screen-env.jpg) |
| 大数字走时 + 室内外对比 | 图标 + 室外温湿度 | 湿度条与舒适度 |
| **网络** | **设置** | **开机** |
| ![](docs/images/screen-net.jpg) | ![](docs/images/screen-settings.jpg) | ![](docs/images/screen-boot.jpg) |
| 三段状态灯与请求计数 | 五项逐项编辑 | 自检与连接进度 |

按键：

| 键 | 主界面 | 设置页 |
|---|---|---|
| K1 | 上一页 | 上移 / 减 |
| K2 | 下一页 | 下移 / 加 |
| K3 短按 | 立即刷新天气 | 进入 / 结束编辑 |
| K3 长按 | 进入设置 | 保存并退出 |

---

## 硬件

| 器件 | 型号 | 接口 | 引脚 |
|---|---|---|---|
| MCU | STM32F407（Cortex-M4F @168MHz） | — | — |
| 显示屏 | ST7735S 128×160 | SPI1 @21MHz | SCK PA5 / MOSI PA7 / CS PB0 / DC PB1 / RST PE7 / BLK PE8 |
| 温湿度 | AHT20 | I2C1 | SCL PB6 / SDA PB7 |
| Wi-Fi | ESP32-C3（ESP-AT v4.1.0.0） | USART2 @115200 | TX PA2 / RX PA3 |
| 按键 | 轻触开关 ×3 | GPIO 上拉，按下接 GND | K1 PE0 / K2 PE2 / K3 PE3 |
| 时钟源 | 32.768kHz 晶振 | LSE | PC14 / PC15 |

背光 PE8 为高电平点亮。

---

## 软件架构

四层自下而上：`hal` / `device` / `lib` / `ui`，外面再套一个入口 `app`。一条判据决定新文件放哪：

| 文件里出现什么 | 放哪 |
|---|---|
| `RCC->`、`GPIO_Init`、`SPI_I2S_SendData`、`I2C_GenerateSTART` | `hal/` |
| 发起「一次测量 / 一次刷屏 / 一次 AT 请求」 | `device/` |
| 算坐标、写颜色、画像素 | `ui/` |
| 写「失败退避 30 秒」这类策略 | `lib/` |
| 只是把上层调用串起来 | `app/` |

依赖只允许自上而下：`app → ui → device → hal`。`lib` 是横向的协议/业务层，`app` 和 `ui` 都直接调它，它自己也调 `device`——这类跨层引用没有藏着，全部列在[分层约定](docs/目录与分层约定.md)的「已知例外」里。

```
app/      main.c                 初始化顺序 + 主循环调度
ui/       页面、主题、字库、绘图原语
device/   st7735s / aht20 / key / esp32      器件知识
hal/      i2c / usart2 / rtc / cpu_tick / watchdog   寄存器操作
lib/      http / inflate / json / weather / state      协议与业务
firmware/ CMSIS + 标准外设库（厂商代码，不修改）
mdk/      Keil 工程 + 字模生成/校验/预览脚本
docs/     分层约定、典型故障排查、实现记录、看门狗排查
```

---

## 几个实现细节

**1. 自己写 gzip 解压**

和风天气在 HTTP 头里返回 `Content-Encoding: gzip`，ESP-AT 的 `CIPRECVDATA` 拿到的就是压缩流。板子没有 zlib，所以 `lib/inflate.c` 自己实现了一份：只支持 HTTP 响应里实际出现的 fixed/dynamic Huffman + stored 三种块，输出缓冲按需回溯源距离，不申请 32KB 滑窗。

**2. 屏幕差分刷新**

时钟页每秒只重画秒的两位，时分只在跨分钟时重画，冒号进页面时画一次就再不动。整屏 40960 字节，全画一次 50~90ms，差分之后日常刷新只有几毫秒。

**3. 阻塞期间界面不许冻**

AT 指令和 TLS 握手期间主循环是停住的——握手实测 2~10 秒，超时上限 20 秒。`device/esp32.c` 里留了一个 `__weak void App_BlockingHook(void)`，等待循环每 1ms 调一次；`app/main.c` 里用同名强符号覆盖它，做扫键和刷屏。`esp32.c` 不知道有"页面"这回事，只认识一个函数名，调用方向没有反转。

**4. 独立看门狗**

IWDG 64 分频 + 重装 1250，标称 2.5 秒（LSI 在 17~47kHz 之间飘，实际 1.7~4.7 秒）。喂狗只在主循环和阻塞钩子两处，不放任何中断——放中断里主循环死了照样喂，等于没加。开机时读 `RCC_CSR` 判断复位原因，被狗咬过会在开机画面底部留下 `RST: IWDG`。

**5. 字库校验脚本**

点阵字库靠 `{ FONT_XX, ... }` 数组顺序对应汉字，索引错一位屏幕上就是另一个字（「连接中」显示成「连接钟」这种）。`mdk/tools/check_glyphs.py` 把数组按宏和字库顺序还原成汉字，再和源码注释比对，不一致返回非零。`preview_ui.py` 则用真实点阵按 C 坐标渲染 PNG，改版式时先看图再烧板子。

`mdk/tools/` 下几个生成脚本（`gen_glyphs*.py`、`gen_bignum.py`、`fix_dense_glyphs.py`）需要 Python 3 + Pillow，并且会读 `C:/Windows/Fonts/` 下的 Noto Sans SC 与 Bahnschrift，所以只在 Windows 上能直接跑；路径都从脚本自身位置推导，clone 到任何目录都能用。

---

## 技术文档

| 文档 | 内容 |
|---|---|
| [典型故障排查](docs/典型故障排查.md) | 18 个真实问题的**现象 → 怎么定位 → 根因**（协议 6 / 时序 3 / 渲染 5 / 工具链 4），以及沉淀下来的定位手段（失败码上屏、复位原因回读、Python 镜像比对、编译产物四数字对比） |
| [目录与分层约定](docs/目录与分层约定.md) | 一条判据决定新文件放哪一层，各层"不许出现什么"，以及依赖方向 |
| [看门狗与复位排查](docs/看门狗与复位排查.md) | IWDG 参数取值、喂狗点选择、自测方法、以后加代码时哪几处要补喂 |
| [实现记录](docs/实现记录.md) | 从"联网取天气"到"架构分层"的五个阶段：做了什么、异常策略表、运行参数表、代码规模 |

其中最值得看的是第一篇：协议层那个「响应 445 字节只收到 3 字节」，根因横跨 gzip 强制压缩和 `'\0'` 判长两个层面，最后靠 PC 端 Python 镜像实现逐字节对齐才解决——板上没有单步调试手段时，这是唯一可靠的做法。

---

## 快速开始

### 1. 给 ESP32 配网（只需一次）

模组自己保存 Wi-Fi 配置，MCU 只发 `AT` 握手，不下发账号密码。首次使用先用 USB-TTL 接 ESP32 的 AT 串口，115200 发：

```
AT+CWMODE=1
AT+CWJAP="你的WiFi名","你的密码"
```

返回 `WIFI CONNECTED` / `GOT IP` 后配置就存进模组 NVS 了，之后断电重连会自动连。

> 接线提醒：ESP32 的 AT 串口和 STM32 的 PA2 是同一根线。配网时只需 USB-TTL 的 TX 接 ESP32 的 RX、再共地，**不要同时把 STM32 的 TX 也接上去**——两个输出端会抢电平，表现为 `AT` 完全没回应（这个坑的实际排查过程见[典型故障排查 2.3](docs/典型故障排查.md)）。

### 2. 填天气参数

仓库里只有配置模板，真实配置需要自己生成一份（该文件已被 `.gitignore` 忽略，不会进版本库）：

```bash
cp lib/weather_cfg.example.h lib/weather_cfg.h
```

然后编辑 `lib/weather_cfg.h`：

```c
#define QWEATHER_HOST      "your-id.re.qweatherapi.com"
#define QWEATHER_KEY       "YOUR_API_KEY_HERE"
#define QWEATHER_LOCATION  "101091101"   /* 城市 ID，见和风天气文档 */
```

Host 和 Key 在和风天气控制台申请（免费版够用，日额度 1000 次；本工程 10 分钟一次 ≈ 144 次/天）。Host 是账号专属域名，形如 `abcdefghij.re.qweatherapi.com`，不要填公共域名。城市 ID 在它们的城市搜索接口里查。

> 没有 `weather_cfg.h` 时编译会直接报错找不到头文件——这是故意的，比带着别人的 KEY 跑起来更好。

### 3. 编译烧录

用 Keil MDK 打开 `mdk/stm32f407.uvprojx`，F7 编译，F8 下载（ST-Link）。

命令行也行（`UV4.exe` 在 Keil 安装目录的 `UV4\` 下，默认不在 PATH 里；`-j0` 表示不弹窗）：

```bat
UV4.exe -r mdk\stm32f407.uvprojx -j0 -o build.log
UV4.exe -f mdk\stm32f407.uvprojx -j0 -o flash.log
```

当前占用：Code 36304 / RO 5660 / RW 204 / ZI 10892（约 41KB Flash、11KB RAM）。换成自己的 Host/Key 后字符串长度变了，这两个数字会差几十字节，属正常。

---

## 已知限制

- ESP32 挂死时看门狗救不回来。它是独立芯片，`NRST` 拉不到它，MCU 只能收到超时。要彻底自愈得把模组 EN 脚接到 GPIO 做硬复位。
- 屏幕 SPI 跑在 21MHz，超出手册标称的 15MHz 约 40%（实测稳定）。想更保守可以改 `SPI_BaudRatePrescaler_4` 为 `_8`，代价是整屏刷新慢一倍。
- 中文字库是手工挑的 61 个常用字，加新词得往 `chinese_font.c` 里补点阵，并用 `check_glyphs.py` 校验索引。
- 舒适度是按温湿度估的经验区间，只作体感参考，不参与任何控制。
- 未做掉电保存，设置页改的时间靠 RTC 的 VBAT 维持。

---

## 待办

按优先级排，每条都写了"为什么现在没做"，不写成空愿望单：

- [ ] `hal/board.c` 集中所有引脚定义。现在引脚散在 `i2c.c`、`st7735s.c`、`usart2.c`、`key.c` 四处，换接线要翻四个文件。没先做是因为它只影响移植体验，不影响当前功能。
- [ ] `esp32_http.c` 去掉对 `USART2_ReadByte` 的直接依赖，改成 `send/recv` 函数指针。这样以后换模组或改成 DMA 收数，HTTP 层一行都不用动。
- [ ] 从 `main.c`（807 行）拆出 `time_service` / `sensor_service` / `net_service`。等这三个服务的状态机稳定后再拆，否则会拆出一堆半成品接口。
- [ ] 24~72 小时长跑 + 异常注入（拔网线、拔传感器、断模组供电），用网络页的成功/失败计数验证退避策略。这是唯一能证明"可以无人值守"的方式，但要占用整机一到三天。
- [ ] 「霾」字换 24×24 字库。16×16 画 13 画已经是物理极限，现在认得出但不好看。

---

## 目录速览

```
.
├─ app/          main.c
├─ ui/           页面 / 主题 / 字库 / 大数字 / 天气图标
├─ device/       st7735s, aht20, key, esp32
├─ hal/          i2c, usart2, rtc, cpu_tick, watchdog
├─ lib/          http, inflate, json_lite, weather_service, app_state, netdiag
├─ firmware/     CMSIS + SPL
├─ mdk/          Keil 工程 + tools/（字模生成、字库校验、界面预览）
└─ docs/         目录与分层约定、典型故障排查、实现记录、看门狗与复位排查
```

---

## 致谢

界面点阵字模由字模提取工具生成，天气数据来自[和风天气](https://www.qweather.com/)，ESP32 模组使用 Espressif 官方 [ESP-AT](https://github.com/espressif/esp-at) 固件。

---

## License

[MIT](LICENSE) © 2026 zz19518032023-ux

可自由使用、修改、分发与商用，保留版权声明即可。
