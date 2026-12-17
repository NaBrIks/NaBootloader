# NaBootloader Current Architecture

> **Authoritative (`STOP`):** Must match the implemented codebase across
> `include/`, `src/`, `platform/`, `boards/`, and `modules/`. User-facing
> overview: [`readme_architecture.md`](../docs/readme_architecture.md).

## Layer Boundaries

1. **Portable C11 Core (`include/nabootloader/`, `src/`, `tests/core.c`):**
   - Zero external dependencies (`c_std_11`, `C_EXTENSIONS OFF`).
   - `nb_flash` (`flash.h`/`flash.c`) validates flash geometry (`size`,
     `erase_size`, `program_size` divisibility), span bounds, erase/program
     alignment, and `protected_ranges` on every erase, program, and layout
     validation call.
   - `nb_layout_validate_change()` / `nb_layout_apply()` require unique IDs,
     ascending non-overlapping erase-aligned spans outside `protected_ranges`,
     and exact preservation (`id`, `offset`, `size`, `NB_PARTITION_RETAIN` flag)
     of retained entries. `nb_layout_publish_fn` must keep a full layout
     recoverable across power loss; layout publication changes metadata only.
   - `nb_boot_try_application()` (`boot.h`/`boot.c`) consumes the one-shot
     service request (`take_service_request`), validates the application span
     against `nb_flash`, and calls `launch`.

2. **Platform Ports (`platform/esp_idf/`, `platform/rp2350/`):**
   - **ESP-IDF (`nabootloader/esp_idf.h`):**
     - `nb_esp_flash_init()` uses `4096`-byte erase and `1`-byte program units,
       rejects encrypted flash (`esp_flash_encryption_enabled()`), and requires
       `protected_ranges` to cover `[0, CONFIG_PARTITION_TABLE_OFFSET + 4096)`
       and the running partition.
     - Expects `factory` for the service (`nb_esp_service_partition()`) and
       `ota_0` for the sole application (`nb_esp_app_partition()`).
     - `nb_esp_try_lock()` / `nb_esp_unlock()` serialize updates and boot
       selection; `nb_esp_select_service()`, `nb_esp_select_application()`, and
       `nb_esp_request_service()` manage `otadata` switching.
   - **RP2350 (`nabootloader/rp2350.h`):**
     - `nb_rp2350_flash_init()` bridges Boot ROM flash operations via
       `bootrom_try_acquire_lock` + `flash_safe_execute`, rejects non-SRAM
       read/program buffers, and requires `protected_ranges` to cover sector `0`
       and the running flash binary (`__flash_binary_start..__flash_binary_end`).
     - `nb_rp2350_request_service()` writes `0x4E425350` and its bitwise inverse
       to watchdog scratch registers `0` and `1` and triggers `watchdog_reboot`.
     - `nb_rp2350_boot_ops()` launches via `rom_chain_image()` using a
       word-aligned `>= 3264`-byte workarea (board `boot_workarea[832]` in
       `.nb_rom_workarea` / `SCRATCH_X`).
     - `nb_rp2350_partition_count()` / `nb_rp2350_partition_read()` inspect the
       active Boot ROM table; `nb_rp2350_partition_publish()` validates a
       4096-byte hashed `picotool` table (keeping partitions `0..3` offsets,
       flags, names, and `0..2` sizes fixed, and requiring secure-only `rw`
       permissions on user partitions `>= 4`), then erases/programs/reads back
       sector `0` with rollback to the saved previous sector on error.

3. **Board Profiles (`boards/esp32_c6/`, `boards/esp32_s3/`, `boards/pico2_w/`, `boards/esp_idf_service/`):**
   - `boards/esp_idf_service` shares ESP-IDF startup validation (`flash_size`,
     optional `exact_physical_size`, partition match, running in `factory`),
     USB Serial/JTAG console (`r` status, `a` launch application), and
     conditional `NABOOTLOADER_WIFI` / `NABOOTLOADER_WEB` initialization.
   - `boards/esp32_c6`: 4 MiB flash (`nvs` 24 KiB @ `0x9000`, `service` `factory`
     1024 KiB @ `0x10000`, `firmware` `ota_0` 2560 KiB @ `0x110000`, `otadata`
     8 KiB @ `0x390000`, `littlefs` 440 KiB @ `0x392000`); protects
     `[0, 0x392000)`.
   - `boards/esp32_s3`: 16 MiB flash + 8 MiB octal PSRAM (`nvs` 24 KiB @
     `0x9000`, `phy_init` 4 KiB @ `0xF000`, `service` `factory` 2 MiB @
     `0x10000`, `firmware` `ota_0` 5 MiB @ `0x210000`, `otadata` 8 KiB @
     `0x710000`, `project` SPIFFS 4 MiB @ `0xC00000`); protects the full 16 MiB
     raw flash and leaves `project` owned by the application.
   - `boards/pico2_w`: 4 MiB flash generated from `partitions.json` via
     `layout.cmake` -> `board_layout.h` (4 KiB ROM table, 456 KiB
     `NaBootloader`, 32 KiB `Shared NVS`, 4 KiB `NVS Erase Intent`, 3084 KiB
     `Application`, 500 KiB `LittleFS`), bounded by `loader_limit.ld`.

4. **Optional Modules (`modules/`):**
   - **`nvs` (`nabootloader_nvs`):** Synchronous unencrypted ESP-IDF NVS v2 blob
     API (`nabootloader/nvs.h`) over `nb_flash` + a separate 4 KiB erase-intent
     sector. Uses Apache-2.0 vendored `vendor/esp-idf` with documented
     recovery patches in `nvs_page.cpp`.
   - **`wifi` (`esp_station`, `pico_wifi`):** Connects using existing
     `NaWFstore` profiles (`nawfstore` namespace `cfg0`/`cfg1`) without
     mutating the product's `startup_enabled` setting or leaking credentials.
   - **`web` (`web/`, `esp_web`, `esp_access`, `esp_partitions`):** Serves `/`,
     `/bootloader`, `/bootloader.css`, `/bootloader-sha256.mjs`, and
     `/api/bootloader/{status,access,restart,firmware,partitions}` (plus RP2350
     `/api/bootloader/{layout,partition,partition/erase}`). Holds the first block
     (1024 B on ESP-IDF; 4096 B sector on RP2350, checking `NABOOTLOADER_HDMI_IMAGE_ID`
     and `IMAGE_DEF` page) in RAM until the full SHA-256 matches. Runtime
     `Access key` (1–63 visible ASCII bytes, no spaces) persists in NVS
     `nabootloader/update_key` and overrides optional compile-time
     `NABOOTLOADER_KEY_DIR/bootloader_key.h`; NVS read errors fail closed.
   - **`littlefs` (`NABOOTLOADER_LITTLEFS=ON`):** Registers `/bootloader/files`
     and `/api/bootloader/files[/file]` via `web_modules.inc`, mounts `littlefs`
     / `LittleFS` only while in service under the operation guard, streams
     uploads to `/.naboot-upload`, and publishes by atomic rename.
