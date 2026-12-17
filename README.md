# NaBootloader

[Русский](README.ru.md) · [Docs](docs/README.md) ·
[Architecture](docs/readme_architecture.md) · [Boards](#boards) ·
[Build](#build-and-test) · [MIT](LICENSE)

**A way back into an embedded device when its application can’t boot.**

NaBootloader runs as a separate service firmware. The board's boot chain
starts the application in normal operation and selects the service on request
or when the application image fails validation. Project data and Wi-Fi
profiles can stay in their own flash partitions during an application update.

![A service path stays available beside an interrupted application path on a circuit board](docs/images/nabootloader-cover.webp)

## What the service can do

| Job | Capability |
| --- | --- |
| Recover the application | Start maintenance on request or when the application image is unusable. Upload a complete image to recover a single application slot after an interrupted update. |
| Update over the network | Stream a firmware image through NaWServer, verify its SHA‑256 and write it with bounded working buffers. Reuse saved profiles through NaWFstore. |
| Work with flash | Inspect the partition map, read supported ranges and write only where the board permits. Retained partitions keep their identity, address and size during layout changes. |
| Work with files | Add a LittleFS browser with directory listing, streaming downloads and staged file replacement. |
| Service over USB | Read status, restart the application or enter the board’s ROM loader on profiles that expose those controls. |

Protocols, update operations and recovery limits are documented per board.

## One core, board-specific boot paths

| Layer | Owns |
| --- | --- |
| Portable C11 core | Physical ranges, erase and write alignment, protected spans, partition validation and the one-shot service request. |
| Platform port | Flash I/O, reset state, native image validation and launch, and publication of a native layout where supported. |
| Board profile | Flash geometry, reserved regions, boot chain and enabled modules. |
| Optional modules | USB service, Wi-Fi, the HTTP update service and filesystem access. |

`nb_layout_apply()` validates the requested map before calling the platform
publisher. Its publisher contract requires recovery of a complete map after
power loss. Publishing a map changes metadata only. Relocating durable data
requires an explicit migration. See the
[architecture guide](docs/readme_architecture.md).

## Boards

| Board | Status |
| --- | --- |
| [ESP32-C6](boards/esp32_c6/README.md) | Hardware verified with USB service, NVS migrated from ESP32-S3, Wi-Fi OTA, native partition listing and LittleFS file access. |
| [ESP32-S3 DevKitC-1 N16R8](boards/esp32_s3/README.md) | USB console, Wi-Fi station and switching between MAIN and the factory service verified on hardware. HTTP firmware upload pending. |
| [Pico 2 W](boards/pico2_w/README.md) | Hardware verified with USB service, Wi-Fi OTA, shared NVS, native partition management and LittleFS file access. |

## The web build takes real space

| Board | USB service (bytes) | Wi-Fi + web (bytes) | Wi-Fi + web + LittleFS (bytes) |
| --- | ---: | ---: | ---: |
| ESP32-C6 | 134,272 | 899,360 | 940,768 |
| ESP32-S3 DevKitC-1 N16R8 | — | 820,528 | — |
| Pico 2 W | 41,152 | 428,212 | 465,524 |

Exact sizes depend on build options and enabled firmware modules. The full web
image is large. In the earlier ESP32-C6 measurements, the Wi-Fi-only image was
798,160 bytes. HTTP with the partition view added 101,200 bytes, and LittleFS
added another 30,976 bytes. ESP-IDF builds the second-stage bootloader
separately. An earlier Pico 2 W link map attributed about 220 KiB to radio
firmware and configuration, 42 KiB to NaWServer and 36 KiB to lwIP. Smaller
web stacks exist. The board notes cite bare-metal Ethernet and minimal HTTP
examples at roughly 30–36 KB of flash on other hardware and workloads.
[Build details and comparison sources](boards/pico2_w/README.md#wi-fi-build-footprint).

## Build and test

Run the portable tests with CMake 3.21 or newer and a C compiler.

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build -C Debug --output-on-failure
```

The tests cover flash bounds and protection, retained partitions, layout
publication dispatch and the one-shot maintenance request. Add
`-DNABOOTLOADER_NVS=ON` to build and test the optional non-ESP32 NVS adapter
(requires a C++17 compiler).

## Modules and external dependencies

The portable C11 core has no external dependencies. Optional modules and board
firmwares pull in only the components selected for a build:

- **Wi-Fi and web OTA**: [NaWFstore](https://github.com/NaBrIks/NaWFstore) and
  [NaWServer](https://github.com/NaBrIks/NaWServer) (placed beside
  NaBootloader or set via `NABOOTLOADER_NAWFSTORE_PATH` and
  `NABOOTLOADER_NAWSERVER_PATH`). See the
  [ESP-IDF web module API](modules/esp_web/README.md).
- **LittleFS file browser** (`NABOOTLOADER_LITTLEFS=ON`): upstream
  [LittleFS](https://github.com/littlefs-project/littlefs) via
  `NABOOTLOADER_LITTLEFS_PATH`.
- **Shared NVS on non-ESP32 targets** (`-DNABOOTLOADER_NVS=ON`):
  [optional NVS adapter](modules/nvs/README.md).
- **Board SDKs**: ESP-IDF 5.5.6 for ESP32-C6 and ESP32-S3; Pico SDK 2.3.1 (and
  FreeRTOS-Kernel for web builds) for Pico 2 W. For firmware build commands and
  flashing addresses, use the matching [board profile](#boards).

Project-authored code is MIT. Vendored ESP-IDF NVS files in
[modules/nvs/vendor/esp-idf](modules/nvs/vendor/esp-idf/UPSTREAM.md) (used only
by the optional non-ESP32 NVS adapter) remain Apache-2.0, and external SDKs and
libraries retain their own licenses: [LICENSE](LICENSE) ·
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
