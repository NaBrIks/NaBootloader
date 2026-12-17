# NaBootloader

Before modifying code or documentation, read [`agents/documentation.md`](agents/documentation.md),
[`agents/architecture.md`](agents/architecture.md), and
[`agents/build-and-test.md`](agents/build-and-test.md).

## Core Invariants

- Keep the portable C11 core (`include/`, `src/`) independent of processor,
  SDK, transport, filesystem, network configuration, and image format.
- Keep processor-specific reset, boot, flash I/O, and layout publication in
  `platform/` ports. Board profiles in `boards/` supply physical flash geometry,
  protected ranges, boot selection wiring, and module choices.
- Keep optional NVS (`modules/nvs`), Wi-Fi (`modules/esp_station`,
  `modules/pico_wifi`), HTTP update/partition services (`modules/web`,
  `modules/esp_web`, `modules/esp_access`, `modules/esp_partitions`), and
  LittleFS file access (`modules/littlefs`) in independently selected modules.
  Reuse existing `NaWFstore` profiles through a platform adapter without
  exposing credentials or overwriting product startup policy.
- Test bounds, protected ranges, alignment, and retained partitions before
  adding any mutating operation. Never run a layout migration on a connected
  board without checking its running flash map and verifying recovery on that
  target.

## Documentation & Hygiene

- Documentation follows the NaBrIks genre-and-naming standard recorded in
  [`ADR_20261217_docs_genres-and-naming`](docs/adr/ADR_20261217_docs_genres-and-naming.md)
  and [`agents/documentation.md`](agents/documentation.md).
- `agents/*.md` stays **English-only** and must be updated in the same change
  when code alters architecture, modules, or build/test contracts.
- Public documentation under `docs/`, `boards/*/`, and `modules/*/` maintains
  paired `<stem>.md` (EN) and `<stem>.ru.md` (RU) files with mutual top links
  and readable source wrapping.
- Never commit personal local filesystem paths, real device hardware IDs, LAN
  topology, credentials, `bootloader_key.h`, or Flash dumps.
