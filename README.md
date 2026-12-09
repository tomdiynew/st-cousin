# esp32-desk-buddy（桌面小伙伴）

经典 ESP32（ESP32-WROOM-32，`a4:cf:12:81:71:04`）+ 1.5" 240×280 屏（FPC-1502401 / GC9306，和 C3 眼睛板同一块）+ 功放（首选 MAX98357A I2S 模块，备选手上的 HAA8002D）。
**一个按键**（板载 BOOT 键）在五个模式之间切换。**屏幕上的文字全部用英文**（用户 2026-12-06），不带中文字库：


| 模式 | 内容 | 用到的无线 |
|---|---|---|
| 1 圣诞 | 圣诞老人弹吉他跳舞 + 循环播放 Feliz Navidad（和 C3 眼睛板 v1.4.3 一样） | 全关 |
| 2 蓝牙音箱 | 手机配对后放歌（A2DP），屏幕显示连接状态、歌名、音量、音量条 | 经典蓝牙 |
| 3 Claude | 笔记本上 Claude Code 的状态（思考 / 读写文件 / 跑命令 / 等你确认 / 完成）→ 不同表情 | 低功耗蓝牙（BLE） |
| 4 日历 | 时间、日期、星期、农历（数字）、天气和三天预报；长按翻月历 | Wi-Fi |
| 5 游戏机 | NES 模拟器（nofrendo），运行你自己的 ROM（`roms` 分区）；手柄按键还没定，暂时长按 = START | 全关 |

状态：**开发中**。v0.3.0（2026-12-09）：模式 1 圣诞（动画 + 歌）、主菜单、5 游戏机、Wi-Fi 更新；2–4 还是占位页。

> 计划 + 直观接线图（ESP32 俯视图，30/38 针可切换）合在一页：https://claude.ai/artifact/CZ5vSQoKKWe132yH6BduR6（源：`plan/` + `docs/wiring.html`）

## 按键（只有一个：BOOT = GPIO0）

- **上电**：直接进入模式 1 圣诞（跳舞的圣诞老人 + Feliz Navidad）。（测试阶段的设定，2026-12-09）
- **短按**：打开主菜单（五个模式的列表，当前模式标 now）。菜单里短按 = 下一项，长按 = 进入；进入当前模式 = 关闭菜单。
- **长按 ≥ 1 s**（菜单外）：模式内操作
  - 5 游戏机：START
  - 其他模式以后再定（2 蓝牙音箱：重新配对；3 Claude：清除提醒；4 日历：今天 ⇄ 月历）
- 进入别的模式 = 把它写进 NVS（键 `once`，只管下一次启动）后**重启**（约 1.5 s）。原因：WROOM-32 没有 PSRAM（只有 520 KB 内存），经典蓝牙、BLE、Wi-Fi 不能同时常驻，每次只启动当前模式需要的那一个，最稳。断电再上电又回到圣诞。
- 外壳上想要一个大按钮：并联在 GPIO0 和 GND 之间即可（或接 GPIO32，见下）。
- 注意：按住 BOOT 再上电/复位 = 进入烧录模式，这是正常的。

## 引脚

ESP32-WROOM-32 开发板（CP2102，30/38 针都适用）。

### 屏幕（GC9306，4 线 SPI，用 VSPI 的 IO_MUX 引脚，时钟可到 80 MHz）

| 屏 FPC 引脚 | 信号 | ESP32 | 说明 |
|---|---|---|---|
| 5 | LCD_SCL | **GPIO18** | VSPI CLK |
| 7 | LCD_SDA | **GPIO23** | VSPI MOSI |
| 4 | LCD_CS | **GPIO5** | VSPI CS（启动配置脚，片选空闲为高，正好） |
| 24 | LCD_DC | **GPIO16** | |
| 1 | LCD_RES | **GPIO17** | |
| 13, 14 | LED_K | N-MOSFET 漏极，栅极接 **GPIO4**（高 = 亮，栅极 100 kΩ 下拉） | 和 C3 眼睛板的背光电路一样；不要背光开关就直接接 GND |
| VCC / GND | 3.3 V / GND | 3V3 / GND | |

### 声音：首选 MAX98357A（I2S 数字功放）

推荐模块：**MAX98357A**（或国产 NS4168，接法相同）。16 位 I2S 直接进 D 类功放，4 Ω 5 V 约 3.2 W（10 % THD）、几乎不发热，比内置 8 位 DAC 干净得多，蓝牙音箱模式尤其明显。

| MAX98357A | ESP32 | 说明 |
|---|---|---|
| BCLK | **GPIO26** | |
| LRC | **GPIO27** | |
| DIN | **GPIO33** | |
| SD | **GPIO13**（可选） | **低电平关断**（和 8002 相反）；不接时模块默认开 |
| GAIN | 悬空 | 9 dB；接 GND = 12 dB，接 VIN = 6 dB |
| VIN / GND | 5V(VIN) / GND | VIN 旁并 470 µF + 0.1 µF |
| 喇叭 +/− | 4 Ω 3 W 喇叭 | 两根都不能接地 |

固件里 `AUDIO_OUT=i2s`（默认）。

### 声音：备选 内置 DAC → HAA8002D（`AUDIO_OUT=dac`）

| 连接 | 说明 |
|---|---|
| **GPIO25**（DAC1）→ 1 µF → 功放 IN | 内置 8 位 DAC，输出已是模拟信号，**不需要 RC 滤波** |
| 功放 GND → ESP32 GND | 必须共地 |
| 功放 VCC → 开发板 **VIN / 5V** | 3 W 需要 5 V；VCC 旁并 470 µF + 0.1 µF |
| 功放 SD（关断）→ **GPIO13**（可选） | 8002 系列高电平关断；切换模式时先静音，避免「噗」声。不接就让 SD 接 GND |
| OUT+ / OUT− → 4 Ω 喇叭 | 两根都不能接地 |

### 其他

| GPIO | 用途 |
|---|---|
| **0** | BOOT 键 = 唯一按键 |
| 2 | 板载 LED：状态灯（蓝牙已连接常亮、等你确认时闪） |
| 1 / 3 | UART0（烧录 + 日志，115200），别动 |
| 6–11 | 内部 flash，别动 |
| 12 | 启动配置脚（上电必须为低），别用 |
| 21 / 22 / 19 | 预留：屏上的触摸 CST816D（SDA / SCL / INT），以后可以用触摸代替按键 |
| 25 | 备选方案的 DAC 输出（用 MAX98357A 时空闲） |
| 14、32 | 空闲；32 可接外壳按钮（与 GPIO0 同功能） |
| 34–39 | 只能输入，空闲 |

### 供电

USB 5 V 供电即可。功放大音量时峰值电流约 1 A，USB 口最好能给 2 A；功放电源的电容不能省，否则音量大时 ESP32 可能掉电重启。

## Flash 分区（4 MB，两个 OTA 程序槽，2026-12-09 起）

| 分区 | 偏移 | 大小 | 内容 |
|---|---|---|---|
| nvs | 0x9000 | 16 KB | 下次启动的模式、Wi-Fi |
| otadata | 0xD000 | 8 KB | 当前用哪个程序槽 |
| phy_init | 0xF000 | 4 KB | |
| ota_0 | 0x10000 | 1.56 MB | 程序槽 A |
| ota_1 | 0x1A0000 | 1.56 MB | 程序槽 B |
| song | 0x330000 | 576 KB | MP3 原样写入（先整区擦除；换歌不用重新编译；现在是 Feliz Navidad 520 KB，16 kHz 单声道） |
| roms | 0x3C0000 | 256 KB | 模式 5 的 NES ROM（不进 git；超级玛莉 40 KB） |

v0.3.0 程序约 1.07 MB（Wi-Fi + 屏 + MP3 + NES）。注意：将来加经典蓝牙音箱（A2DP）可能超过 1.56 MB，那时要么改用 `-Os` 编译，要么缩小 song 分区（歌转低码率），分区表一改就得再插一次 USB。

## 不插 USB 更新（Wi-Fi）

板子开机连 Wi-Fi（`main/secrets.h` 里的网络依次试，不进 git），在局域网开一个小接口（`main/net.c`）。Mac 和板子在同一个网络时：

```sh
tools/push.sh info              # 版本、模式、程序槽、剩余内存、IP
tools/push.sh fw                # 编译并通过 Wi-Fi 刷固件
tools/push.sh song x.mp3        # 换歌（≤ 576 KB）
tools/push.sh rom 游戏.nes      # 换 ROM（≤ 256 KB）
```

- 板子靠 MAC 地址 a4:cf:12:81:71:04 自动找（DHCP 地址会变），找到后存在 `.board_ip`；也可以 `HOST=10.188.253.123 tools/push.sh …`。
- 写入要令牌：`.admin_token`（不进 git，编进 `secrets.h` 的 `ADMIN_TOKEN`）。
- 新固件启动后要在 Wi-Fi 上待满 15 秒才算确认；3 分钟内没连上就自动退回上一个版本。
- USB 只在改分区表或板子救不回来时才需要：`idf.py -p /dev/cu.usbserial-0001 -b 460800 flash`，歌和 ROM 也可以用 `tools/flash_song.sh`、`tools/flash_rom.sh`。
- 2026-12-09 改分区前的整片备份：`/Volumes/SSD1G/download/esp32-backup/desk-buddy-full-flash-20261209.bin`（sha256 aba006a8…）。

## 各模式怎么实现

### 1 圣诞
- 从 `esp32-c3-eyes` 移植 `dance.c / gfx.c / ui.c / lcd.c`（GC9306 驱动和动画代码不变，只改引脚）。
- MP3：Helix 定点解码（C3 上实测 6.2 % CPU，ESP32 更快），歌来自 `song` 分区。
- 声音：I2S 标准模式送 MAX98357A（DMA，16 kHz）；备选 `dac_continuous` 在 GPIO25。
- 双核：核 0 画动画，核 1 解码 + 送 DAC，互不影响。

### 2 蓝牙音箱
- Bluedroid 经典蓝牙：A2DP Sink（SBC，44.1 kHz 立体声 → 混成单声道 → I2S 功放 / DAC）+ AVRCP（歌名、歌手、手机音量同步）。
- 蓝牙名 **「Tom音箱」**（可改），SSP 配对不用输 PIN，记住已配对手机并自动回连。
- 屏幕：蓝牙图标、已连接的手机名、歌名 / 歌手（只显示英文和数字，中文歌名显示不出来，没有中文字库）、音量、跳动的音量条。
- 蓝牙发射功率设到最大（+9 dBm），Wi-Fi 关闭。

### 3 Claude（低功耗蓝牙）
- 板子：BLE 外设，一个可写特征值，收到一条 `状态|小字` 就换表情（表情复用 C3 眼睛板的 11 种）：

| Claude Code 钩子 | 表情 | 小字 |
|---|---|---|
| `SessionStart` | 开心（睁眼） | 项目名 |
| `UserPromptSubmit` | 疑惑（思考） | thinking… |
| `PreToolUse` Read / Grep / Glob | 正常，眼睛左右看 | 文件名 |
| `PreToolUse` Edit / Write | 开心（专注） | 文件名 |
| `PreToolUse` Bash | 惊讶（忙） | 命令开头 |
| `PostToolUse` 出错 | 生气 / 难过 | 错误 |
| `Notification`（等你批准 / 等你回答） | 害怕 + **屏幕闪烁 + LED 闪** | waiting for you |
| `Stop` | 喜欢（完成） | done + 用时 |
| 10 分钟没消息 | 困倦 → 关背光 | |

- **哪台电脑都行，不用在板子上设定**：板子只是 BLE 外设，在哪台 Mac 上装了下面的守护进程 + 钩子（MacBook Pro、mini1、mini2 都可以），它就会自己找到板子连上；离开范围（约 10 m）断开，回来自动重连。
- **多台同时连**：ESP32 BLE 可同时接受多个连接，板子把各台的状态合并，显示**最紧急**的那个（等你确认 > 出错 > 工作中 > 完成），小字带上机器名，如 `MBP: waiting for you`、`mini1: editing main.c`。长按可锁定只看某一台。
- 电脑端（Python + `bleak`）：
  - `claude-face` 小守护进程（launchd 开机启动）：保持和板子的 BLE 连接、断了自动重连；监听 `127.0.0.1:47800`；连上时把当前时间同步给板子（日历模式也用）。多个 Claude 会话同时跑时，显示最紧急的那个（等你确认 > 出错 > 工作中 > 完成）。
  - `claude-face-hook`：钩子调用的小命令，把事件 POST 给守护进程，几十毫秒就返回，不拖慢 Claude。
  - 钩子写进那台电脑的 `~/.claude/settings.json`，所有项目都生效；`install.sh` 一次装好守护进程 + 钩子。
- 第一次运行要在 Mac「隐私与安全性 → 蓝牙」里允许 Python（先在终端里手动跑一次弹出授权，再交给 launchd；和 cloudflared 的「本地网络」权限是同一类问题）。

### 4 日历
- Wi-Fi：DIGIFIBAR-A1500（密码来自 mini1 `~/.config/a15-hotspot/psk`，编译时写入 gitignore 的 `main/secrets.h`）。
- 时间：SNTP，时区 Europe/Lisbon；没有电池 RTC，但软件重启不丢时间，Claude 模式下也会从 Mac 同步。
- 天气：Open-Meteo（免费、不用 key），**里斯本**（38.72, −9.14，用户 2026-12-04 确认；以后可改），每 30 分钟更新：当前温度、天气图标、今天最高 / 最低、未来三天。
- 农历：板子上用查表算（1900–2100 年数据，约 1 KB），用数字显示，如 `Lunar 10-15`（闰月 `Lunar L6-03`）。
- 文字全英文（星期、月份、天气 Sunny / Cloudy / Rain…），用现有的 ui 字库。
- 布局（横屏 280×240）：

```
┌──────────────────────────────────────┐
│ Thu 4 Dec 2026             ☀  18°   │
│ Lunar 10-15               11° – 19°  │
│                                      │
│             20:45                    │  ← 大字时间，冒号每秒闪
│                                      │
│ ──────────────────────────────────── │
│  Fri ⛅ 17/10   Sat 🌧 15/9   Sun ☀ 18/11 │
└──────────────────────────────────────┘
```
- 长按：月历（当月格子，今天高亮，周末红色）。

## 模式 5 游戏机（NES）

- 模拟器：nofrendo（GPL-2.0，Matthew Conte），取自 espressif/esp32-nesemu 693e378，放在 `components/nofrendo/`。改了四处（都标了 `desk-buddy`）：帧缓冲按 240 行 + 8 像素边距分配（原移植没分配，会写坏内存）、两帧之间让出 CPU（看门狗）、bitmap.c 指针对齐用 uintptr_t（板子上不变，模拟器在 64 位 Mac 上才不崩）。OS 层在 `main/game.c`。
- 模拟器在核 1 跑满 60 帧/秒；屏幕照常 30 fps 从帧缓冲取图（256×224 居中，左右各 12 像素黑边），所以切换模式的浮层照样能用。
- ROM：只用你自己的卡带文件，写到 `roms` 分区：`tools/push.sh rom /Volumes/SSD1G/relax/game/roms/nes/超级玛莉.nes`（≤ 256 KB，mapper 0/1/2/3/4 等常见的都行）。`*.nes` 在 .gitignore 里。
- 按键：还没接手柄。现在长按 = 按一下 START（开始 / 暂停）。注意：SMB 自带的演示（标题画面停十几秒后马里奥自己跑）正在放时按 START 只会回到标题画面，要在标题画面再长按一次才开局。方向键 + A/B 等决定用 PCF8574 扩展的轻触键或别的方案后再加（`osd_getinput()`）。
- 声音：暂无（等功放）。nofrendo 的 APU 输出 22 kHz 16 位，以后接到 MAX98357A。

## 模拟器（Mac 上看效果）

`tools/sim/` 在 Mac 上跑**真实固件代码**（main.c、modes.c、game.c、nofrendo、ui/gfx 原样编译），只把 ESP-IDF 换成替身（`tools/sim/stub/`）：屏幕写到 280×240 图片，按键来自脚本，`esp_restart()` 会按 NVS 里存的模式重新启动程序，和板子一样（没有声音和网络）。

- `tools/sim/build.sh` → `build/sim/sim`
- `SIM_ROM=game.nes build/sim/sim 输出目录 起始模式 "3000:short,11000:long" 结束毫秒 [fps]` → 每帧一个 ppm
- `tools/sim/run_demo.sh /Volumes/SSD1G/relax/game/roms/nes/超级玛莉.nes` 录一段完整流程 → `art/sim-demo.mp4`、`art/sim-demo.gif`（关键帧 `art/sim-sheet.png`）：开机模式 1 → 短按 4 次切到 5 → 重启 → 标题画面长按开局 → 暂停 / 继续 → 短按出切换框 → 长按取消。
- 模拟器里 NES 同样是 60 帧/秒，屏幕约 28 fps（板子实测 30）。

![模拟器](art/sim-demo.gif)

## 计划

1. **骨架**：屏幕点亮、单按键切换四个模式（每个模式先显示占位页）、NVS 记住模式、重启切换。
2. **模式 1 圣诞**：移植动画 + MP3 + DAC。
3. **模式 3 Claude**：BLE + Mac 守护进程 + 钩子（最实用，先做）。
4. **模式 2 蓝牙音箱**：A2DP + AVRCP + 音量条。
5. **模式 4 日历**：Wi-Fi + 时间 + 天气 + 农历（全英文显示）。

## 相关

- 动画、屏幕驱动、MP3 播放：`~/ai_claude/esp32-c3-eyes`（v1.4.3）
- 板子登记：`~/ai_claude/boards`（这块板原来跑 esp32-server v1.1，烧之前先整片备份到 `/Volumes/SSD1G/download/esp32-backup/`）

### 麦克风（可选）：INMP441 I2S（用户 2026-12-04 选定，Amazon.es 3 个装）

| INMP441 | ESP32 | 说明 |
|---|---|---|
| SCK | GPIO14 | I2S1 位时钟 |
| WS | GPIO32 | I2S1 字时钟 |
| SD | GPIO35 | 数据输入（35 是只输入脚，正合适） |
| L/R | GND | 左声道 |
| VDD | **3.3V** | 不要接 5V |
| GND | GND | |

- 用第二个 I2S 外设（I2S1），和 MAX98357A（I2S0）互不占用，可以同时工作。
- 用途：按住说话 → 16 kHz 录音 → Wi-Fi 发给 mini1 上的 Whisper 转文字（语音命令，例如「切到日历」，或发给 Claude）。
- 只在 Wi-Fi 模式里开（蓝牙音箱模式内存太紧）。按住说话和长按键冲突，具体交互等硬件到了再定。

### 电源开关、外接按键、灯带（2026-12-04 下单）

| 零件 | 接法 |
|---|---|
| 船型开关（3 脚 SPST） | USB-C 电源座 +5V → 开关 → 5V 母线（ESP32 5V/VIN、功放 Vin、灯带 5V）；第三脚（指示灯）不接。刷机插电脑时关掉开关 |
| 6×6 两脚按键 | GPIO21 ↔ GND，和 BOOT 同作用（`BOARD_BTN2`）；可再加一个 EN ↔ GND 当复位键 |
| WS2812B 灯带 | DIN ← 330 Ω ← GPIO22；5V/GND 直接接电源母线，并 1000 µF；先剪 30 颗，固件估算电流封顶 1.2 A |

- 充电器至少 5 V 3 A（ESP32 ~0.5 A + 功放 ~0.8 A 峰值 + 灯带 1.2 A）。
- 灯效：圣诞跟音乐跳彩虹、Claude 状态色（工作橙、等你红闪、完成绿）、音箱音量条、日历按天气配色。
