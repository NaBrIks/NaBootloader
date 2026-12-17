# ADR_20261217_docs: Documentation Genres, Naming, and Bilingual Rules

[Русский](ADR_20261217_docs_genres-and-naming.ru.md)

Status: **accepted**

In the context of adopting the **NaBrIks** organization-wide documentation
standard across `NaBootloader`, replacing an ad-hoc `docs/design(.ru).md`
guide and a single root `AGENTS.md` without an indexed `docs/` structure or
explicit subsystem zones, we decided to adopt the **SPLA lifespan-based
genre-and-naming layout** paired with the **NaBrIks bilingual `.md`/`.ru.md`
convention**, so every document's lifespan, subsystem scope, and maintenance
contract are clear from its path and filename while keeping all public
documentation available in both English and Russian.

## Context

Previously, `NaBootloader` held a 14-line root `AGENTS.md` and two
human-facing files under `docs/` (`docs/design.md` and `docs/design.ru.md`),
alongside bilingual `README(.ru).md` guides inside `boards/*/` and
`modules/*/`. While bilingual pairing was already followed in practice, the
repository lacked:

- a dedicated English-only `agents/` directory separating authoritative agent
  rules (architecture, build/test contracts, documentation conventions) from
  human guides;
- a `docs/README(.ru).md` index and `docs/adr/` decision log;
- a closed `<zone>` vocabulary for dated records (`ADR_`, `PLAN_`, `IDEA_`,
  `REVIEW_`);
- compliance with the organization rule banning `DESIGN` in filenames and
  genres.

## Decision

1. **Separate documentation by lifespan (genre) in both folder and prefix
   (`agents/documentation.md`):**
   - `agents/*.md` — authoritative agent-facing rules matching current code
     (**English only**).
   - `docs/adr/ADR_YYYYMMDD_<zone>_<short-name>(.ru).md` — **immutable**
     Architectural Decision Records; changed decisions create a new ADR and
     add a single `Superseded by` pointer in the old record.
   - `docs/plans/PLAN_YYYYMMDD_<zone>_<short-name>(.ru).md` — mutable execution
     plans carrying `in progress` / `closed` status.
   - `docs/ideas/IDEA_YYYYMMDD_<zone>_<short-name>(.ru).md` — early proposals
     and exploration notes.
   - `docs/reviews/REVIEW_YYYYMMDD_<zone>_<short-name>(.ru).md` —
     **immutable** point-in-time audits and verification snapshots.
   - `docs/readme_<topic>(.ru).md` — living user- and developer-facing guides
     indexed in `docs/README(.ru).md`.
   - Same-day collisions append `-2`, `-3`, etc. (`YYYYMMDD-2`) checked across
     `git log --all`.
2. **Closed `<zone>` vocabulary for `NaBootloader`:**
   `core`, `platform`, `boards`, `nvs`, `wifi`, `web`, `littlefs`, `build`,
   `docs`.
3. **Component-local `README(.ru).md` guides:**
   Board profiles (`boards/*/README(.ru).md`) and module guides
   (`modules/*/README(.ru).md`) remain co-located with their implementations and
   are indexed from `docs/README(.ru).md`. Vendored upstream provenance
   (`modules/nvs/vendor/esp-idf/UPSTREAM.md`) and root legal notices
   (`LICENSE`, `THIRD_PARTY_NOTICES.md`) stay in place.
4. **Bilingual pairing and `DESIGN` removal:**
   Every human-facing file under `docs/`, `boards/*/`, and `modules/*/`
   maintains `<stem>.md` (EN) + `<stem>.ru.md` (RU) with mutual top links.
   The legacy `docs/design(.ru).md` living architecture guide is renamed via
   `git mv` to `docs/readme_architecture(.ru).md`.
5. **Public repository hygiene:**
   Documentation, examples, and fixtures must never contain personal local
   filesystem paths, real device hardware IDs, LAN topology, credentials,
   `bootloader_key.h`, or Flash backup dumps.

## Consequences

- Agents and contributors immediately distinguish immutable records (`ADR_`,
  `REVIEW_`) from living architecture/build rules (`agents/`) and user guides
  (`docs/readme_*`, `boards/*/README*`, `modules/*/README*`).
- Git history for `docs/design(.ru).md` survives through `git mv` into
  `docs/readme_architecture(.ru).md`.
- Trade-off: authors and agents must keep English and Russian `docs/` pairs in
  sync, keep `agents/` synchronized with code changes in English, and check
  `git log --all` before picking dated filename slots.

## Rejected Alternatives

- **Keep `docs/design(.ru).md` in place:** Rejected because `DESIGN` mixes
  rationale with living architecture and violates the NaBrIks standard.
- **Move all board and module `README(.ru).md` files into `docs/`:** Rejected
  because board flash maps, build commands, and module APIs belong next to
  their `CMakeLists.txt` / `partitions.*` definitions and are already cleanly
  indexed from root `README(.ru).md` and `docs/README(.ru).md`.
- **Keep a single monolithic `AGENTS.md`:** Rejected because splitting rules
  into `agents/documentation.md`, `agents/architecture.md`, and
  `agents/build-and-test.md` scales cleanly as platform ports and modules grow.
