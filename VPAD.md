# 虚拟手柄

Retro-Go 支持用手机通过局域网控制，提供两路输入，可同时使用：

- **DroidPad（UDP）**：手机安装 DroidPad（F-Droid 上的 `Droid Pad`），新建控制面板，连接类型选 UDP，服务器地址填设备 IP，端口填 `12345`。
- **浏览器（WebSocket）**：手机浏览器打开 `http://<设备IP>/`，页面上的触摸手柄会自动连接。

设备冷启动后会在屏幕上显示一次 IP 和连接地址，持续 5 秒。从启动器进入游戏属于软件重启，不会重复显示。若屏幕提示未开启 Wi-Fi，请先在启动器的 Wi-Fi 选项中配置并连接路由器。

## DroidPad 控件命名

控件 id 必须使用小写，固件按以下名称映射：

- 按钮 id：`a` `b` `x` `y` `l` `r` `select` `start` `menu` `option`
- 方向键：控件类型选 DPAD，固件识别 `UP` `DOWN` `LEFT` `RIGHT`

状态 `PRESS` 为按下，`RELEASE` 为松开，`CLICK` 作为 100ms 短按。任一路超过 500ms 没有收到数据，该路按键会自动松开。

## 构建开关

- `RG_ENABLE_VPAD`：启用虚拟手柄（UDP 与屏幕提示），所有 app 默认开启。
- `RG_ENABLE_VPAD_WS`：启用浏览器 WebSocket 服务，游戏 app 开启；启动器因 80 端口已被文件服务占用而不开启。

CMake 会自动由上述开关打开 `RG_ENABLE_NETWORKING`。WebSocket 需要 HTTP Server 的 WS 支持，所有 target 的 sdkconfig 都已包含 `CONFIG_HTTPD_WS_SUPPORT=y`。修改任何 target 的 sdkconfig 后，必须运行 `python rg_tool.py clean` 再构建。

## 分区

虚拟手柄会增加 Wi-Fi 协议栈和 HTTP 服务的体积。构建后用 `python rg_tool.py --target=<target> build-img` 检查镜像。`mkfw.py` 会在二进制超出 `rg_tool.py` 中 `PROJECT_APPS` 的声明值时自动扩大分区，注意最终镜像需要的 flash 容量。若某个设备的镜像超出可用 flash，可在其 app 的 `CMakeLists.txt` 中去掉 `RG_ENABLE_VPAD_WS`，只保留 UDP 通道。
