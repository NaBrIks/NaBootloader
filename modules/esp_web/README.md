# ESP-IDF firmware update service

[Русский](README.ru.md)

Enable `NABOOTLOADER_WEB` in the ESP-IDF board project. The web module starts
the optional `esp_station` module using the profiles already in the shared
`nvs` partition. `NABOOTLOADER_WIFI` enables just the station module. The
service uses NaWFstore's `nawfstore` namespace and keeps the application's
saved startup settings. An absent or invalid profile store is reported on
the console. The firmware never erases NVS to recover it.

The browser page at `/bootloader` computes the image hash locally.
Use **Access key** to set or clear the key in NVS. A fresh service starts
without a key. To supply an initial key at build time, set
`NABOOTLOADER_KEY_DIR` to a private directory with `bootloader_key.h`
defining `NABOOTLOADER_ACCESS_KEY`. The NVS setting takes precedence.
Keys use 1–63 visible ASCII characters without spaces. Keep the header
outside Git and use the HTTP service on a trusted local network.

| Method and path | Operation |
| --- | --- |
| `GET /api/bootloader/status` | Identify the running service |
| `GET /api/bootloader/access` | Read whether a key is required |
| `PUT /api/bootloader/access` | Set or change the key using `X-New-Update-Key` |
| `DELETE /api/bootloader/access` | Persist access without a key |
| `GET /api/bootloader/partitions` | Read the active ESP-IDF partition table when the board includes the module |
| `POST /api/bootloader/restart` | Validate and launch the installed application |
| `POST /api/bootloader/firmware` | Write, validate and launch an ESP-IDF application image |

When a key is configured, send the current `X-Update-Key` for the partition
table, file operations, key changes and both POST routes. The table returns
`id`, `name`, `offset`, `bytes` and `writable` for each entry.
The ESP32-C6 profile exposes the table for inspection and reports raw write
access as unavailable. When the LittleFS module is selected, the page links
to the file browser.

The firmware upload takes an
application `.bin` with `Content-Type: application/octet-stream`,
`Content-Length` and `X-Firmware-SHA256` as 64 hexadecimal digits. Build the
image for the target chip and the board's application partition. A combined
flash image contains additional data and cannot be installed through this route.

The service selects its own boot partition before it starts writing the sole
application slot. It retains the first 1024 bytes of the image in RAM until the
entire upload matches the supplied hash. ESP-IDF then verifies the written
image. A failed or interrupted upload may require the complete application
image to be uploaded again. The HTTP update route writes only that application
slot and the ESP-IDF boot selection metadata.

[ESP32-C6 board and flash layout](../../boards/esp32_c6/README.md)
