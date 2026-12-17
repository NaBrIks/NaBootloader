# NaBootloader Documentation Layout

> **Authoritative (`STOP`):** If a change modifies behavior, module contracts,
> board profiles, or build options governed by `agents/`, update the matching
> `agents/*.md` specification in the same work before finishing.

NaBootloader follows the **SPLA lifespan-based documentation layout** combined
with the **NaBrIks bilingual public-repository standard** (`.md` for English,
`.ru.md` for Russian with identical base stems).

The reasoning behind this layout lives in
[`ADR_20261217_docs_genres-and-naming`](../docs/adr/ADR_20261217_docs_genres-and-naming.md).

## Folders and genres

| Path | Prefix | Language | Contents | Lifecycle |
|---|---|---|---|---|
| `agents/` | — | **English only** | Agent-facing rules: current architecture, module boundaries, build/test contracts, documentation rules | Must match current code; a mismatch is a bug |
| `docs/adr/` | `ADR_` | `.md` (EN) + `.ru.md` (RU) | Architectural Decision Records: context, decision, consequences, rejected alternatives | **Never edited** once accepted |
| `docs/plans/` | `PLAN_` | `.md` (EN) + `.ru.md` (RU) | Work plans with explicit status (`in progress` / `closed`) | Edited while active, marked `closed` when done |
| `docs/ideas/` | `IDEA_` | `.md` (EN) + `.ru.md` (RU) | Early ideas, proposals, and exploration notes | Become a `PLAN_` / `ADR_` or are retired |
| `docs/reviews/` | `REVIEW_` | `.md` (EN) + `.ru.md` (RU) | Point-in-time code audits and verification snapshots | **Never edited** once recorded |
| `docs/` | `readme_` | `.md` (EN) + `.ru.md` (RU) | Living user- and developer-facing guides (`docs/README(.ru).md` index) | Edited to stay accurate |
| `boards/*/` / `modules/*/` | `README` | `.md` (EN) + `.ru.md` (RU) | Component-local board profiles, flash maps, verification logs, and module APIs | Edited alongside the board or module |

**Exception:** Vendored upstream provenance notes in
[`modules/nvs/vendor/esp-idf/UPSTREAM.md`](../modules/nvs/vendor/esp-idf/UPSTREAM.md)
and root legal files (`LICENSE`, `THIRD_PARTY_NOTICES.md`) stay in place under
upstream / legal conventions.

## File naming format

Dated records (`docs/adr/`, `docs/plans/`, `docs/ideas/`, `docs/reviews/`) use:

```text
GENRE_YYYYMMDD_<zone>_<short-name>.md
GENRE_YYYYMMDD_<zone>_<short-name>.ru.md
```

- **Same-day collisions:** Append `-2`, `-3`, ... to the date (`YYYYMMDD-2`,
  `YYYYMMDD-3`). Always check `git log --all` before selecting a slot so parallel
  branches do not collide.
- **`<short-name>`:** Two to four lowercase hyphenated words.
- **No `DESIGN`:** Never use the word `DESIGN` in filenames or document genres.
  Separate *why* (`ADR_`), *how it works now* (`agents/`, `readme_`), and
  *what we will do* (`PLAN_`).
- **History preservation:** Always rename or move tracked documentation with
  `git mv`.

## Closed `zone` list

Derived from `NaBootloader` subsystems:

| Zone | Scope |
|---|---|
| `core` | Portable C11 core (`include/nabootloader/{boot,flash}.h`, `src/`, `tests/core.c`) |
| `platform` | SoC/SDK ports (`platform/esp_idf/`, `platform/rp2350/`) |
| `boards` | Board profiles, flash maps, and service mains (`boards/*/`) |
| `nvs` | Optional non-ESP32 NVS v2 adapter (`modules/nvs/`) |
| `wifi` | Shared `NaWFstore` station adapters (`modules/esp_station/`, `modules/pico_wifi/`) |
| `web` | `NaWServer` OTA service, access keys, styling/branding, partition API (`modules/web/`, `modules/esp_web/`, `modules/esp_access/`, `modules/esp_partitions/`) |
| `littlefs` | Optional LittleFS file browser and staged upload module (`modules/littlefs/`) |
| `build` | Root `CMakeLists.txt`, board `CMakeLists.txt`/`platformio.ini`/`sdkconfig.defaults`, dependency paths, test wiring |
| `docs` | Documentation layout, bilingual pairing, agent rules, and guides (`agents/`, `docs/`) |

A new zone is added only by updating this rule and the documentation ADR, never
ad hoc.

## Rules that matter

1. **Never edit an accepted `ADR_` or a recorded `REVIEW_`.** If a decision
   changes, write a new `ADR_` and add a single status line in the old record:
   `Superseded by ADR_YYYYMMDD_<zone>_<short-name>.md` (and Russian equivalent).
2. **Status lines** belong only in `ADR_` (`accepted` / `superseded by ...`)
   and `PLAN_` (`in progress` / `closed`).
3. **Bilingual pairing (`.md` + `.ru.md`):** Every human-facing document under
   `docs/`, `boards/*/`, `modules/*/`, and root `README(.ru).md` uses identical
   base stems (`<stem>.md` for English, `<stem>.ru.md` for Russian) with mutual
   language links at the top, updated together with verified relative links.
4. **Agent rules stay English-only (`agents/`):** `agents/*.md` enters LLM
   prompts directly. Keep readable source wrapping across Markdown files.
5. **Public repository hygiene:** Never commit personal local filesystem paths,
   real device hardware IDs, LAN topology, credentials, `bootloader_key.h`, or
   Flash backup dumps in documentation, fixtures, or examples.
