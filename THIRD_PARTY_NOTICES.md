# Third-party code and dependencies

The root [MIT license](LICENSE) applies to project-authored code in
NaBootloader. It does not replace the licenses of the vendored files or
external dependencies listed below.

| Item / scope | Origin | License / notice |
| --- | --- | --- |
| Optional ESP-IDF NVS engine, `modules/nvs/vendor/esp-idf` (used only by the optional `nabootloader_nvs` adapter for non-ESP32 targets and host tests) | [espressif/esp-idf v5.5.6](https://github.com/espressif/esp-idf/tree/v5.5.6/components/nvs_flash) | Apache-2.0, Copyright Espressif Systems (Shanghai) CO LTD; full [license](modules/nvs/vendor/esp-idf/LICENSE), [upstream notes](modules/nvs/vendor/esp-idf/UPSTREAM.md) and original file notices retained. Modifications in `nvs_page.cpp` are marked in the file header and documented in `UPSTREAM.md` and [modules/nvs/README.md](modules/nvs/README.md). |
| NaWServer (optional HTTP update service dependency) | [NaBrIks/NaWServer](https://github.com/NaBrIks/NaWServer) | External dependency; MIT plus its own `THIRD_PARTY_NOTICES.md`. Not vendored here. |
| NaWFstore (optional Wi-Fi profile storage dependency) | [NaBrIks/NaWFstore](https://github.com/NaBrIks/NaWFstore) | External dependency; MIT. Not vendored here. |
| ESP-IDF (ESP32-C6 and ESP32-S3 board profiles) | [espressif/esp-idf v5.5.6](https://github.com/espressif/esp-idf/tree/v5.5.6) | External SDK; Apache-2.0 and component-specific licenses. Not relicensed by this repository. |
| Pico SDK and CYW43 driver (Pico 2 W / RP2350 profile) | [raspberrypi/pico-sdk 2.3.1](https://github.com/raspberrypi/pico-sdk/tree/2.3.1) and SDK-pinned `cyw43-driver` | External SDK; BSD-3-Clause plus CYW43 `LICENSE` and `LICENSE.RP`. Not vendored here. |
| FreeRTOS Kernel (Pico 2 W web builds) | [FreeRTOS/FreeRTOS-Kernel](https://github.com/FreeRTOS/FreeRTOS-Kernel) | External dependency; MIT and port-specific notices remain with upstream sources. Not vendored here. |
| LittleFS (optional file browser module) | [littlefs-project/littlefs](https://github.com/littlefs-project/littlefs) | External dependency; BSD-3-Clause, Arm Limited / littlefs authors. Supplied via `NABOOTLOADER_LITTLEFS_PATH`; no LittleFS source is vendored here. |
