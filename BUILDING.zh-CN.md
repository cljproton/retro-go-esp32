# 目录
- [构建 Retro-Go](#构建-retro-go)
- [移植 Retro-Go](#移植-retro-go)
- [IDE 支持](#ide-支持)


# 构建 Retro-Go

## 前置要求
你需要一个可用的 [esp-idf](https://docs.espressif.com/projects/esp-idf/en/release-v4.4/esp32/get-started/index.html#get-started-get-prerequisites) 环境，支持 4.4 至 6.1 版本。

_注：从 retro-go 1.44 开始我使用 4.4.8。1.35 到 1.43 用的是 4.3，1.20 到 1.34 用的是 ESP-IDF 4.1。_

使用 ESP-IDF 6.x 时，超频功能会被禁用（ROM `i2c` 辅助函数不再导出），内置 DAC 音频驱动也不可用，请改用外置 I2S DAC。

### ESP-IDF 补丁
要获得完整功能，可能需要给 esp-idf 打补丁。补丁位于 `tools/patches`，可以应用到全局 esp-idf 安装中，不会影响你的其他项目或设备。
- `sdcard-fix`：ODROID-GO（及其克隆机）必打。
- `panic-hook`：用于帮助上报 bug，见下方的 `抓取崩溃日志`。可选，但建议打上。


## 获取代码
推荐用 git，也可以从项目主页下载 zip 解压。Retro-Go 没有外部依赖。

retro-go 通常有两个活跃分支：
- `master` 保存最近一次发布的代码，一般经过测试、可以正常工作。
- `dev` 是开发中的代码，会在下次发布时合并进 master，往往未经测试。

`git clone -b <branch> https://github.com/ducalex/retro-go/`


## rg_tool.py
ESP-IDF 的 `idf.py` 无法在一个项目里管理多个应用（构建多应用镜像、刷到正确的分区、单条命令构建等），因此必须使用 `rg_tool.py`。它会把正确的参数传给 `idf.py` 和其他工具。

为简洁起见，本文列出的命令都省略了你可能需要的额外参数，例如 `--target` 和 `--port`。这两个参数也可以通过环境变量 `RG_TOOL_TARGET` 和 `RG_TOOL_PORT` 指定。

运行 `python rg_tool.py --help` 查看所有可用的参数和命令。


## 构建全部应用并生成固件镜像
- 生成 `.fw` 文件，供 odroid-go-firmware 或 odroid-go-multi-firmware 从 SD 卡安装：\
    `python rg_tool.py build-fw` 或 `python rg_tool.py release`（全新构建）
- 生成 `.img` 文件，供 esptool.py 通过串口刷入：\
    `python rg_tool.py build-img` 或 `python rg_tool.py release`（全新构建）

如果只想构建部分应用，可以指定应用名，例如只构建启动器 + DOOM：
1. `python rg_tool.py build-fw launcher prboom-go`

注意，名为 `retro-core` 的应用包含以下模拟器：NES、PCE、G&W、Lynx 以及 SMS/GG/COL，这些模拟器不能单独选择。打包的原因是体积：它们合起来只有 700KB，而单独构建时接近 3MB。


## 首次刷入镜像
成功构建镜像文件（`.img` 或 `.fw`）后，需要把它刷进设备。

用 `rg_tool.py` 刷入 `.img` 文件：
```
python rg_tool.py --target (target) --port (usbport) install (apps)
```

用 `esptool.py` 刷入 `.img` 文件：
```
esptool.py write_flash --flash_size detect 0x0 retro-go_*.img
```

刷入 `.fw` 文件：

步骤取决于你的设备，请参考 [README.md](README.md#installation)。


## 快速开发：单独构建、刷入和监控应用
完整 Retro-Go 镜像至少要刷入一次（见上一节）。之后可以只刷入和监控单个应用，以缩短开发时间。

1. 刷入：`python rg_tool.py --port=COM3 flash prboom-go`
2. 监控：`python rg_tool.py --port=COM3 monitor prboom-go`
3. 先刷入再监控：`python rg_tool.py --port=COM3 run prboom-go`


## Windows
在 Windows 上运行 `./rg_tool.py ...` 可能调用错误的 Python 解释器（导致构建失败），甚至什么都不做。遇到这种情况请改用 `python rg_tool.py ...`。


## 修改启动器的图片
启动器用到的所有图片（页眉、logo）都在 `themes/default`。修改后必须运行 `tools/gen_images.py` 重新生成 `launcher/main/images.c`。图片格式见 [THEMING.md](THEMING.zh-CN.md)。


## 更新翻译
添加新菜单项或屏幕提示时需要翻译。Retro-Go 采用类似 gettext 的机制，开发者只需把字符串用 `_(...)` 包起来。添加实际译文的方法见 [LOCALIZATION.md](LOCALIZATION.zh-CN.md)。


## 抓取崩溃日志
发生 panic 时，Retro-Go 可以把调试信息保存到 `/sd/crash.log`。这样用户无需安装驱动和串口工具，也能取回回溯信息（通常还不止这些）。实现方式是给 esp-idf panic 的 putchar 安装一个弱钩子，把每个字符存进 RTC RAM；系统重启后再把数据搬到 SD 卡。启用该功能的 esp-idf 小补丁在 tools/patches 中。

要解析回溯信息，需要对应应用的 elf 文件。如果已经丢失，可以用**相同的 esp-idf 和 retro-go 版本**重新构建应用，再运行 `xtensa-esp32-elf-addr2line -ifCe app-name/build/app-name.elf`。



# 移植 Retro-Go

## ESP32
将 Retro-Go 移植到新 ESP32 设备的方法见 [PORTING.md](PORTING.zh-CN.md)。

## 其他架构
我不打算在这个仓库里维护非 ESP32 的移植版，但如果你希望自己的移植更容易一些，可以告诉我，我会做一些小改动。Retro-Go 的最低要求大致是：
- 处理器：200Mhz 32 位小端
- 内存：2MB
- 编译器：C99（handy-go 需要 C++03）

虽然所有应用都针对我们的受限环境做了大量修改甚至重新设计，但我们始终注意把 Retro-Go 和 ESP32 相关的代码限制在各自的移植文件（main.c）里，方便你在自己的代码库中复用。



# IDE 支持

## VS Code
Retro-Go 自带一个 VS Code 工作区文件，包含 C/C++ 扩展的配置。

要让智能提示正常工作，你需要在*全局*配置文件中定义几个路径：

````json
    "retro-go.sdk-path": "C:/espressif/frameworks/esp-idf-v5.0.4",
    "retro-go.tools-path": "C:/espressif/tools/xtensa-esp32-elf/esp-2021r2-patch3-8.4.0/xtensa-esp32-elf",
````

目前不支持 Clangd，因为我还没找到能让它在多文件夹工作区里正常工作的办法。
