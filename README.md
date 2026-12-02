# NaBootloader

[Русский](README.ru.md)

NaBootloader is service firmware for programming a device whose application can
be replaced independently. The service can run on request after a warm reset
and remains available when the application cannot start.

## Boundaries

| Layer | Responsibility |
| --- | --- |
| Portable C11 core | Read a flash device by physical offset, erase and program allowed ranges, resolve partition IDs, validate a proposed layout, choose service mode or try the application |
| Platform HAL | Physical flash operations, warm-reset mailbox, image handoff and durable publication of a native partition layout |
| Board profile | Flash size and anchors, application placement and how the ROM finds the service firmware |
| Optional modules | USB, HTTP, shared Wi-Fi provisioning, UF2, filesystem access, and USB storage presentation |

Raw reads cover the registered flash device as permitted by the HAL. Raw
erase/program operations honor erase/page geometry and the fixed ranges declared
by the board. Partitions marked for retention keep the same ID, address and
size when a layout is replaced. `nb_layout_apply()` validates the change before
invoking the platform publisher, which owns atomic persistence and recovery.
Changing an address does not move bytes. Relocating durable data needs an
explicit migration.

The service can sit near either end of flash where the board boot path allows
it. The ROM entry point, image placement rules and any fixed bootstrap remain
platform concerns. For RP2350 the port uses Pico SDK flash operations and
`rom_chain_image()`. Its flash adapter requires protection of the first
sector and the running image. The application and service reserve watchdog scratch 0/1.
The application sets the request and resets the chip. The service consumes that
request once before bringing up any transport. For ESP, normal execution uses
a native application or a dedicated service app reached through the platform
boot path. The exact approach depends on the chip, partition rules and security
configuration.

## Optional modules

- **Networking.** Reuse NaWFstore and its profile storage on ESP-IDF. The Pico
  integration needs a CYW43 port and an adapter for the board's existing
  profile store. USB-only builds do not link a Wi-Fi provider.
- **Update transport.** USB and an optional small NaWServer HTTP page share one
  update flow. The flow can validate and stream an image into an application
  slot with bounded working memory.
- **UF2 and files.** UF2 supplies addressed firmware blocks. A USB drive
  showing an on-device folder is a separate USB Mass Storage and filesystem
  module. A simple initial use is a read-only export of selected files. A
  writable export needs exclusive ownership or an explicit synchronization
  policy for the filesystem.

## Build and status

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build -C Debug --output-on-failure
```

The host tests exercise flash bounds and protection, retained partitions,
layout publication dispatch and the one-shot service request. A Pico SDK link
check lives in `tests/rp2350`. Set `PICO_SDK_PATH`, `PICO_BOARD` and the vendor
toolchain when configuring that target.

The current delivery is the portable core and the RP2350 SDK adapter. Native
layout persistence, update journaling, ESP and RISC-V validation, and the
optional modules are separate integration stages.

[Pico SDK boot ROM API](https://www.raspberrypi.com/documentation/pico-sdk/runtime.html#group_pico_bootrom) ·
[ESP-IDF partition tables](https://docs.espressif.com/projects/esp-idf/en/latest/esp32/api-guides/partition-tables.html) ·
[UF2 format](https://github.com/microsoft/uf2)
