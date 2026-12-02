# ESP32-C6 service firmware

[Русский](README.ru.md)

This profile uses the stock ESP-IDF boot chain on an ESP32-C6 with a 4 MiB
flash map. The factory partition holds NaBootloader. The `ota_0` partition
holds the user application. The USB console uses the chip's native USB
Serial/JTAG peripheral. Wi-Fi can be enabled independently, and the web
update module adds HTTP on top of it.

| Flash offset | Contents | Size |
| ---: | --- | ---: |
| `0x000000` | Bootloader | 32 KiB before the table |
| `0x008000` | ESP-IDF partition table | 4 KiB |
| `0x009000` | Shared unencrypted NVS | 24 KiB |
| `0x010000` | NaBootloader, `factory` | 1024 KiB |
| `0x110000` | User application, `ota_0` | 2560 KiB |
| `0x390000` | OTA boot selection | 8 KiB |
| `0x392000` | Reserved LittleFS data | 440 KiB |

The service checks the board profile against the running map before starting
its transports. It provides application update and boot control. A file
browser and partition-table updates are outside this board profile.

## Build

The PlatformIO environments use Espressif 32 8.0.0, ESP-IDF 5.5.6 and the
pinned RISC-V toolchain. Place the SDK in the PlatformIO packages directory
as `framework-espidf-v5.5.6`. Run from this board directory.

```sh
pio run -e c6
pio run -e c6_wifi
pio run -e c6_web
```

`c6` builds the USB service. `c6_wifi` adds station networking and reads
existing NaWFstore profiles. `c6_web` also serves `/bootloader` and updates
the application. For Wi-Fi, provide NaWFstore beside NaBootloader. The web
profile also needs NaWServer beside the project and `NABOOTLOADER_KEY_DIR`
in the environment. This private directory must contain `bootloader_key.h`
with `NABOOTLOADER_ACCESS_KEY`. Keep the header outside Git. The update key
travels over HTTP, so use the service on a trusted local network.
See the [web module API](../../modules/esp_web/README.md) for request headers
and routes.

With ESP-IDF 5.5.6 and size optimization, the USB service image is
134,272 bytes, Wi-Fi increases it to 798,160 bytes, and the complete web
image is 882,480 bytes. These are `firmware.bin` file sizes. The
second-stage bootloader and partition table are separate images.

In an ESP-IDF 5.5.6 shell, the same profiles can be configured with
`idf.py -DIDF_TARGET=esp32c6 build`, adding `-DNABOOTLOADER_WIFI=ON`
or `-DNABOOTLOADER_WEB=ON` for networked builds. Use a separate build
directory and sdkconfig for each profile.

Provision the service and its partition table on a confirmed target. For a
shared NVS import, use an unencrypted 24 KiB ESP-IDF NVS image. Compare the
source and target maps and verify the raw write by reading back the complete
partition before starting a Wi-Fi build. NaWFstore reads the same `nawfstore`
namespace and `cfg0`/`cfg1` records. Radio calibration is performed at boot
and driver settings stay in RAM. USB command `r` reports the layout, next
boot target and Wi-Fi status when enabled. `a` verifies the installed
application, selects it and resets.

## Boot and recovery

The service is the boot target while the application slot is being updated.
The web module streams the image, checks SHA-256 and lets ESP-IDF verify it
before it selects the new application. After successfully checking its own
first boot, the application calls `esp_ota_mark_app_valid_cancel_rollback()`.
A reset before confirmation returns to the factory service. Recovery after
an interrupted write requires resending the complete application image.

To enter the service deliberately, link the ESP-IDF port in the application
and call `nb_esp_request_service()`. It selects the factory image and resets.
Native ROM download mode remains available via the board's boot controls.
With the documented partition map, clearing just the OTA selection partition
in ROM download mode selects the factory service on the next boot.

The [OTA probe](../../tests/esp_idf) builds a user application for this map.
Build it with `pio run -e c6` and upload its `firmware.bin` through the
service. It confirms the first boot and exposes `r` for status and `s` to
return to NaBootloader on the USB console.

## Hardware checks

On an ESP32-C6FH4, the USB service validated the running partition map and
reported the 24 KiB NVS and 2560 KiB application slot. Selecting the erased
application failed validation and the service remained available. The
24 KiB unencrypted image from an ESP32-S3 matched the full NVS readback.
The USB command launched the installed OTA probe, which confirmed its
first boot and returned to the service on request. The Wi-Fi service read
four enabled profiles and acquired an IPv4 address from a saved network.
The NVS readback still matched after running the network profiles.

An on-device HTTP client exercised the same web service via TCP loopback.
Status returned HTTP 200, missing and wrong keys returned 403, and an
incorrect SHA-256 returned 422. A correctly hashed 134,176-byte ESP-IDF
image returned 202, started in `ota_0` and confirmed its first boot.

[ESP-IDF partition tables](https://docs.espressif.com/projects/esp-idf/en/v5.5.6/esp32c6/api-guides/partition-tables.html)
· [ESP-IDF OTA boot selection](https://docs.espressif.com/projects/esp-idf/en/v5.5.6/esp32c6/api-reference/system/ota.html)
