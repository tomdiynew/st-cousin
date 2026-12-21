# st-cousin（桌面小伙伴；2026-12-09 由 esp32-desk-buddy 改名）

> **在新电脑上开发 / 升级板子 / 发版本：看 [DEVELOP.md](DEVELOP.md)**（`tools/setup.sh` 一键搭环境）。用户说明书：`manual/`，也在板子设置页的 📖 标签里。各版本固件：GitHub Releases。

经典 ESP32（ESP32-WROOM-32，`a4:cf:12:81:71:04`）+ 1.5" 240×280 屏（FPC-1502401 / GC9306，和 C3 眼睛板同一块）+ 功放（首选 MAX98357A I2S 模块，备选手上的 HAA8002D）。
四个前面板按键（◀ GPIO32、▶ GPIO25、OK GPIO21 = BOOT、返回 GPIO19；v0.35.0 起只支持四键，单键用法已删除）+ 48 灯 WS2812B 灯带（GPIO22）。**屏幕上的文字全部用英文**（用户 2026-12-06），不带中文字库。

| 模式（菜单顺序 = NVS 里的编号） | 内容 | 网络 |
|---|---|---|
| 0 圣诞 | 圣诞老人弹吉他跳舞 + Feliz Navidad，灯带随音乐 | 不需要 |
| 1 Claude | 电脑上 Claude Code 的状态 → 表情 + 灯带 + 提示音（最多 4 个会话） | Wi-Fi（hook 直接 POST 到板子） |
| 2 日历 | 时间、日期、周数、天气 + 五天预报、节日倒数、待办 | Wi-Fi（SNTP + Open-Meteo） |
| 3 待办 | 待办清单（网页编辑） | 网页 |
| 4 游戏 | Snake、Bricks、Blocks | 不需要 |
| 5 护眼灯 | 灯带当暖白台灯 + 20-20-20 休息提醒 | 不需要 |
| 6 Trello | QA 台、QA 队列、各列数量、最多 4 张关注卡片（每分钟） | Wi-Fi（HTTPS 直连 Trello） |
| 7 网站监控 | 最多 12 个网站，每 N 分钟检查，挂了响 + 灯带变红 | Wi-Fi（HTTP/HTTPS） |
| 任何模式 | 闹钟 + 倒计时（菜单卡片 ⏰ Alarms），灯光设置（菜单卡片 💡 Lights） | 对时 |

状态：v0.34.1（2026-12-14）。各版本见 git tag / GitHub Releases。

> 计划 + 直观接线图（ESP32 俯视图，30/38 针可切换）合在一页：https://claude.ai/artifact/CZ5vSQoKKWe132yH6BduR6（源：`plan/` + `docs/wiring.html`）

## 按键

| | 在模式里 | 在菜单里 |
|---|---|---|
| OK 短按 | 打开菜单 | 打开选中的模式 / 卡片 |
| **OK 长按** | **这个模式的设置面板**（v0.34 起，见下） | 打开 |
| ◀ ▶ | 模式内上一个 / 下一个（日历画面、待办页、Claude 会话、圣诞音量…） | 左右滑 |
| 返回 | 回菜单 | — |
| 按住 OK 8 秒 | 打开 Wi-Fi 设置热点 | |
| 闹钟响时 | 任意键停止，按住 OK = 5 分钟后再响 | |

- v0.35.0 删除了单键用法（双击、自动切换、System 页的 Buttons 卡片、面板里的 Next session / view / page 行）；BOOT 键和 OK 同作用。
- 进入别的模式 = 把它写进 NVS（键 `once`）后**重启**（约 2 s）：WROOM-32 没有 PSRAM，每次只启动当前模式需要的东西。
- 开机按着的键会被忽略（v0.14.1）。按住 BOOT 再上电 = 烧录模式。

### 设置面板（v0.34.0，`main/panel.c` + `main/mode_panels.c`）
每个模式（游戏除外）长按 OK 打开自己的设置面板：模式自己的设置 + 它的灯光 + 它的声音；原来长按的功能（再放一遍、下一个画面、下一页、立即刷新、立即检查、下一个会话）变成面板里的 **Go** 行。OK 下一行，◀ ▶ 改值（声音、灯光马上试听 / 预览），返回保存关闭。新模式要加面板：在 `mode_panels.c` 写 `prow_t` 数组并加进 `g_panels[]`。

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
| **0** | BOOT 键（和 OK 同作用） |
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

## 设置网页

- 打开 **http://<板子 IP>**（或 http://st-cousin.local）。页面在固件里（`main/www/index.html`）。
- v0.32 起：白色侧边栏（Modes / Board / Help 三组，线条图标，选中项浅蓝），浅色主题、蓝色主色 #15bbf0；手机上侧边栏收成 ☰ 抽屉。站点名和标志都是 st-cousin 自己的。
- 分页：Modes 组 = Christmas、Claude Code、Calendar、Trello、Site monitor、To-do、Lights、Alarms（v0.35.0 起 Lights / Alarms 归到 Modes）；Board 组 = System（v0.34.1 起 Wi-Fi 的添加 / 删除也在 System 最上面；旧链接 `#wifi` 自动跳到 System）、Manual。
- Claude 页的安装命令用板子当前的真实 IP；没联网、在设置热点上或拿不到 IP 时显示 `{your IP}`。说明书里的 `{your IP}` 也在加载时换成板子的 IP。
- 设置存在 NVS `buddy`（`main/settings.c`）；接口 `GET/POST /api/settings`、`POST /api/action?do=mode&m=N|replay|restart|setup`。

### 密码（v0.32.0，`main/auth.c`）
- 可选。System → Password 设置 / 修改 / 删除；设了以后新浏览器先看到 “Sign in to st-cousin” 登录页，cookie `stc` 一年有效；改密码 = 其他浏览器全部退出。
- 密码只存加盐 SHA-256（2000 轮）；连续错 5 次锁 60 秒。
- 不需要登录：`/`、`/api/info`、`/m/*`（说明书 + hook 安装脚本）、Claude hook 的事件 POST。开发版固件里请求头 `X-Token: <.admin_token>` 也能通过（`tools/push.sh` 用它）；发布版的 token 是公开的 `st-cousin`，所以设了密码后不能用它绕过。
- 忘了密码：板子上按住 OK 8 秒打开设置热点，热点开着时页面不要密码。

## Wi-Fi 设置（v0.8.0 起，不再写死在固件里）

- 记住最多 **5 个** Wi-Fi（NVS `wifi`/`nets`），开机连能找到的那个。第一次开机从 `secrets.h` 导入原来的网络（A15 热点、Redmi2、TomPixel9、Redmi7）。
- **换网络**：页面 ⚙️ System 最上面的 Wi-Fi 卡片 → 扫描 → 点一个 → 输密码 → 连接。板子先试新的，连上才保存（排第一）；连不上 20 秒内自动回到原来的网络（实测 12 秒）。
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
- **定格动画（v0.25.0-steps）**：屏没接 TE 脚，横屏时送图方向和屏的扫描方向垂直，动画会斜着撕裂。现在圣诞老人、S/T、小怪物、雪花、星星都只在每 `DANCE_STEP_MS`（125 ms，每拍 4 个姿势，拍子落在台阶上）变一次，中间画面完全不动；`main.c` 每条（40 行）算个哈希，和上次送出去的一样就不送，所以静止时没有 SPI 传输，也就不会撕裂，只在变的那一下可能闪一次。所有模式都受益（日历、待办这种静态画面基本不送）。日志多了一项 `frames/s changed (sent)`。`DANCE_STEP_MS 0` = 以前的连续动画。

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
- 屏幕：robot-eyes（`main/robot_eyes.c`，拷自 tomdiynew/robot-eyes 5d82f78）。Working = 四处看 + 工具名；Needs you! = 惊讶 + 橙框闪；Done = 开心（8 秒后眨眼）；5 分钟没动静 = 疑惑 "Quiet..."；10 分钟 = 睡。最多 4 个会话，显示最急的，右上 "+N"；◀ ▶ 换会话。声音（v0.33）：什么时候响（关 / 两种 / 只在需要你时 / 只在完成时）+ 单独音量（NVS `csnd`、`cvol`），网页和设置面板都能改。

### 4 待办 + 闹钟（v0.10.0 起）
- 待办：20 条 × 46 字母（只能英文），NVS `todo`；设置页增删、勾选、上移、清除已完成。屏幕：模式 4「To-do」，也是日历的第 4 个画面；多于 7 条时 ◀ ▶ 翻页。
- 闹钟：6 个，时间 + 星期（不选 = 一次性，响后自动关）+ 标签，NVS `alarms`。任何模式都检查；响铃时全屏铃铛 + 嘀嘀声（30 秒内渐响，最多 3 分钟），短按停、长按贪睡 5 分钟。圣诞歌在响铃时暂停（`main/beeper.c` 的 `g_audio_hold`）。设置页可测试、调音量（默认 60 %）。
- 对时和天气现在所有模式都跑（闹钟要时间）。

### 6 Trello（v0.28–v0.31，`main/trello.c`、`trello_ui.c`）
- 板子自己用 HTTPS 访问 api.trello.com（证书包 + 交叉签名根证书），只在这个模式下每 5 分钟取一次。key + token 只存在 NVS `trello`，网页只写不读。token 是只读的。
- 按列名关键词把每列归到流程的某一步（网页可改）；QA 台、QA 队列（按等待天数着色）、各列分页。
- **关注卡片**（v0.31）：网页粘贴卡片链接（最多 4 张，NVS `watch` 存短链接 id），每分钟取一次 `cards/<id>?list=true&actions=…`：名称、所在列、几天没动、截止日期、最近两条移动 / 评论。卡片被移动时响一声并跳到它（开关 + 音量 NVS `tsnd`、`tvol`）。
- 坑：请求 URL 原来只有 300 字节，带 token 的长 URL 被截断 → Trello 回 “invalid app token”；现在 600 字节，太长就报错不发。

### 7 网站监控（v0.30，`main/sites.c`、`sites_ui.c`）
- 网页编辑最多 12 个网站（NVS `sites`），每 N 分钟（默认 10）在这个模式下检查：状态码 < 400 或 401/403 = 正常；失败 5 秒后再试一次才算挂。
- 挂了：提示音（关 / 挂了时 / 挂了和恢复时，单独音量）+ 灯带变红（可关）。
- 坑：Cloudflare 的站点证书链经 GTS Root R4 交叉签到 GlobalSign Root CA，需要 `CONFIG_MBEDTLS_CERTIFICATE_BUNDLE_CROSS_SIGNED_VERIFY=y`；TLS 内存不够要 `CONFIG_MBEDTLS_DYNAMIC_BUFFER=y`，Trello / Sites 的大缓冲只在用的时候 malloc。

### 调试
- `curl http://<板子>/api/log`：重启原因 + 上次启动的最后 3 KB 日志（RTC 内存，崩溃也不丢）+ 这次的日志。

## 屏幕撕裂：两个方案（2026-12-13）

这块屏原生是竖屏（240×280），我们横过来用。板子按横屏的行写屏，等于按屏的列写，和屏自己的扫描方向垂直；屏也没有接 TE 同步脚。结果是动的画面（圣诞老人跳舞）斜着撕裂，看起来一闪一闪。两个软件方案都做了，并在板子上比较过：

- **A 定格（`tear-steps`，现在用的，用户 2026-12-13 选定）**
  - `dance.c` 的 `DANCE_STEP_MS = 125`：圣诞动画每秒只变 8 次（每拍 4 个姿势），中间完全不动；设成 0 回到连续动画。
  - `main.c` 给每条（40 行）算哈希，和上次发出去的一样就不再发。画面不变时不写屏，也就不撕裂；所有模式都受益。
  - 日志：`30 fps, draw 24 ms + wait 1 ms, 8 frames/s changed (sent)`。
  - 代价：动作是一格一格的，雪一跳一跳；每变一格仍整屏重发，那一下可能还有一点撕裂。
- **B 顺着扫描方向写（`tear-native` 分支，保留未合并）**
  - 每帧画 7 条竖带（横屏 40 列 × 240 行），转置成屏原生的行发出去，MADCTL 不再交换行列（0x08，翻转 0xC8）。gfx/ui 全部加了 x 裁剪（`gfx_x0/x1/stride`、`GFX_ROW`、`GFX_FIRST`）。开关 `LCD_NATIVE_SCAN`。
  - 斜撕裂变成一条直缝，动画保持流畅；但板子上只有 22.7 fps（画一帧 35 ms，原来 26 ms）。
  - 以后 main 上新写的绘图代码，合并进 B 时凡是直接写缓冲区的地方都要改用 `GFX_ROW` 并裁剪。
- 两个可以叠加（B 的写屏方向 + A 的“不变不发”），没试。真正根治要接屏的 TE 脚。
- 模拟器回归：`tools/sim/regress.sh 目录`（`SIM_VCLOCK=1` 虚拟时钟，19 个场景 710 帧，逐像素对比）。

## 模拟器（Mac 上看效果）

`tools/sim/` 在 Mac 上跑**真实固件代码**（main.c、modes.c、dance.c、ui/gfx 原样编译），只把 ESP-IDF 换成替身（`tools/sim/stub/`）：屏幕写到 280×240 图片，按键来自脚本，`esp_restart()` 会按 NVS 里存的模式重新启动程序，和板子一样（没有声音和网络）。

- `tools/sim/build.sh` → `build/sim/sim`
- `build/sim/sim 输出目录 起始模式 "3000:short,11000:long" 结束毫秒 [fps]` → 每帧一个 ppm
- `tools/sim/regress.sh 目录`：用虚拟时钟（`SIM_VCLOCK=1`，每帧正好 33 ms，两次运行画面完全一样）把所有模式和浮层各录一段；改绘图代码前后各跑一次，`diff -r 前 后` 看哪些帧变了。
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
| 船型开关（3 脚 SPST） | **只管灯带**（2026-12-21）：USB-C 电源座 +5V → 5V 母线 → ESP32 5V/VIN；功放 Vin 只接开发板的 5V 针脚，和开关无关；母线 → 开关 → 灯带 5V。第三脚（指示灯）不接。关掉开关灯带断电，板子照常工作；刷机插电脑时拔掉 USB-C 电源 |
| 6×6 两脚按键 | GPIO21 ↔ GND，和 BOOT 同作用（`BOARD_BTN2`）；可再加一个 EN ↔ GND 当复位键 |
| WS2812B 灯带 | DIN ← 330 Ω ← GPIO22；5V/GND 直接接电源母线，并 1000 µF；用 **48 颗**（约 33 cm，用户 2026-12-13 定），固件估算电流封顶 1.2 A；颗数可在网页 🎄 标签页改 |

- 充电器至少 5 V 3 A（ESP32 ~0.5 A + 功放 ~0.8 A 峰值 + 灯带 1.2 A）。
- 灯效：圣诞跟音乐跳彩虹、Claude 状态色（工作橙、等你红闪、完成绿）、音箱音量条、日历按天气配色。

## 使用说明书

设置页「Manual · 说明」显示详细说明书，**只有 English 和中文**（2026-12-14 用户：乌克兰语去掉，不做其他语言），跟浏览器语言，可切换；每个功能都有屏幕截图和设置页截图。
说明书不在固件里，而在 `roms` 数据分区（256 KB，现在用了约 94 %）里，板子用 `/m/<文件名>` 提供（`main/manual.c`，html 以 gzip 存放）。

- 文字：`manual/manual-{en,zh}.html`（HTML 片段，图片写 `/m/<名>`；写 `{your IP}` 的地方在网页上自动换成板子的 IP）
- 截图：`tools/manual_shots.sh` → `manual/img/`（屏幕来自模拟器 tools/sim，64 色 PNG；设置页截图用 headless Chrome 经本地代理加载本仓库的页面 + 板子的 API（带 `.admin_token`，所以设了密码也行），400 px 宽 WebP q35）
- 打包上传：`tools/push.sh manual`（`tools/make_manual.py` → build/manual.bin → `/api/part/roms`），不用刷固件
