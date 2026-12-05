# AGENTS.md — Retro-Go (ESP32)

## Build & flash
- Always build via `python rg_tool.py ...`, never bare `idf.py` at repo root; needs ESP-IDF on PATH (IDF 4.4–6.1, releases pin 4.4.8; IDF 6.x drops overclocking and the internal DAC driver).
- Always pass `--fatsize=8M` when building images that need the VFS partition; without it the packed image has no partition and the SD card mount fails later (error 0x105).
- Changing a target `sdkconfig` requires `python rg_tool.py clean` before rebuild; flag/config changes are not detected automatically.
- Prefer incremental builds: `python rg_tool.py --target=<target> build-img` (skips clean) or `run <app>` / `flash <app>` after first full flash to iterate quickly. Use `flash <app>` / `run <app>` for normal code changes — they rewrite only that app partition and preserve NVS/WiFi config and VFS; reserve full `install` for partition-table/`--fatsize`/multi-app layout changes.

## Targets & generated files
- New target must be registered via `#elif defined(RG_TARGET_X)` in `components/retro-go/config.h` or it silently falls back to odroid-go.

## Gotchas
- httpd task stack: `HTTPD_DEFAULT_CONFIG()` stack defaults to 4096 in IDF v6.1; webui must set `config.stack_size = 8 * 1024` or the first HTTP request crashes (LoadProhibited).
- SoftAP Wi-Fi scan must run in `WIFI_MODE_APSTA`; pure `WIFI_MODE_AP` makes `esp_wifi_scan_start` return `ESP_ERR_NOT_SUPPORTED` during setup.
- Default setup AP: SSID `RETRO-GO-SETUP`, IP `192.168.4.1`, WebUI at `http://192.168.4.1/`.
- Audio (ES8311/IDF 6.x): use `esp_codec_dev` (vendored in `components/esp_codec_dev`) with `RG_I2S_NEW_DRIVER`; set `CONFIG_CODEC_ES8311_SUPPORT=y` and `CONFIG_CODEC_I2C_BACKWARD_COMPATIBLE=y` so esp_codec_dev shares rg_i2c's legacy I2C port. ES8311 8-bit I2C addr is `0x30` (7-bit `0x18<<1`).
- Launcher CJK: `launcher/main/font_NotoSansSC12.c` is a generated bitmap fallback (Noto Sans CJK SC) for `c > 0x7F`; keep `__attribute__((used))` + a strong ref in launcher, else `--gc-sections` drops it. Full CJK makes launcher ~1.9M; with Bluepad32 enabled it can reach ~2.1M, so `rg_tool.py` launcher partition is 2304K. With 16MB flash, use `--fatsize=6656K` for full image installs.
- Volume keys: `RG_KEY_VOLUP/VOLDOWN` exist; xingzhi-cube ADC1 CH1 is mapped to volume ± and handled globally in `rg_system_tick` (350ms initial, 150ms repeat, ±5%).
- NES mapper 176 (FS005/Sub2, e.g. “上海大亨/大富翁2”)：按 Mesen2 `Fk23C` 语义实现（$A001 bit6=外部寄存器使能/bit5=WRAM 配置/bit0-1=WRAM bank；$5000-$5FFF 在 outer regs 禁用时映射到 WRAM bank 的后 4KB；MMC3/CNROM CHR 模式）。OAM DMA（$4014）不要用 `ppu.oam_addr` 作为写入索引，否则游戏留下非 0 OAMADDR 会导致 OAM 错位 1 字节、精灵消失。

- Web 虚拟手柄：`/vpad`=P1(`/vpad/ws`)、`/vpad2`=P2(`/vpad2/ws`)。ESP-IDF WS 收帧需两步：先 `httpd_ws_recv_frame(req,&frame,0)` 取长度，再分配缓冲读取；一次性传大 buffer 在当前实现上会拿到全 0 payload。WS 帧回调里 `req->uri` 可能为空，玩家路由用 `httpd_uri_t.user_ctx` 绑定。
- NES (nofrendo)：`input_init()` 里 port1 必须 `input_connect(1, NES_JOYPAD)`；若为 `NES_NOTHING`，`input_update(1,...)` 写入的 P2 状态会被 `input_read()` 忽略（游戏内 P2 无反应）。

## Misc
- Firmware version comes from `git describe --tags --abbrev=5 --dirty --always`; crash log at `/sd/crash.log`, backtrace via `xtensa-esp32-elf-addr2line -ifCe <app>/build/<app>.elf`.
- UI strings: wrap in `_()`, add to `components/retro-go/translations.h` and the enum in `rg_localization.h`; `python tools/rg_locate_str.py` reports missing ones. Details: BUILDING.md / PORTING.md / THEMING.md / LOCALIZATION.md.
