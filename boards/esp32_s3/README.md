# ESP32-S3 DevKitC-1 N16R8

[Русский](README.ru.md)

This profile targets a separate ESP32-S3 DevKitC-1 with 16 MiB of Flash
and 8 MiB of octal PSRAM. ESP-IDF boots NaBootloader from `factory` and the
product application from `ota_0`. The service provides a USB Serial/JTAG
console, station Wi-Fi through NaWFstore, and web OTA through NaWServer.

| Flash offset | Region | Size |
| ---: | --- | ---: |
| `0x000000` | ESP-IDF second-stage bootloader | 32 KiB before the table |
| `0x008000` | ESP-IDF partition table | 4 KiB |
| `0x009000` | `nvs` | 24 KiB |
| `0x00F000` | `phy_init` | 4 KiB |
| `0x010000` | `service`, `factory` | 2 MiB |
| `0x210000` | `firmware`, `ota_0` | 5 MiB |
| `0x710000` | `otadata` | 8 KiB |
| `0xC00000` | `project`, SPIFFS | 4 MiB |

The application owns the `project` filesystem mount and writes. The web
partition view is read-only.

## Build

Place ESP-IDF 5.5.6 in the PlatformIO packages directory as
`framework-espidf-v5.5.6`. Keep NaWFstore and NaWServer beside the
NaBootloader checkout or set the CMake paths `NABOOTLOADER_NAWFSTORE_PATH`
and `NABOOTLOADER_NAWSERVER_PATH`. Run from this board directory.

```sh
pio run -e s3_web
```

The build directory `.pio/build/s3_web` contains `bootloader.bin`,
`partitions.bin`, `ota_data_initial.bin` and `firmware.bin`. Here
`firmware.bin` is the factory service image. To keep build artifacts
outside the checkout, set `PLATFORMIO_BUILD_DIR` before building. The
outputs then appear in its `s3_web` subdirectory.

To supply an initial key, set `NABOOTLOADER_KEY_DIR` to a private folder
with `bootloader_key.h` defining `NABOOTLOADER_ACCESS_KEY`. The saved key
setting in NVS takes precedence. The service uses the existing NaWFstore
profiles in `nawfstore/cfg0` and `nawfstore/cfg1`. Use a trusted local
network for the HTTP service. See the [web API and access key](../../modules/esp_web/README.md).

## Provision the separate board

Confirm the chip, module, Flash capacity and USB identity, then read the
installed partition table and identify the boot slot. Save and verify a
recovery snapshot of the installed Flash outside Git before changing its
layout. Install the generated bootloader, table and factory image at
their respective addresses only after comparing the maps and checking
the SDK-generated flash arguments. For initial installation, run from
the build directory and replace `PORT` with the verified USB port:

```powershell
esptool --chip esp32s3 --port PORT write-flash `
  0x0 bootloader.bin 0x8000 partitions.bin `
  0x10000 firmware.bin 0x710000 ota_data_initial.bin
```

The erased `otadata` selects the factory service. This command preserves
NVS at `0x9000 / 0x6000`, `phy_init` at `0xF000 / 0x1000`, and SPIFFS
`project` at `0xC00000 / 0x400000`. For the shared LCD7 board, retain its
installed table and boot slot.

Use the native USB connector at 115200 baud. The `r` command reports the
selected image, application and NVS locations, and Wi-Fi status. The `a`
command verifies and starts the installed application. Use the assigned
IPv4 address to open `/bootloader` after it joins one
of the saved networks.

## Update the product application

Build the product for `esp32s3` and the `ota_0` region in this table.
Upload its ESP-IDF application `.bin` through `/bootloader`. The service
streams into `ota_0`, compares the supplied SHA-256 and validates the
image through ESP-IDF before selecting it. The hash checks transport
integrity. Signature enforcement requires a separate ESP-IDF signing
configuration.
If a write is interrupted, resend the complete application image.

To request the service from the product, add `platform/esp_idf` to the
application's `EXTRA_COMPONENT_DIRS` and require the component `esp_idf`.
Include `nabootloader/esp_idf.h` and call `nb_esp_request_service()` from
task context. It selects the factory service and restarts the device.
With ESP-IDF alone, find the `ESP_PARTITION_SUBTYPE_APP_FACTORY` partition
named `service`, call `esp_ota_set_boot_partition()`, and restart after
`ESP_OK`.
For OTA confirmation, require `app_update` and include `esp_ota_ops.h`.
After successful startup checks, inspect the running partition's state
with `esp_ota_get_state_partition()`. Call
`esp_ota_mark_app_valid_cancel_rollback()` if it is
`ESP_OTA_IMG_PENDING_VERIFY`. A reset before confirmation returns to the
factory service.

## Verification

The 820,528-byte service image built with ESP-IDF 5.5.6 was installed
in `factory` on the dedicated board. The generated table matched
`partitions.csv`. The updated startup banner and `r` command worked
over native USB. The service joined a saved network as a Wi-Fi station,
acquired an IPv4 address and started the HTTP server.
Updating the firmware images preserved the partition table and the
`nvs`, `phy_init` and `project` regions.

The updated service passed the full MAIN → `factory` → MAIN round trip.
MAIN's web command starts the service, and USB command `a` returns the
board to `ota_0`. The board was left running MAIN with `ota_0` in
`ESP_OTA_IMG_VALID` state. Checks after MAIN startup covered BLE scanning,
fresh SNTP synchronization and readback from `project`.

An end-to-end HTTP upload of an image into `ota_0` is pending.
