# 目录
- [前置要求](#前置要求)
- [设备目标](#设备目标)
- [移植](#移植)
- [打补丁](#打补丁)


# 简介
本文档介绍如何为新的 ESP32 设备（retro-go 称之为 *target*，即设备目标）添加支持。


# 前置要求

## 硬件前置要求
只要使用 esp32 芯片（包括 s2、s3、p4 等变种）并带有 PSRAM（也叫 SPIRAM 或外部 RAM），Retro-Go 就能运行。你还需要一根串口线（大多数 esp32 设备通过 USB 引出串口）。

## 软件前置要求
你需要一个可用的 esp-idf 环境。Retro-Go 支持多个版本，参见 [BUILDING.md](BUILDING.zh-CN.md)。如果你刚接触 esp-idf/esp32 开发，建议先刷几个示例程序确认环境正常，再来尝试 retro-go 这么复杂的项目。


# 设备目标
retro-go 中的 target 是一组描述硬件设备的文件（所用驱动、GPIO、按键映射等）。target 位于 `components/retro-go/targets/`，通常包含以下文件：

| 名称 | 说明 |
|---------------|-------------|
| config.h      | retro-go 配置文件，向 retro-go 描述你的硬件 |
| env.py        | 由 rg_tool.py 导入，用于设置工具链需要的环境变量，例如 esp32 芯片类型、波特率、二进制格式 |
| sdkconfig     | 你的板子/设备对应的 esp-idf 配置 |


# 移植
Retro-Go 使用可复用的硬件组件，因此很容易适配你自己的硬件。

先找一个与你的设备最接近的 target 作为起点。复制它的文件夹并重新命名，然后把新 target 加入 `components/retro-go/config.h`。


## target 文件

### config.h
这个文件包含了大部分配置。目前没有覆盖所有选项的完整文档，你可以参考 odroid-go 的 config.h，里面包含了大多数选项。

别忘了把 `RG_TARGET_NAME` 改成与 target 文件夹名一致。

#### 显示屏
Retro-Go 只有一个输出驱动：ILI9341/ST7789，市面上的屏幕大多使用这个控制器。

你需要定义正确的引脚（RG_GPIO_LCD_*）和正确的初始化序列（RG_SCREEN_INIT）。要找到所需的命令序列，可以参考针对你这块屏幕的其他示例项目。

如果你用的屏幕不是 ILI9341/ST7789 驱动，就需要自己写一个。

你可以复制 `components/retro-go/drivers/ili9341.h` 作为起点。记得把它加到 `rg_display.c` 顶部：

```c
#if RG_SCREEN_DRIVER == 0 /* ILI9341/ST7789 */
#include "drivers/display/ili9341.h"
#elif RG_SCREEN_DRIVER == 2             // <--
#include "drivers/display/my-driver.h"  // <--
#elif RG_SCREEN_DRIVER == 99
#include "drivers/display/sdl2.h"
#else
#include "drivers/display/dummy.h"
#endif
```

#### 输入
Retro-Go 有五种输入驱动：
- GPIO：接在 esp32 引脚上的普通按键
- ADC：通常配合分压电阻，让多个按键共用一个 esp32 引脚
- I2C：也叫 GPIO 扩展芯片，retro-go 支持多种芯片（AW9523、PCF9539、MCP23017、PCF8575）
- 移位寄存器：类似 SNES 手柄或 74HC165
- 虚拟按键：设备按键不够时，可以把组合键映射成缺失的按键，例如 start+select = menu

你可以在 `config.h` 中定义相应的 `RG_GAMEPAD_*_MAP`，任意组合这些驱动。配置方法见 `rg_input.h` 或其他 target。


### sdkconfig
这个文件由 ESP-IDF 用来构建 ESP32 本身的代码。

Retro-Go 大多不关心 sdkconfig 的内容，它取决于使用的芯片/板子。但有几点要注意：
- 主任务栈至少 8KB（[CONFIG_ESP_MAIN_TASK_STACK_SIZE](https://docs.espressif.com/projects/esp-idf/en/latest/esp32/api-reference/kconfig-reference.html#config-esp-main-task-stack-size)）
- CPU 频率设为最高，关闭电源管理（[CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/kconfig-reference.html#config-esp-default-cpu-freq-mhz)、[CONFIG_PM_ENABLE](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/kconfig-reference.html#config-pm-enable)）
- 为你的设备正确启用并配置 SPIRAM（[CONFIG_SPIRAM_\*](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/kconfig-reference.html#esp-psram)）
- Flash 和 SPIRAM 速度设为设备支持的最高值（[CONFIG_ESPTOOLPY_FLASHFREQ](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/kconfig-reference.html#config-esptoolpy-flashfreq)、[CONFIG_SPIRAM_SPEED](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/kconfig-reference.html#config-spiram-speed)）
- FATFS 启用长文件名支持（[CONFIG_FATFS_LFN_HEAP](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/kconfig-reference.html#config-fatfs-long-filenames)）
- FATFS 启用 UTF-8 支持（[CONFIG_FATFS_API_ENCODING_UTF_8](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/kconfig-reference.html#config-fatfs-api-encoding)）

ESP-IDF 提供了编辑它的工具 `idf.py menuconfig`，但在 retro-go 中要按以下步骤操作：

1. 先为你的 target 构建启动器（确保选中了正确的 ESP32 板型并生成默认 sdkconfig）
    - `./rg_tool.py clean`
    - `./rg_tool.py --target=my-target build launcher`
2. 进入启动器目录：`cd launcher`
3. 运行 `idf.py menuconfig` 做需要的修改。保存并退出。
4. 可以选择用新配置测试应用（但此时**不要**运行 `rg_tool.py clean`，否则新配置会被删掉）
    - `cd ..`
    - `./rg_tool.py --target=my-target run launcher`
5. 满意后，把 `sdkconfig` 从启动器目录复制到 target 目录，供所有应用共用
    - `cd ..`
    - `mv  -f launcher/sdkconfig components/retro-go/targets/my-target/sdkconfig`

注意，每次修改 target 的 `sdkconfig` 后都必须运行 `./rg_tool.py clean`，确保新配置生效。


### env.py
把 `env.py` 里的 target 板型改成你的板子。

完成以上步骤后，你应该就能用 rg_tool 构建应用了。刷机步骤见 [BUILDING.md](BUILDING.zh-CN.md#首次刷入镜像)。**务必使用 `.img` 的步骤，不要用 `.fw` 的。**


## 打补丁
有些事情无法通过 `config.h` 完成，需要给 retro-go 打补丁加入硬件专属代码。如果你想向上游提交，这类改动会比较难合并，但实现起来很容易。

构建系统会自动为当前 target 定义一个常量，例如 target 名为 `my-target` 时会定义 `RG_TARGET_MY_TARGET`（名称大写，`-` 替换为 `_`）。

在 retro-go 的任何地方，你都可以用 #ifdef 块加入只针对该 target 的代码：

````c
#ifdef RG_TARGET_MY_TARGET
// do stuff
#endif
````
