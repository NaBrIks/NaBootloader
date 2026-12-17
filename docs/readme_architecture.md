# NaBootloader Architecture

[Русский](readme_architecture.ru.md)

## A separate service image

The service and the product application occupy separate flash regions. A
board may dedicate one large slot to the application and keep the service
available while that slot is erased and written. An interrupted update can
leave the application unavailable. Recovery uses the service to upload a
complete application image again.

The platform and board own the boot decision. The ESP-IDF board uses a
factory service, a single `ota_0` application and the SDK's OTA selection
data. The application can explicitly select the factory service and restart.
On RP2350, Boot ROM runs the service first. The service checks a one-shot
watchdog flag and chains to the application before starting its transports.

## Flash layout and retained data

The portable C11 core checks physical flash ranges, alignment and access
permissions. The platform implements erase and program operations. The board
defines the protected ranges and keeps one authoritative partition layout.
Where the core validates a layout change, retained sections keep their IDs,
addresses and sizes. A physical data migration is a separate operation.

The publisher passed to `nb_layout_apply()` must recover a complete layout
after a power interruption. Boards with only one native table sector must
document its own recovery procedure. The Pico 2 W partition tool publishes
one native sector, reads back the result, and attempts to restore the old
sector on a reported write failure. A power cut during that write may
require restoring a verified copy through ROM BOOTSEL. The ESP32-C6 and
ESP32-S3 profiles use fixed ESP-IDF tables installed over USB.

## Shared settings and independent transports

A board can include a serial service, Wi-Fi, HTTP and filesystem access
independently as its ports permit. Where Wi-Fi is enabled, the service reads
the product's NaWFstore profiles. ESP-IDF uses its native NVS implementation.
The optional [NVS adapter](../modules/nvs/README.md) lets other platforms
read and write an unencrypted NVS v2 image. The transport never needs to
expose profile credentials in a status response.

The NaWServer update API streams the image through bounded buffers. Image
validation and publication follow the platform's boot contract. A fresh
service starts without an access key. **Access key** on the overview sets
or clears it in the shared NVS partition at `nabootloader/update_key`.
The stored setting takes precedence over any initial key supplied by a
private `NABOOTLOADER_KEY_DIR/bootloader_key.h`. An NVS read error keeps
protected operations unavailable. HTTP carries the key in a request header
on the trusted local network. The overview and Files page pass the entered
value through tab storage for one transition and remove it on arrival.
Keep keys and flash images containing configuration outside Git.

Both platform web services use the same stylesheet for the overview and
Files. It travels with the HTML response on the single HTTP connection.
The header stays in place while the workspace and wide tables scroll
within their own regions.

Set `NABOOTLOADER_PROJECT_NAME` at build time to show the project name in
the shared header and browser tab on Overview and on the optional Files
page. The default is `NaBootloader`. Configure the access key separately.

For CMake, add `'-DNABOOTLOADER_PROJECT_NAME=Example Project'` to the
configure command. For PlatformIO, set `NABOOTLOADER_PROJECT_NAME` in the
environment before configuring the build. Use a fresh CMake cache when
changing the environment value. An explicit CMake option takes precedence.

```powershell
$env:NABOOTLOADER_PROJECT_NAME = 'Example Project'
pio run -e c6_web_littlefs
```

## Files as a build-time module

On boards with a supported LittleFS partition, the module contributes its
own routes, navigation link and busy check. The product application and the
service run at different times, and the service mounts the partition during
maintenance. It streams each upload to a reserved temporary path and
publishes it by rename. The filesystem needs space for the old file and its
replacement until publication.

See the board guides for [ESP32-C6](../boards/esp32_c6/README.md),
[ESP32-S3](../boards/esp32_s3/README.md) and
[Pico 2 W](../boards/pico2_w/README.md) for Flash maps, installation and
recovery procedures, and verification results.
