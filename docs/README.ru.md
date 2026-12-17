# Документация NaBootloader

[English](README.md) · [Главный README](../README.ru.md) ·
[Сторонние лицензии](../THIRD_PARTY_NOTICES.md)

У английской и русской версий документа общее базовое имя: `<stem>.md` (EN)
и `<stem>.ru.md` (RU). Правила жанров, именования и двуязычия описаны в
[`agents/documentation.md`](../agents/documentation.md).

## Живые руководства (`readme_*` и README компонентов)

- **Обзор архитектуры:** [RU](readme_architecture.ru.md) · [EN](readme_architecture.md)
- **Профиль платы ESP32-C6:** [RU](../boards/esp32_c6/README.ru.md) · [EN](../boards/esp32_c6/README.md)
- **Профиль платы ESP32-S3 DevKitC-1 N16R8:** [RU](../boards/esp32_s3/README.ru.md) · [EN](../boards/esp32_s3/README.md)
- **Профиль платы Pico 2 W:** [RU](../boards/pico2_w/README.ru.md) · [EN](../boards/pico2_w/README.md)
- **Веб-модуль обновления ESP-IDF:** [RU](../modules/esp_web/README.ru.md) · [EN](../modules/esp_web/README.md)
- **Подключаемый адаптер NVS (не ESP32):** [RU](../modules/nvs/README.ru.md) · [EN](../modules/nvs/README.md) ([Происхождение кода](../modules/nvs/vendor/esp-idf/UPSTREAM.md))

## Архитектурные решения (`adr/`)

Неизменяемые записи о принятых решениях и отвергнутых альтернативах:

- [`ADR_20261217_docs_genres-and-naming`](adr/ADR_20261217_docs_genres-and-naming.ru.md) ·
  [EN](adr/ADR_20261217_docs_genres-and-naming.md)

## Планы (`plans/`), идеи (`ideas/`) и ревью (`reviews/`)

Датированные планы, идеи и срезы ревью пока не заводились; будущие записи
создаются в формате `GENRE_YYYYMMDD_<zone>_<short-name>(.ru).md` согласно
[`agents/documentation.md`](../agents/documentation.md).

## Правила для агентов (`agents/`, только EN)

- [documentation.md](../agents/documentation.md) ·
  [architecture.md](../agents/architecture.md) ·
  [build-and-test.md](../agents/build-and-test.md)
