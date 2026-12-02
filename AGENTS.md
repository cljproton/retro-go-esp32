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
- Audio: first ES8311 driver version used the old I2S driver; IDF 6.x needs the `esp_driver_i2s` (`RG_I2S_NEW_DRIVER`) path with std mode MCLK multiple 256. External I2S DAC required on IDF 6.x.

## Misc
- Firmware version comes from `git describe --tags --abbrev=5 --dirty --always`; crash log at `/sd/crash.log`, backtrace via `xtensa-esp32-elf-addr2line -ifCe <app>/build/<app>.elf`.
- UI strings: wrap in `_()`, add to `components/retro-go/translations.h` and the enum in `rg_localization.h`; `python tools/rg_locate_str.py` reports missing ones. Details: BUILDING.md / PORTING.md / THEMING.md / LOCALIZATION.md.
