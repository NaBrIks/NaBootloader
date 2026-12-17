# NaBootloader Build, Dependencies, and Verification

> **Authoritative (`STOP`):** Must match `CMakeLists.txt`, `boards/*/`,
> `modules/*/`, and `tests/` build wiring.

## Portable Host Tests

Run with CMake 3.21+ and a C11 compiler (add `-DNABOOTLOADER_NVS=ON` and a
C++17 compiler to include NVS outage recovery tests):

```sh
cmake -S . -B build -DNABOOTLOADER_NVS=ON
cmake --build build
ctest --test-dir build -C Debug --output-on-failure
```

- `nabootloader.core` (`tests/core.c`) checks `nb_flash` bounds/alignment/protection,
  `nb_layout` validation/retention/apply/resolve, and `nb_boot_try_application`.
- `nabootloader.nvs_recovery` (`modules/nvs/tests/recovery.cpp`) exercises the
  official `modules/nvs/tests/fixtures/esp-idf.bin` fixture and NOR
  power-loss interruptions across erase and program points.

## Board Firmware Targets

- **ESP32-C6 (`boards/esp32_c6`):**
  - PlatformIO (`Espressif 32 8.0.0`, `framework-espidf-v5.5.6`):
    `pio run -e c6`, `c6_wifi`, `c6_web`, `c6_web_littlefs`.
  - Direct ESP-IDF: `idf.py -DIDF_TARGET=esp32c6 build` with optional
    `-DNABOOTLOADER_WIFI=ON`, `-DNABOOTLOADER_WEB=ON`,
    `-DNABOOTLOADER_LITTLEFS=ON` (separate build directory and `sdkconfig` per
    profile).
- **ESP32-S3 (`boards/esp32_s3`):**
  - PlatformIO: `pio run -e s3_web` (or `idf.py -DIDF_TARGET=esp32s3 build`).
  - Requires 16 MiB Flash + 8 MiB octal PSRAM; build artifacts may be redirected
    outside Git via `PLATFORMIO_BUILD_DIR`.
- **Pico 2 W (`boards/pico2_w`):**
  - CMake (`PICO_BOARD=pico2_w`, `PICO_SDK_PATH`): targets
    `nabootloader_pico2_w` and SRAM-only `nabootloader_enter_service`.
  - Web builds (`-DNABOOTLOADER_WEB=ON`) require `NABOOTLOADER_NAWSERVER_PATH`,
    `NABOOTLOADER_NAWFSTORE_PATH`, and `FREERTOS_KERNEL_PATH`. Optional
    `NABOOTLOADER_PICO_WIFI_PROFILE` selects a saved profile ID (`0` uses
    `NaWFstore` priority order).
- **Target Probes & Labs:**
  - `tests/esp_idf`: `pio run -e c6` builds an `ota_0` probe app confirming
    first boot (`esp_ota_mark_app_valid_cancel_rollback()`) and calling
    `nb_esp_request_service()` on `s`.
  - `tests/rp2350`: compile/link check for `platform/rp2350`.
  - `modules/nvs/tests/rp2350`: Pico NVS endurance/power-cut lab (defaults to
    RAM NOR model unless `NVS_LAB_FLASH_OFFSET` and `NVS_LAB_INTENT_OFFSET`
    are explicitly supplied; `-DNVS_LAB_RAM_IMAGE=OFF` builds XIP variants).

## Dependency & Option Contract

- `NABOOTLOADER_NAWFSTORE_PATH` / `NABOOTLOADER_NAWSERVER_PATH`: locations of
  `NaWFstore` and `NaWServer` (ESP-IDF boards default to sibling directories
  next to the `NaBootloader` checkout; pass explicit paths when building
  standalone). Keep personal workstation paths out of Git.
- `NABOOTLOADER_LITTLEFS_PATH`: required when `NABOOTLOADER_LITTLEFS=ON`
  (requires `NABOOTLOADER_WEB=ON`); must contain upstream `lfs.c`, `lfs.h`,
  `lfs_util.c`, `lfs_util.h`.
- `NABOOTLOADER_PROJECT_NAME`: optional web header/tab title (defaults to
  `NaBootloader`). Single-line normalized and HTML-escaped via
  `modules/web/branding.cmake`; use a clean CMake cache when changing the env
  var.
- `NABOOTLOADER_KEY_DIR`: optional private directory containing
  `bootloader_key.h` (`NABOOTLOADER_ACCESS_KEY`) for initial build-time access
  protection. Never commit `bootloader_key.h`, `.pio/`, `build/`, generated
  `sdkconfig`, or Flash backup dumps (`.gitignore` enforces exclusions).
