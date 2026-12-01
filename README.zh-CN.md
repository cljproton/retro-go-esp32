# 目录
- [简介](#简介)
- [安装](#安装)
- [使用](#使用)
- [问题排查](#问题排查)
- [开发](#开发)
- [致谢](#致谢)
- [许可](#许可)

# 简介
Retro-Go 是一款在 ESP32 设备上玩复古游戏的固件，官方支持 ODROID-GO 和 MRGC-G32，其他设备请查看[这个列表](components/retro-go/README.md)。
项目由启动器和六个经过深度优化的应用组成，在保持兼容性的同时尽量压低 CPU、内存和闪存占用。

### 支持的游戏机：
- 任天堂：**NES、SNES（较慢）、Gameboy、Gameboy Color、Game & Watch**
- 世嘉：**SG-1000、Master System、Mega Drive / Genesis、Game Gear**
- Coleco：**Colecovision**
- NEC：**PC Engine**
- Atari：**Lynx**
- 其他：**DOOM**（支持 MOD）

### Retro-Go 特性：
- 游戏内菜单
- 收藏与最近游玩
- GB 调色板，RTC 调整与保存
- NES 调色板、PAL 游戏、NSF 支持
- 更多模拟器与应用
- 缩放与滤波选项
- 更好的性能与兼容性
- 加速 / 快进
- 可自定义启动器
- 封面图和存档快照预览
- 每款游戏支持多个存档槽
- Wi-Fi 文件管理器
- 以及更多功能！

### 截图
![Preview](assets/retro-go-preview.jpg)


# 安装

### ODROID-GO
  1. 从[发布页面](https://github.com/ducalex/retro-go/releases/)下载 `retro-go_1.x_odroid-go.fw`，复制到 SD 卡的 `/odroid/firmware` 目录。
  2. 按住 B 键开机。
  3. 在文件列表中选择 retro-go 并刷入。

### MyRetroGameCase G32 (GBC)
  1. 从[发布页面](https://github.com/ducalex/retro-go/releases/)下载 `retro-go_1.x_mrgc-g32.fw`，复制到 SD 卡的 `/espgbc/firmware` 目录。
  2. 按住 MENU 键（音量旋钮）开机。
  3. 在文件列表中选择 retro-go 并刷入。

### 其他设备
  1. 从[发布页面](https://github.com/ducalex/retro-go/releases/)下载对应设备的 .img 文件。
  2. 用 USB 线把设备连接到电脑。
  3. 用 esptool 刷入：
     - [命令行](https://github.com/espressif/esptool/releases/)：运行 `esptool.py write_flash --flash_size detect 0x0 retro-go_*.img`
     - [网页版](https://espressif.github.io/esptool-js/)：连接设备，点击 Erase Flash，选择 .img 文件并把地址设为 0x0，最后点击 Program

你的设备可能需要额外操作（比如开机时按住某个按键）、不同的 esptool 参数或特殊线缆。如果上面的步骤不起作用，可能需要向厂商询问如何刷入新固件！

如果你的设备还不受支持，或者没有对应的预编译版本，可以查看下方的[开发](#开发)章节了解如何自行编译。


# 使用

## 游戏封面与图片
游戏封面应放在 SD 卡根目录下的 `romart` 文件夹。你可以使用现成的[封面包](https://github.com/ducalex/retro-go-covers)。Retro-Go 也兼容旧版 Go-Play 的 romart 封面包。

你可以自行补充缺失的封面：创建一张 PNG 图片（160x168，8bit）。支持两种命名方式：
- 按文件名：`/romart/nes/Super Mario.png`（注意不要带 ROM 扩展名）
- 按 CRC32：`/romart/nes/A/ABCDE123.png`，其中 `nes` 与 ROM 所在文件夹同名，`ABCDE123` 是游戏的 CRC32（在启动器中按 A -> Properties 查看），`A` 是 CRC32 的首字符

_注意：CRC32 方式（现成封面包采用的就是它）比按文件名慢得多。当不同文件名的游戏拥有相同 CRC 时，这种方式很有用；但如果你自己制作封面，建议使用按文件名的方式，并删除 SD 卡上所有 CRC 命名的封面，以提高响应速度。_


## BIOS 文件
部分模拟器支持加载 BIOS。文件应按如下方式放置：
- GB：`/retro-go/bios/gb_bios.bin`
- GBC：`/retro-go/bios/gbc_bios.bin`
- FDS：`/retro-go/bios/fds_bios.bin`
- MSX：在 `/retro-go/bios/msx/` 目录中放入：`MSX.ROM` `MSX2.ROM` `MSX2EXT.ROM` `MSX2P.ROM` `MSX2PEXT.ROM` `FMPAC.ROM` `DISK.ROM` `MSXDOS2.ROM` `PAINTER.ROM` `KANJI.ROM`


## Game & Watch
游戏 ROM 需要用 [LCD-Game-Shrinker](https://github.com/bzhxx/LCD-Game-Shrinker) 打包，教程可以[看这里](https://gist.github.com/DNA64/16fed499d6bd4664b78b4c0a9638e4ef)。


## Wi-Fi
要使用 Wi-Fi，需要创建 `/retro-go/config/wifi.json` 配置文件。最多可以定义 4 个网络，然后在菜单中选择。文件内容如下：

````json
{
  "ssid0": "my-network",
  "password0": "my-password",
  "ssid1": "my-other-network",
  "password1": "my-password",
  "ssid2": "my-third-network",
  "password2": "my-password",
  "ssid3": "my-last-network",
  "password3": "my-password"
}
````

### 时间同步
时间同步在启动器成功连接网络后立即进行。
它通过 NTP 访问 `pool.ntp.org`，目前无法关闭。
时区可以在启动器的选项菜单中设置。

### 文件管理器
在 retro-go 的 about 菜单中可以查看设备 IP。然后在电脑上访问 http://192.168.x.x/ 即可打开文件管理器。

### 首次配网：通过 Web 界面
首次启动的设备会进入配网模式：Wi-Fi 名称（SSID）为 `RETRO-GO-SETUP`，局域网热点 IP 为 `192.168.4.1`。手机或电脑连接该网络后，在浏览器中打开 `http://192.168.4.1/`，即可通过 Web 界面扫描、保存 Wi-Fi 并自动连接。

保存后设备会自动连接路由器，配网状态会写入设备内部，无需手动编辑 `wifi.json`。

## 虚拟手柄
Retro-Go 支持用手机作为游戏手柄，通过局域网连接，提供两路输入，可同时使用：

- **DroidPad**：手机安装 DroidPad（F-Droid 上的 `Droid Pad`），新建控制面板，连接类型选 UDP，服务器地址填设备 IP，端口填 `12345`。
- **浏览器**：手机浏览器打开 `http://<设备IP>/`，页面上的触摸手柄会自动连接。

设备冷启动后会在屏幕上显示一次 IP 和连接地址，持续 5 秒；从启动器进入游戏属于软件重启，不会重复显示。若屏幕提示未开启 Wi-Fi，请先完成上面的 Wi-Fi 配网。

详细内容见 [VPAD.md](VPAD.md)。


## 外置 DAC 耳机
Retro-Go 支持 [ODROID-GO 外置 DAC 改造](https://github.com/backofficeshow/odroid-go-audio-hat)，可以通过耳机获得高品质音频。在菜单 `Audio Out: Ext DAC` 中切换即可。

<details>
  <summary>引脚定义</summary>

  | GO 引脚 | PCM5102A 引脚 |
  |--------|---------|
  | 1 | GND |
  | 2 | - |
  | 3 | LCK |
  | 4 | DIN |
  | 5 | BCK |
  | 6 | VIN |
  | 7 | - |
  | 8 | - |
  | 9 | - |
  | 10 | - |
</details>


# 问题排查

### 黑屏与启动循环
Retro-Go 通常能自动检测并处理应用崩溃和卡死。但如果真的陷入启动循环，可以在开机时按住 `DOWN` 键返回启动器。

### 音质
GO 上的音量衰减不太准确，高音量偏大，低音量则因 DAC 分辨率而失真。一个快捷的改善办法是剪断一根扬声器线，串联一个 `33 Ohm（左右）` 电阻。焊接更好，但不焊也行，把线拧紧就够了。
[更复杂的方案看这里。](https://wiki.odroid.com/odroid_go/silent_volume)
也可以改用上面提到的耳机 DAC 改造。

### Game Boy SRAM
在 Retro-Go 中，存档快照是最可靠、体验最好的存档方式。不过如果你需要或想要 SRAM 存档，请继续看下去。SRAM 格式兼容 VisualBoyAdvance，因此可以用来导入或导出存档。

你可以在选项菜单中设置自动保存 SRAM。延迟越长，卡顿越少，但断电太快会丢失数据。另外要注意，*恢复*游戏时如果有存档快照，Retro-Go 会优先使用它。

### ZIP 文件
现在大多数 Retro-Go 应用都支持 ZIP 文件。ZIP 压缩包里应该只包含一个 ROM 文件，不要放其他东西。ZIP 支持还取决于可用内存，较大的 ROM 在某些设备上可能无法加载。

### SD 卡
刷机时请务必使用带 VFS 分区的镜像（`-fatsize=4M`）。忘记该参数会导致镜像缺少分区，SD 卡挂载会失败。

### Web 界面
首次配网通过 `http://192.168.4.1/` 访问。旧固件在此崩溃，新固件已修复任务栈问题，请升级固件。


# 开发
如果你想构建或修改 Retro-Go，可以参考以下文档：

- 构建说明：[BUILDING.zh-CN.md](BUILDING.zh-CN.md)
- 主题制作说明：[THEMING.zh-CN.md](THEMING.zh-CN.md)
- 移植说明：[PORTING.zh-CN.md](PORTING.zh-CN.md)
- 翻译说明：[LOCALIZATION.zh-CN.md](LOCALIZATION.zh-CN.md)


# 致谢
- NES/GBC/SMS 模拟器以及基础库最初来自官方 Go-Play 固件的 [Triforce 分支](https://github.com/othercrashoverride/go-play/)，由 crashoverride、Nemo1984 和许多其他开发者完成。
- 启动器的设计最初借鉴/复制自 [pelle7 的 go-emu](https://github.com/pelle7/odroid-go-emu-launcher)。
- PCE-GO 是 [HuExpress](https://github.com/kallisti5/huexpress) 的分支，过程中参考了 [pelle7 的移植版](https://github.com/pelle7/odroid-go-pcengine-huexpress/)。
- Lynx 模拟器移植自 [libretro-handy](https://github.com/libretro/libretro-handy)。
- SNES 模拟器移植自 [Snes9x 2005](https://github.com/libretro/snes9x2005)。
- DOOM 引擎移植自 [PrBoom 2.5.0](http://prboom.sourceforge.net/)。
- Genesis 模拟器移植自 bzhxx 的 [Gwenesis](https://github.com/bzhxx/gwenesis/)。
- Game & Watch 模拟器移植自 bzhxx 的 [lcd-game-emulator](https://github.com/bzhxx/lcd-game-emulator)。
- MSX 模拟器移植自 Marat Fayzullin 的 [fMSX](https://fms.komkon.org/fMSX/)。
- PNG 支持由 [lodepng](https://github.com/lvandeve/lodepng/) 提供。
- PCE 封面图来自 [Christian_Haitian](https://github.com/christianhaitian)。
- 部分图标来自 [Rokey](https://iconarchive.com/show/seed-icons-by-rokey.html)。
- 背景图片来自 [es-theme-gbz35](https://github.com/rxbrad/es-theme-gbz35)。
- 特别感谢 [RGHandhelds](https://www.rghandhelds.com/) 和 [MyRetroGamecase](https://www.myretrogamecase.com/) 赠送 [G32](https://www.myretrogamecase.com/products/game-mini-g32-esp32-retro-gaming-console-1) 设备。
- 感谢 [ODROID-GO](https://forum.odroid.com/viewtopic.php?f=159&t=37599) 社区对 retro-go 开发的支持。


# 许可
本项目除以下组件外，全部采用 [GPLv2 许可证](COPYING)：
- fmsx/components/fmsx（MSX 模拟器，自定义非商业许可）
- handy-go/components/handy（Lynx 模拟器，zlib）
