# st-cousin（桌面小伙伴；2026-12-09 由 esp32-desk-buddy 改名）

> **在新电脑上开发 / 升级板子 / 发版本：看 [DEVELOP.md](DEVELOP.md)**（`tools/setup.sh` 一键搭环境）。用户说明书：`manual/`，也在板子设置页的 📖 标签里。各版本固件：GitHub Releases。

经典 ESP32（ESP32-WROOM-32，`a4:cf:12:81:71:04`）+ 1.5" 240×280 屏（FPC-1502401 / GC9306，和 C3 眼睛板同一块）+ 功放（首选 MAX98357A I2S 模块，备选手上的 HAA8002D）。
**一个按键**（板载 BOOT 键）在三个模式之间切换。**屏幕上的文字全部用英文**（用户 2026-12-06），不带中文字库：


| 模式 | 内容 | 用到的无线 |
|---|---|---|
| 1 圣诞 | 圣诞老人弹吉他跳舞 + 循环播放 Feliz Navidad（和 C3 眼睛板 v1.4.3 一样） | 全关 |
| 2 Claude | 电脑上 Claude Code 的状态（工作中 / 等你确认 / 完成 / 睡觉）→ 不同表情 | Wi-Fi（钩子直接发到板子） |
| 3 日历 | 时间、日期、星期、周数、天气和五天预报、节日倒数、待办；长按换画面 | Wi-Fi |
| 4 待办 | 待办清单（网页编辑），长按翻页 | Wi-Fi 网页 |
| 任何模式 | 闹钟（网页设置，短按停、长按贪睡） | Wi-Fi 对时 |

状态：**开发中**。v0.3.0（2026-12-09）：模式 1 圣诞（动画 + 歌）、主菜单、Wi-Fi 更新；2–4 还是占位页。NES 游戏机模式已删除（用户 2026-12-09）。

> 计划 + 直观接线图（ESP32 俯视图，30/38 针可切换）合在一页：https://claude.ai/artifact/CZ5vSQoKKWe132yH6BduR6（源：`plan/` + `docs/wiring.html`）

## 按键（只有一个：BOOT = GPIO0）

- **上电**：打开主菜单（背后是静音的圣诞画面），**不放音乐**（v0.5.1 起，用户 2026-12-09）。长按进入某个模式才开始（选圣诞才放歌）。
- **短按**：打开主菜单（三个模式的列表，当前模式标 now）。菜单里短按 = 下一项，长按 = 进入；进入当前模式 = 关闭菜单。
- **长按 ≥ 1 s**（菜单外）：模式内操作
  - 1 圣诞：再放一遍；Claude、日历：以后再定
- 进入别的模式 = 把它写进 NVS（键 `once`，只管下一次启动）后**重启**（约 1.5 s）。原因：WROOM-32 没有 PSRAM（只有 520 KB 内存），经典蓝牙、BLE、Wi-Fi 不能同时常驻，每次只启动当前模式需要的那一个，最稳。断电再上电又回到主菜单。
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

固件默认走 I2S（`main/board.h` 里 `BOARD_AUDIO_I2S 1`），开始放歌时把 GPIO13 拉高（打开功放）。v0.4.1 起才有 I2S 输出（v0.3.0–v0.4.0 只走 GPIO25 的 DAC，接 MAX98357A 时没声音）。

### 声音：备选 内置 DAC → HAA8002D（`BOARD_AUDIO_I2S 0`）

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
| 32 / 25 / 21 / 19 | 前面板 4 键 ◀ / ▶ / OK / 返回（接 GND，内部上拉；OK 和 BOOT 功能一样）。都不是启动配置脚 |
| 14、15 | 空闲 |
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
| roms | 0x3C0000 | 256 KB | 空着（原来放 NES ROM，游戏已删除；保留是为了不用再插 USB 改分区表） |

v0.3.0 程序约 1.07 MB（Wi-Fi + 屏 + MP3 + 动画）。注意：将来加经典蓝牙音箱（A2DP）可能超过 1.56 MB，那时要么改用 `-Os` 编译，要么缩小 song 分区（歌转低码率），分区表一改就得再插一次 USB。

## 设置网页（v0.6.0 起）

- 手机连同一个热点，打开 **http://st-cousin.local**（mDNS；不行就用 IP，菜单模式下 `tools/push.sh info` 能看到）。页面在固件里（`main/www/index.html`），没有密码（只在局域网）。
- 分页：圣诞（音量马上生效、循环、每遍停顿、再放一遍、开机直接进圣诞）、Claude / 日历（还没做）、系统（开机进入：主菜单或某个模式；切换模式；状态；重启）。
- 设置存在 NVS `buddy`（`main/settings.c`）；接口 `GET/POST /api/settings`（`key=value&...`）、`POST /api/action?do=mode&m=N|replay|restart`。
- 蓝牙模式下 Wi-Fi 关着，页面打不开：拔电再插回到菜单。
- 功放：开机先关，没声音 1 秒后自动关（SD 拉低），有声音再开，静音时不沙沙。I2S 时钟用 APLL。

## Wi-Fi 设置（v0.8.0 起，不再写死在固件里）

- 记住最多 **5 个** Wi-Fi（NVS `wifi`/`nets`），开机连能找到的那个。第一次开机从 `secrets.h` 导入原来的网络（A15 热点、Redmi2、TomPixel9、Redmi7）。
- **换网络**：页面 🌐 Wi-Fi → 扫描 → 点一个 → 输密码 → 连接。板子先试新的，连上才保存（排第一）；连不上 20 秒内自动回到原来的网络（实测 12 秒）。
- **到了新地方**：记住的都连不上 1 分钟后，板子自己开热点 **`st-cousin`**（没有密码），屏幕显示二维码（`WIFI:S:st-cousin;T:nopass;;`），手机相机扫码或手动连上后会自动弹出设置页（DNS 全部指向 192.168.4.1 + 未知网址 302 跳转，iOS/Android 的连网检测都会弹）。后台继续试旧网络，连上 30 秒且没人连热点就关热点。
- **强制打开**：按住键 8 秒，或页面「现在打开设置热点」（10 分钟），或 `POST /api/action?do=setup`。
- **忘记**：页面里删单个，或「忘记全部 Wi-Fi」（送人之前用）。
- 接口：`GET /api/wifi`、`GET /api/wifi/scan`、`POST /api/wifi/add`（ssid, pass）、`POST /api/wifi/forget`（ssid 或 all=1）。代码 `main/wifi.c`，屏幕 `main/setup_screen.c`。
- 热点开着时手机连着它，板子就不再换信道试旧网络（否则手机会掉线）。

## 不插 USB 更新（Wi-Fi）

板子开机连 Wi-Fi（`main/secrets.h` 里的网络依次试，不进 git），在局域网开一个小接口（`main/net.c`）。Mac 和板子在同一个网络时：

```sh
tools/push.sh info              # 版本、模式、程序槽、剩余内存、IP
tools/push.sh fw                # 编译并通过 Wi-Fi 刷固件
tools/push.sh song x.mp3        # 换歌（≤ 576 KB）
```

- 板子靠 MAC 地址 a4:cf:12:81:71:04 自动找（DHCP 地址会变），找到后存在 `.board_ip`；也可以 `HOST=10.188.253.123 tools/push.sh …`。
- 写入要令牌：`.admin_token`（不进 git，编进 `secrets.h` 的 `ADMIN_TOKEN`）。换电脑时要把它拷过去（DEVELOP.md 第 2 节）。
- 新固件启动后要在 Wi-Fi 上待满 15 秒才算确认；3 分钟内没连上就自动退回上一个版本。
- USB 只在改分区表或板子救不回来时才需要：`idf.py -p /dev/cu.usbserial-0001 -b 460800 flash`，歌也可以用 `tools/flash_song.sh`。
- 2026-12-09 改分区前的整片备份：`/Volumes/SSD1G/download/esp32-backup/desk-buddy-full-flash-20261209.bin`（sha256 aba006a8…）。

## 各模式怎么实现

### 1 圣诞
- 从 `esp32-c3-eyes` 移植 `dance.c / gfx.c / ui.c / lcd.c`（GC9306 驱动和动画代码不变，只改引脚）。
- MP3：Helix 定点解码（C3 上实测 6.2 % CPU，ESP32 更快），歌来自 `song` 分区。
- 声音：I2S 标准模式送 MAX98357A（DMA，16 kHz）；备选 `dac_continuous` 在 GPIO25。
- 双核：核 0 画动画，核 1 解码 + 送 DAC，互不影响。

### ~~蓝牙音箱~~（v0.5.0–v0.6.0 做过，v0.7.0 按用户要求去掉，2026-12-09；代码在 git 历史 `main/speaker.c`，提交 b48d9f5）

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

### 3 日历（v0.9.0 起，v0.9.1 去掉农历）
- 三个画面，长按换下一个（设置页可选每 10 / 30 / 60 秒自己换）：
  - **Today**：星期、大字时钟（Helvetica Neue Bold 60 px，`tools/make_clock_font.py`）、日期、第几周 + 一年中第几天、今天天气（图标、当前温度、最低–最高、降雨概率）、底栏下一个节日倒数（「Christmas in 16 days」）。
  - **Month**：当月格子（周一或周日开头），今天绿色圆底，周日红字，节日红点，底栏下一个节日。
  - **Weather**：5 天预报卡片 + 更新时间。
- 时间：SNTP（pool.ntp.org）。时区不用设：Open-Meteo 返回城市的 `utc_offset_seconds`，存在 NVS `tzoff`，夏令时切换最多晚 30 分钟。没对上时间前显示 `--:--`。
- 天气：Open-Meteo（免费、不用 key，HTTP），每 30 分钟；换城市后马上取（`main/cal_net.c`）。
- 节日：按国家规则表（`main/cal_data.c`），默认 **意大利**（用户 2026-12-09），可选葡萄牙、西班牙、法国、德国、英国、美国、无。中国农历和节日已删除（用户 2026-12-09，v0.11.0）。
- 设置页「📅 Calendar」：搜城市（浏览器直接调 Open-Meteo geocoding，名字转成 ASCII）、°C/°F、24 小时、周起始、自动换画面、节日国家、中国节日。
- 预览：`art/calendar-preview.png`、`art/calendar-today.png`（模拟器 `SIM_TIME=<UTC 秒>`，`SIM_NOWEATHER=1`）。设计稿：https://claude.ai/artifact/MzikzZmZS7Q1rsCF1oYTfx

### 2 Claude 状态（v0.10.0 起，用 Wi-Fi 不用蓝牙）
- 电脑上 Claude Code 的钩子（`tools/claude/st-cousin-hook.py`）把每一步 POST 到板子 `/api/claude`：会话 id、事件、项目文件夹名、工具名。钩子 fork 到后台发送，不拖慢 Claude。
- 装（不需要仓库，v0.20+）：`curl -s http://<板子 IP>/m/claude-install.sh | ST_COUSIN=<板子 IP> sh`（板子从 roms 分区提供 install.sh 和 hook，`tools/push.sh manual` 更新；网页 🤖 页有复制按钮）。或者在仓库里：`ST_COUSIN=<板子 IP> tools/claude/install.sh`（记住地址到 `~/.config/st-cousin/host`；不给就用 st-cousin.local，但 A15 热点上 mDNS 不通）。卸载 `--remove`。改的是 `~/.claude/settings.json`（备份 `.bak-st-cousin`），新开的会话生效（当前会话也实测生效）。
- 屏幕：robot-eyes（`main/robot_eyes.c`，拷自 tomdiynew/robot-eyes 5d82f78）。Working = 四处看 + 工具名；Needs you! = 惊讶 + 橙框闪；Done = 开心（8 秒后眨眼）；5 分钟没动静 = 疑惑 "Quiet..."；10 分钟 = 睡。最多 4 个会话，显示最急的，右上 "+N"；长按 = 下一个会话。Claude 模式下有提示音（设置页可关）。

### 4 待办 + 闹钟（v0.10.0 起）
- 待办：20 条 × 46 字母（只能英文），NVS `todo`；设置页增删、勾选、上移、清除已完成。屏幕：模式 4「To-do」，也是日历的第 4 个画面；多于 7 条时长按翻页。
- 闹钟：6 个，时间 + 星期（不选 = 一次性，响后自动关）+ 标签，NVS `alarms`。任何模式都检查；响铃时全屏铃铛 + 嘀嘀声（30 秒内渐响，最多 3 分钟），短按停、长按贪睡 5 分钟。圣诞歌在响铃时暂停（`main/beeper.c` 的 `g_audio_hold`）。设置页可测试、调音量（默认 60 %）。
- 对时和天气现在所有模式都跑（闹钟要时间）。

### 局域网音乐（v0.21.0 起，2026-12-13）

设置网页 🎵 Music 标签：列出局域网里一台电脑上的歌，点一首板子就开始放（任何模式都能放；圣诞歌这时暂停，闹钟照响）。

- **歌在电脑上**：`tools/music/server.py`（只用 Python 标准库 + ffmpeg），端口 4960。文件夹在 `~/.config/st-cousin/music.json` 的 `dirs`（默认 mini1 的 `relax/music-video`、`aTom/music-video`、`昭和金曲`，共 506 首）。每 10 分钟重新扫描，时长用 ffprobe 读一次后缓存在 `~/.cache/st-cousin-music.json`。
- 服务每 5 分钟把自己的地址（`ip:4960`）写进板子的设置 `music_srv`（板子地址来自 `~/.config/st-cousin/host`），DHCP 换了地址也不用管。网页里也能手动改。
- 服务把每首歌用 ffmpeg 实时转成 **MP3 单声道 32 kHz 64 kbps** 再发给板子，所以 m4a / flac / mp4 视频都能放，板子只需要一种格式。
- 板子（`main/netplay.c`）：读取任务 HTTP 拉流 → 流缓冲 → 播放任务用 Helix 解码 → 音量 → I2S，灯带照样跟着音乐动。放完一首自动问服务要下一首（顺序 / 随机 / 单曲循环）。暂停 = 不再解码（TCP 自己卡住服务端，不丢数据）；拖进度条 = 从那一秒重新请求（`?t=`）。
- **内存**（没有 PSRAM）：解码器约 25 KB + 窗口 8.6 KB + 流缓冲，开始播放时才分配，停了就还。流缓冲按剩余内存定（最多 16 KB ≈ 2 秒，至少留 44 KB）：日历模式 16 KB、播放时剩约 29 KB；圣诞模式时圣诞歌把它的解码器让出来，流缓冲 13 KB、播放时剩约 28 KB。32 KB 缓冲实测只剩 16 KB，Wi-Fi 刷机都会 `ESP_ERR_NO_MEM`，所以现在刷固件 / 写分区前会先自动停掉音乐。
- 接口：`GET /api/music`（状态、进度、缓冲百分比、断流次数）；`POST /api/music` 表单 `op=play&id=&title=&dur=[&t=]`、`op=pause|resume|next|stop`、`op=seek&t=`，以及 `vol=`、`order=0|1|2`、`srv=host:port`。服务端：`/api/list`、`/stream/<id>?t=&k=`、`/api/next?id=&order=&fmt=kv`（板子没有 JSON 解析，用表单格式）。
- 启动：`nohup python3 tools/music/server.py >> ~/Library/Logs/st-cousin-music.log 2>&1 &`。开机自启（macOS）：`tools/music/com.tommini1.st-cousin-music.plist`，装法写在文件里（默认没装）。

### 调试
- `curl http://<板子>/api/log`：重启原因 + 上次启动的最后 3 KB 日志（RTC 内存，崩溃也不丢）+ 这次的日志。

## 模拟器（Mac 上看效果）

`tools/sim/` 在 Mac 上跑**真实固件代码**（main.c、modes.c、dance.c、ui/gfx 原样编译），只把 ESP-IDF 换成替身（`tools/sim/stub/`）：屏幕写到 280×240 图片，按键来自脚本，`esp_restart()` 会按 NVS 里存的模式重新启动程序，和板子一样（没有声音和网络）。

- `tools/sim/build.sh` → `build/sim/sim`
- `build/sim/sim 输出目录 起始模式 "3000:short,11000:long" 结束毫秒 [fps]` → 每帧一个 ppm
- `tools/sim/run_demo.sh` 录一段完整流程 → `art/sim-demo.mp4`、`art/sim-demo.gif`（关键帧 `art/sim-sheet.png`）：上电圣诞 → 短按出菜单 → 走到 4 日历 → 长按进入（重启）→ 短按出菜单 → 绕回 1 → 长按回到圣诞。

![模拟器](art/sim-demo.gif)

## 计划

1. **骨架**：屏幕点亮、单按键切换模式（每个模式先显示占位页）、NVS 记住模式、重启切换。
2. **模式 1 圣诞**：移植动画 + MP3 + DAC。
3. **模式 3 Claude**：BLE + Mac 守护进程 + 钩子（最实用，先做）。
4. ~~模式 2 蓝牙音箱~~（已去掉）。
5. **模式 4 日历**：Wi-Fi + 时间 + 天气 + 农历（全英文显示）。

## 相关

- 动画、屏幕驱动、MP3 播放：`~/ai_claude/esp32-c3-eyes`（v1.4.3）
- 板子登记：`~/ai_claude/boards`（这块板原来跑 esp32-server v1.1，烧之前先整片备份到 `/Volumes/SSD1G/download/esp32-backup/`）

### ~~麦克风 INMP441~~（2026-12-12 用户决定不装，下面只留作记录）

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
| WS2812B 灯带 | DIN ← 330 Ω ← GPIO22；5V/GND 直接接电源母线，并 1000 µF；用 **48 颗**（约 33 cm，用户 2026-12-13 定），固件估算电流封顶 1.2 A；颗数可在网页 🎄 标签页改 |

- 充电器至少 5 V 3 A（ESP32 ~0.5 A + 功放 ~0.8 A 峰值 + 灯带 1.2 A）。
- 灯效：圣诞跟音乐跳彩虹、Claude 状态色（工作橙、等你红闪、完成绿）、音箱音量条、日历按天气配色。

## 使用说明书（v0.11）

设置页「📖 Manual」标签显示详细说明书（English / 中文 / Українська，跟浏览器语言，可切换），每个功能都有屏幕截图和设置页截图。
说明书不在固件里，而在 `roms` 数据分区（256 KB）里，板子用 `/m/<文件名>` 提供（`main/manual.c`，html 以 gzip 存放）。

- 文字：`manual/manual-{en,zh,uk}.html`（HTML 片段，图片写 `/m/<名>`）
- 截图：`tools/manual_shots.sh` → `manual/img/`（屏幕来自模拟器 tools/sim，设置页截图用 headless Chrome 经本地代理加载本仓库的页面 + 板子的 API；需要板子在线，先在板子上放点示例待办/闹钟）
- 打包上传：`tools/push.sh manual`（`tools/make_manual.py` → build/manual.bin → `/api/part/roms`），不用刷固件
