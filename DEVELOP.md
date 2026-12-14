# 开发指南：在新电脑上搭环境、改代码、升级板子、发版本

适用于 macOS（Intel / Apple Silicon）和 Linux。Windows 请用 WSL2（USB 刷机要另外转发串口，不推荐）。

## 1. 十分钟搭好（新电脑）

```sh
git clone https://github.com/tomdiynew/st-cousin.git   # 私有仓库：先 gh auth login 或配好 GitHub 凭据
cd st-cousin
tools/setup.sh            # 加 --hook 顺便把这台电脑的 Claude Code 状态接到板子上
```

`tools/setup.sh` 做五件事，重复运行也安全：

| 步骤 | 内容 |
|---|---|
| 1 | 检查 git、python3、cmake、curl（缺了会告诉你怎么装） |
| 2 | 没有 ESP-IDF 就装 **v6.1** 到 `~/esp/esp-idf`（约 2 GB，10 分钟左右）；已有就用 `$IDF_PATH` 或 `~/esp/esp-idf` |
| 3 | 生成不进 git 的秘密文件：`.admin_token` 和 `main/secrets.h`（见第 2 节） |
| 4 | 第一次编译固件 → `build/st_cousin.bin` |
| 5 | 编译模拟器 → `build/sim/sim` |

搭好后，电脑和板子连同一个 Wi-Fi，试一下：

```sh
tools/push.sh info        # 显示版本、模式、IP，说明能连上板子
```

## 2. 秘密文件（不进 git，换电脑要自己带过去）

| 文件 | 作用 | 怎么来 |
|---|---|---|
| `.admin_token` | Wi-Fi 升级的口令，`tools/push.sh` 用它 | **必须和板子上固件里的一样**。从老电脑拷过来：`scp 老电脑:ai_claude/st-cousin/.admin_token .` |
| `main/secrets.h` | 编进固件：`ADMIN_TOKEN`（同上），可选 `WIFI_SSIDS` / `WIFI_PASS`（第一次开机自动加入的网络） | setup.sh 按 `.admin_token` 生成（不带 Wi-Fi）。模板：`main/secrets.h.example` |
| `.board_ip` / `.board_mac` | 板子地址缓存 / 换了板子时写它的 MAC | 自动生成；新板子：`echo aa:bb:cc:dd:ee:f > .board_mac`（按 macOS arp 的写法，去掉前导 0） |

- 新电脑上要是生成了**新**口令，板子上的旧固件不认它，第一次只能用 USB 刷（第 5 节）。所以最好把老口令拷过来。
- Wi-Fi 不用写进固件：板子 1 分钟连不上网就开自己的热点 **st-cousin**，手机扫屏幕上的二维码设置；已连上时在设置页 🌐 标签里加网络。

## 3. 日常开发

```sh
. ~/esp/esp-idf/export.sh          # 每个新终端一次（idf.py 才能用）
# 改 main/*.c ……
tools/sim/build.sh && build/sim/sim /tmp/f 3 "1000:right,2000:back" 3000 5   # 在电脑上看画面（ppm 帧）
tools/push.sh fw                   # 编译 + 通过 Wi-Fi 升级板子（不用插线）
curl http://st-cousin.local/api/log   # 看日志：重启原因 + 上次和这次启动的日志
```

| 命令 | 作用 |
|---|---|
| `tools/push.sh info` | 版本、模式、程序槽、剩余内存、IP |
| `tools/push.sh fw` | 编译并 OTA 升级；新固件 15 秒内在 Wi-Fi 上确认，3 分钟没连上自动退回旧版本 |
| `tools/push.sh manual` | 只更新说明书（`manual/*.html` 和图片 → `roms` 分区），不动固件 |
| `tools/push.sh song x.mp3` | 换圣诞歌（≤ 576 KB，建议 16 kHz 单声道） |
| `HOST=st-cousin.local tools/push.sh …` | 自动找板子失败时直接指定地址（或 IP） |
| `tools/manual_shots.sh` | 重新生成说明书里的截图（要板子在线） |
| `tools/sim/run_demo.sh` | 录模拟器演示 → `art/sim-demo.gif` |

板子在设置页 **http://st-cousin.local**（没有 mDNS 的系统用 IP）。网页可以设密码（System → Password）；忘了就在板子上按住 OK 8 秒开设置热点，热点开着时不要密码。模拟器跑的是真实固件代码，只是没有声音和网络，参数见 README「模拟器」。

## 4. 版本号和发布

1. 改 `CMakeLists.txt` 里的 `PROJECT_VER`（小改动加第三位，新功能加第二位）。
2. 提交信息以 `vX.Y.Z: 改了什么` 开头，末尾加 Co-Authored-By 行；`git push`。
3. `tools/push.sh fw` 装到自己的板子，确认没问题。
4. `tools/release.sh`：打 `vX.Y.Z` 标签、用**公开配置**编译、在 GitHub 建 release 并上传：
   - `st_cousin-vX.Y.Z-full.bin`：新板子 USB 整片烧录用；
   - `st_cousin-vX.Y.Z-ota.bin`：已经跑 st-cousin 的板子用；
   - `manual-vX.Y.Z.bin`：说明书包；`SHA256SUMS.txt`。

   release 里的固件**不含** Wi-Fi 密码，升级口令是公开的 `st-cousin`；自己用的板子请用自己编译的固件（私有口令）。`tools/release.sh --dry` 只编译不上传。

v0.1.0 到现在的每个版本都有标签和 release（老版本只有源码和说明）：`git checkout v0.13.0` 可以回到任意版本。

## 5. 什么时候需要 USB

只有三种情况：板子是新的 / 改了分区表（`partitions.csv`）/ 固件坏到连不上 Wi-Fi。开发板是 CP2102，串口在 macOS 上叫 `/dev/cu.usbserial-*`，Linux 上 `/dev/ttyUSB0`。

```sh
. ~/esp/esp-idf/export.sh
idf.py -p /dev/cu.usbserial-0001 -b 460800 flash     # 刷 bootloader + 分区表 + 固件
idf.py -p /dev/cu.usbserial-0001 monitor             # 看实时日志（只能 115200）
# 或者直接用 release 的整片文件：
python -m esptool --chip esp32 -p /dev/cu.usbserial-0001 -b 460800 write-flash 0x1000 st_cousin-vX.Y.Z-full.bin
```

- 刷完后 `tools/push.sh manual`（说明书）和 `tools/push.sh song x.mp3`（歌）通过 Wi-Fi 补上。
- 别同时插开发板 USB 和外接 5V 电源（或者先关掉总电源开关）。
- 刷机前按住 BOOT 再插 USB 一般不需要，CP2102 会自动进下载模式。

## 6. Claude Code 状态（任何电脑）

```sh
ST_COUSIN=st-cousin.local tools/claude/install.sh      # 卸载：tools/claude/install.sh --remove
# 没有这个仓库的电脑（比如送给别人的板子）：板子自己提供 hook，网页 🤖 Claude 页有一键复制的命令：
# curl -s http://<板子IP>/m/claude-install.sh | ST_COUSIN=<板子IP> sh
# 改了 tools/claude/ 里的文件后要 tools/push.sh manual，板子上的那份才会更新
```

改的是 `~/.claude/settings.json`（会先备份），新开的 Claude Code 会话就会显示在板子上。只发会话编号、事件、项目文件夹名和工具名；不走 USB，电脑在别的网络时板子收不到，Claude 照常工作。板子最多同时跟踪 4 个会话。

## 7. 目录

| 路径 | 内容 |
|---|---|
| `main/` | 固件：`main.c`（主循环、按键分发）、`modes.c`（8 个模式）、`panel.c` + `mode_panels.c`（长按 OK 的设置面板）、`menu.c`、`calendar.c`、`claude.c`、`todo.c`、`alarm.c`、`trello.c`、`sites.c`、`auth.c`（网页密码）、`song.c`/`beeper.c`/`audio_out.c`（声音）、`net.c`（网页和 API）、`wifi.c`、`button.c`、`board.h`（**所有引脚**） |
| `main/www/index.html` | 设置网页（编进固件） |
| `components/esp_lcd_gc9306` | 屏幕驱动（GC9306 / GC9307 自动识别） |
| `manual/` | 用户说明书（只有英文和中文）+ 图片，`tools/make_manual.py` 打包 |
| `tools/` | `setup.sh`、`push.sh`、`release.sh`、`sim/`（模拟器）、`claude/`（hook）、`manual_shots.sh` |
| `docs/` | 接线图（`wiring.html`）、外壳草图（`enclosure.html`），都会嵌进计划页 |
| `plan/` | 计划页：`tasks.json` → `python3 plan/build_plan.py` → `plan.html` |
| `partitions.csv` | 4 MB：nvs、两个 1.56 MB 程序槽、歌（576 KB）、说明书（256 KB） |

## 8. 常见问题

- **`tools/push.sh` 找不到板子**：先看板子屏幕上是不是在设置热点；能打开 http://st-cousin.local 就用 `HOST=st-cousin.local tools/push.sh …`。macOS 第一次可能要在「系统设置 → 隐私与安全性 → 本地网络」里允许终端。
- **`401` / 口令错误**：`.admin_token` 和板子固件里的不一样，见第 2 节。网页设了密码时，curl 要带 `-H "X-Token: $(cat .admin_token)"`（开发版固件才认；发布版的公开 token 不能绕过密码）。
- **编译报一堆奇怪的错**：确认是 ESP-IDF v6.1（`git -C ~/esp/esp-idf describe --tags`），删掉 `build/` 重来；`sdkconfig` 不进 git，会从 `sdkconfig.defaults` 重新生成。
- **开机就自动打开圣诞放歌**：OK 键（GPIO21）那根线接错、一直是按下状态。4 脚按键要接对角两脚。v0.14.1 起开机时已经按下的键会被忽略。
