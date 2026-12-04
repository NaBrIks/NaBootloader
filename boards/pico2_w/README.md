# Pico 2 W recovery service

[Русский](README.ru.md)

The RP2350 ROM starts NaBootloader. NaBootloader starts the application
through the ROM before enabling USB, unless the application requested
service mode using `nb_rp2350_request_service()`. If application launch
fails, the loader also enters service mode.

| Physical Flash offset | Region | Size |
| --- | --- | ---: |
| `0x000000` | ROM partition table | 4 KiB |
| `0x001000` | NaBootloader | 456 KiB |
| `0x073000` | Shared, unencrypted ESP-IDF NVS | 32 KiB |
| `0x07B000` | NVS erase-intent sector | 4 KiB |
| `0x080000` | Application | 3084 KiB |
| `0x383000` | LittleFS | 500 KiB |

`partitions.json` is the source of board offsets. The CMake target
`nabootloader_pico2_w` builds the loader. Configure this directory with
`PICO_BOARD=pico2_w` and `PICO_SDK_PATH`. The RAM-only
`nabootloader_enter_service` target tests the request API through a warm
reset. Its ELF starts at `0x20000000`.

The service uses three USB serial commands. `r` reports app and NVS
status and the number of readable NaWFstore records. `a` reboots to
the normal app path. `b` enters ROM BOOTSEL for USB programming.
The HDMI application reads its Wi-Fi profiles from the shared NVS through NaWFstore.

The loader and the application have different physical addresses.
The default output UF2 targets the standard SDK address, so use the
board partition map when deploying instead of copying that UF2
indiscriminately. Preserve a verified backup of the first 2 MiB before
replacing an existing A/B layout. With a raw import, the source must have
an unencrypted v2 NVS image and fit the new partition. Do not include
credential data or Flash backups in the repository.

[Pico SDK ROM boot API](https://www.raspberrypi.com/documentation/pico-sdk/runtime.html#group_pico_bootrom)

## Hardware verification

The service image built with Pico SDK 2.3.1 for size is 41,152 bytes.
The RP2350 ROM uses a 3,328-byte workspace in `SCRATCH_X`. Application
images must keep that workspace outside their ROM load map until the
handoff completes. The workspace occupies no bytes in the Flash image.

The 24 KiB ESP32-S3 NVS image was read twice, padded with erased bytes
and verified by reading back the full 32 KiB after installation.
The Pico service mounted the partition and read two NaWFstore profile
records. The SRAM helper entered the installed service. Command `a`
then returned to the original HDMI application in the new partition.
The application's USB status and increasing HDMI frame count confirmed
that the application ran after the handoff.

## Optional Wi-Fi service

Enable `NABOOTLOADER_WEB` and specify `NABOOTLOADER_NAWSERVER_PATH`,
`NABOOTLOADER_NAWFSTORE_PATH` and `FREERTOS_KERNEL_PATH`. A fresh service
starts without a key. To build with an initial key, set
`NABOOTLOADER_KEY_DIR` to the private directory containing
`bootloader_key.h` with `NABOOTLOADER_ACCESS_KEY`. **Access key** saves
the setting in shared NVS, which both the service and application can read.

The application accepts POST /api/bootloader/enter. The service exposes
/bootloader and GET /api/bootloader/status. POST /api/bootloader/firmware
takes the HDMI .bin as application/octet-stream with X-Firmware-SHA256.
Use `X-Update-Key` for entry, upload and restart when a key is configured.
Use a trusted local network because HTTP carries this key.

The service writes and reads back bounded sectors within the application
partition. It holds the first sector in RAM and publishes IMAGE_DEF
after validating the complete SHA-256 and the other pages, then reboots
into the application.

NABOOTLOADER_PICO_WIFI_PROFILE selects one enabled saved profile by ID.
Zero leaves the configured NaWFstore priority order in effect.

## Partition management

The service reads the active RP2350 table through the Boot ROM. The table
itself occupies the first 4096 bytes of physical Flash. Partition IDs
returned by the API are indices in the active table.

| Method and path | Operation |
| --- | --- |
| `GET /api/bootloader/partitions` | List indices, names, offsets, lengths and raw write permissions |
| `GET /api/bootloader/layout` | Download the complete 4096-byte ROM table sector |
| `GET /api/bootloader/partition?id=N` | Download a partition image |
| `POST /api/bootloader/partition` | Write and read back a complete writable data partition image |
| `POST /api/bootloader/partition/erase?id=N` | Erase a writable data partition |
| `POST /api/bootloader/layout` | Validate and publish a new ROM table, then restart in service mode |

If a key is configured, send `X-Update-Key` for each operation. Send image bodies as
`application/octet-stream` with `Content-Length` and `X-Firmware-SHA256`.
A raw write also takes `X-Partition-Id`. The loader, shared NVS and its
erase-intent sector are protected from raw changes. The application uses
the firmware update endpoint.

Run `picotool partition create --singleton partitions.json table.bin` and
pad the result to 4096 bytes with `0xff` before uploading it. The loader
checks bounds, overlap, fixed regions, boot permissions and the table
hash. Read the table after service restart to confirm publication.
Replacing the table leaves existing data at its previous offsets. Back up
the table and affected data, prepare filesystem images with the new
geometry, publish the table, write the images, then update the app.

Data partition writes stream directly to Flash. Keep the source image
until readback matches it. The first Flash sector holds a single ROM
table. An interrupted table write may require restoration through ROM
BOOTSEL. USB serial can request entry to ROM BOOTSEL.

On Pico 2 W, the service read the prior table, rejected a damaged table
without changing it, applied the 3084 KiB application and 500 KiB LittleFS
layout, and restarted into service. It erased the new LittleFS range,
which covers the retired settings partition, and read back the restored
image byte for byte. All 18 files were retained. After application OTA,
LittleFS mounted with 200 KiB used and 300 KiB free, the web app responded
and the HDMI frame counter continued to advance.

## Optional LittleFS file access

Enable `NABOOTLOADER_LITTLEFS` alongside `NABOOTLOADER_WEB` and set
`NABOOTLOADER_LITTLEFS_PATH` to the upstream directory containing `lfs.c`.
The module registers its routes and the **Files** link when the board is
built. The main page always shows the partition map after authentication.
The file page shows directory entries and allocated space, downloads
individual files and uploads replacements.

The module mounts the writable partition named `LittleFS` from the live
ROM table. It uses 4096-byte sectors, 256-byte caches and bounded streaming
buffers. The file `/.naboot-upload` is reserved for staging uploads.
The previous file is replaced by a rename after the upload completes.
Allow free space for the staging file during replacement.

Send `X-Update-Key` if one is configured. Use `X-File-Path` with an absolute,
percent-encoded LittleFS path. `GET /api/bootloader/files` lists a
directory. Its first line is allocated and total bytes separated by a
tab. Each subsequent line contains the type (`d` or `f`), byte length
and percent-encoded name. `GET /api/bootloader/files/file` downloads
the selected file. `POST` to the same path streams a raw file body.

With GCC 14.2 size optimization and the compact Pico terminate handler,
the build with the shared web interface and LittleFS is 465,524 bytes.
It fits the 456 KiB service partition with 1,420 bytes free. Before the
shared stylesheet, the web-only build measured 428,212 bytes and the
original LittleFS module added 2,976 bytes of static RAM.

## Wi-Fi build footprint

The earlier Wi-Fi build with partition management occupied 464,984 bytes
before the compact terminate handler. The earlier OTA-only build occupied
462,280 bytes. Its linker map
attributes about 42 KiB to NaWServer and 36 KiB to lwIP. The CYW43 firmware
and its radio configuration use about 220 KiB of Flash. FreeRTOS code uses
about 10 KiB. NaWServer manages HTTP and TCP connections over the lwIP
implementation of TCP/IP.

With one HTTP client, the FreeRTOS heap reserve is 48 KiB, the lwIP heap
reserve is 12 KiB, and the receive pool contains 12 pbufs. During the
1,068,296-byte upload the observed peaks were 20,680 bytes of FreeRTOS
heap, 6,160 bytes of lwIP heap, and 6 pbufs. HTTP confirmed the write
after 12.1 seconds. The verified application rejoined the saved network and
served its settings page. At about −80 dBm, joining and DHCP took roughly two
minutes on this run.

For comparison, Mongoose measured 35,800 bytes of Flash for its built-in
TCP/IP stack and HTTP server on a bare-metal STM32H723 with Ethernet.
Microchip measured 30,472 bytes of Flash for a minimal lwIP raw HTTP
example, including the static page and Ethernet driver. These numbers
come from different hardware and workloads.

[Mongoose measurement](https://mongoose.ws/articles/tcp-ip-footprint/)
· [Microchip AT04055, Table 5-1](https://ww1.microchip.com/downloads/en/AppNotes/Atmel-42233-Using-the-lwIP-Network-Stack_AP-Note_AT04055.pdf#page=23)
