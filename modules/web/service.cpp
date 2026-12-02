#include "access.hpp"
#include "partitions.hpp"
#include "nabootloader/rp2350.h"
#include "board_layout.h"
#include "image_id.h"
#include "wifi.hpp"
#include "firmware_hash.hpp"
#include "bootloader_style.hpp"

#include "nabootloader/flash.h"
#include "hardware/watchdog.h"
#include "boot/picobin.h"
#include "pico/bootrom.h"
#include "pico/cyw43_arch.h"
#include "pico/sha256.h"
#include "pico/stdlib.h"
#include "FreeRTOS.h"
#include "task.h"
#include "lwip/stats.h"
#include <NaWServer/backends/lwip_tcp.h>
#include <NaWServer/backends/tcp.h>
#include <NaWServer/http_server.h>
#include <NaWServer/route.h>
#include <NaWServer/request.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <reent.h>

namespace nb::web
{
#define NB_WEB_ROUTE(name) extern NaWServer::Route name;
#define NB_WEB_LINK(path, label)
#define NB_WEB_BUSY(name) bool name();
#include "web_modules.inc"
#undef NB_WEB_ROUTE
#undef NB_WEB_LINK
#undef NB_WEB_BUSY
}

namespace
{
    using namespace NaWServer;

    constexpr uint32_t sector = 4096, page = 256;
    constexpr char image_id[] = NABOOTLOADER_HDMI_IMAGE_ID;
    std::atomic<bool> restart{};
    const nb_flash *flash;
    nb_status boot_status;
    uint32_t app_bytes;

    bool storageBusy()
    {
#define NB_WEB_ROUTE(name)
#define NB_WEB_LINK(path, label)
#define NB_WEB_BUSY(name) nb::web::name() ||
        return
#include "web_modules.inc"
            nb::web::partitionOperationBusy();
#undef NB_WEB_ROUTE
#undef NB_WEB_LINK
#undef NB_WEB_BUSY
    }

    void reportMemory()
    {
        cyw43_arch_lwip_begin();
        const auto heap_peak = lwip_stats.mem.max;
        const auto pool_peak = lwip_stats.memp[MEMP_PBUF_POOL]->max;
        cyw43_arch_lwip_end();
        std::printf("NaBootloader RAM RTOS min_free=%u lwIP heap_peak=%u pbuf_peak=%u\n",
            static_cast<unsigned>(xPortGetMinimumEverFreeHeapSize()),
            static_cast<unsigned>(heap_peak), static_cast<unsigned>(pool_peak));
    }

    int hex(char c)
    {
        if(c >= '0' && c <= '9') return c - '0';
        if(c >= 'a' && c <= 'f') return c - 'a' + 10;
        if(c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }

    class Update
    {
    public:
        BodyReceiver begin(HttpExchange &exchange)
        {
            char key[64], digest[65];
            const auto token = exchange.readHeader(nb::web::key_header, key, sizeof(key));
            const auto hash = exchange.readHeader("X-Firmware-SHA256", digest, sizeof(digest));
            const auto size = exchange.head().content_length;
            if(token.status != HeaderReadStatus::Ok || !nb::web::authorized({key, token.size}) ||
               hash.status != HeaderReadStatus::Ok || hash.size != 64 ||
               size < sector || size > app_bytes || restart || storageBusy() || busy_.exchange(true))
                return {};
            for(size_t i = 0; i < expected_hash_.size(); ++i)
            {
                const int a = hex(digest[2 * i]), b = hex(digest[2 * i + 1]);
                if(a < 0 || b < 0)
                {
                    busy_ = false;
                    return {};
                }
                expected_hash_[i] = static_cast<uint8_t>((a << 4) | b);
            }
            if(pico_sha256_try_start(&hash_, SHA256_BIG_ENDIAN, false) != PICO_OK)
            {
                busy_ = false;
                return {};
            }
            hashing_ = true;
            expected_ = size;
            offset_ = 0;
            used_ = 0;
            return {this,
                [](void *self, ByteView data) { return static_cast<Update *>(self)->consume(data); },
                [](void *self) { return static_cast<Update *>(self)->finish(); },
                [](void *self) { static_cast<Update *>(self)->cancel(); },
                [](void *self) { static_cast<Update *>(self)->busy_ = false; }};
        }

        bool busy() const { return busy_; }

    private:
        std::atomic<bool> busy_{false};
        pico_sha256_state_t hash_{};
        bool hashing_ = false;
        size_t expected_ = 0;
        uint32_t offset_ = 0, used_ = 0, publish_page_ = 0;
        std::array<uint8_t, 32> expected_hash_{};
        alignas(4) std::array<uint8_t, sector> first_{};
        alignas(4) std::array<uint8_t, sector> data_{};

        bool program(uint32_t relative, const uint8_t *data, uint32_t bytes)
        {
            const uint32_t physical = NB_APP_OFFSET + relative;
            if(nb_flash_program(flash, {physical, bytes}, data) != NB_OK)
                return false;
            alignas(4) uint8_t verify[page];
            for(uint32_t i = 0; i < bytes; i += page)
            {
                if(nb_flash_read(flash, {physical + i, page}, verify) != NB_OK ||
                   std::memcmp(verify, data + i, page) != 0)
                    return false;
            }
            return true;
        }

        bool findMetadataPage()
        {
            const auto tag = std::search(data_.begin(), data_.end(), image_id, image_id + sizeof(image_id));
            if(tag == data_.end())
                return false;
            constexpr uint32_t type = PICOBIN_IMAGE_TYPE_IMAGE_TYPE_EXE |
                PICOBIN_IMAGE_TYPE_EXE_SECURITY_AS_BITS(S) | PICOBIN_IMAGE_TYPE_EXE_CHIP_AS_BITS(RP2350);
            constexpr uint32_t image = (type << 16) | 0x100 | PICOBIN_BLOCK_ITEM_1BS_IMAGE_TYPE;
            bool found = false;
            for(uint32_t i = 0; i + 8 <= sector; i += 4)
            {
                uint32_t marker, item;
                std::memcpy(&marker, data_.data() + i, sizeof(marker));
                std::memcpy(&item, data_.data() + i + 4, sizeof(item));
                if(marker != PICOBIN_BLOCK_MARKER_START || item != image)
                    continue;
                const auto candidate = i / page * page;
                if(found && candidate != publish_page_)
                    return false;
                publish_page_ = candidate;
                found = true;
            }
            return found;
        }

        bool writeSector()
        {
            if(offset_ == 0)
            {
                if(!findMetadataPage())
                    return false;
                first_ = data_;
                // Keep the boot metadata erased until the complete image has been verified.
                if(nb_flash_erase(flash, {NB_APP_OFFSET, sector}) != NB_OK)
                    return false;
            }
            else
            {
                const uint32_t bytes = (used_ + page - 1) / page * page;
                std::fill(data_.begin() + used_, data_.begin() + bytes, 0xff);
                if(nb_flash_erase(flash, {NB_APP_OFFSET + offset_, sector}) != NB_OK ||
                   !program(offset_, data_.data(), bytes))
                    return false;
            }
            offset_ += used_;
            used_ = 0;
            return true;
        }

        BodyConsumeResult consume(ByteView data)
        {
            if(!hashing_ || data.size() > expected_ - offset_ - used_)
                return BodyConsumeResult::Error;
            pico_sha256_update_blocking(&hash_, data.data(), data.size());
            while(!data.empty())
            {
                const auto count = std::min<std::size_t>(data.size(), sector - used_);
                std::memcpy(data_.data() + used_, data.data(), count);
                used_ += count;
                data = {data.data() + count, data.size() - count};
                if(used_ == sector && !writeSector())
                    return BodyConsumeResult::Error;
            }
            taskYIELD();
            return BodyConsumeResult::Accepted;
        }

        bool finish()
        {
            if(!hashing_ || offset_ + used_ != expected_)
                return false;
            sha256_result_t digest;
            pico_sha256_finish(&hash_, &digest);
            hashing_ = false;
            if(std::memcmp(digest.bytes, expected_hash_.data(), expected_hash_.size()) != 0)
                return false;
            if(used_ && !writeSector())
                return false;
            const uint32_t tail = publish_page_ + page;
            if((publish_page_ == 0 || program(0, first_.data(), publish_page_)) &&
               (tail == sector || program(tail, first_.data() + tail, sector - tail)) &&
               program(publish_page_, first_.data() + publish_page_, page))
                return true;
            (void)nb_flash_erase(flash, {NB_APP_OFFSET, sector});
            return false;
        }

        void cancel()
        {
            if(hashing_)
                pico_sha256_cleanup(&hash_);
            hashing_ = false;
        }
    } update;

    constexpr char html[] = R"HTML(<!doctype html>
<html lang="en">
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>NaBootloader</title>
<link rel="icon" href="data:,"><style></style>
<header class="shell-header"><div class="shell-inner"><h1>NaBootloader</h1>
<nav class="shell-nav" id="modules">)HTML"
#define NB_WEB_ROUTE(name)
#define NB_WEB_LINK(path, label) "<a href=\"" path "\">" label "</a>"
#define NB_WEB_BUSY(name)
#include "web_modules.inc"
#undef NB_WEB_ROUTE
#undef NB_WEB_LINK
#undef NB_WEB_BUSY
    R"HTML(</nav><button type="button" class="language" id="language">Русский</button></div></header>
<main class="shell-main">
  <form id="update" novalidate>
    <div class="control-row">
      <label class="field"><span data-label="key">Update key</span><input id="key" type="password" autocomplete="off" required></label>
      <label class="field"><span data-label="image">Application .bin</span><input id="image" type="file" accept=".bin" required></label>
    </div>
    <div class="actions">
      <button id="write" class="primary" data-label="write">Write and launch</button>
      <button type="button" id="restart" data-label="restart">Launch installed</button>
      <span class="operation-status">
        <output id="state" class="operation-state" role="status" data-state="ready">Ready</output>
        <button type="button" class="icon" id="details" aria-label="Operation details">&#9432;</button>
      </span>
    </div>
  </form>
  <section aria-labelledby="partition-title">
    <div class="section-head"><h2 id="partition-title" data-label="partitions">Flash partitions</h2>
      <button type="button" id="partition-refresh" data-label="refresh">Refresh</button></div>
    <div class="table-scroll" role="region" aria-labelledby="partition-title" tabindex="0">
      <table class="partition-table" aria-labelledby="partition-title"><thead><tr>
        <th scope="col" data-label="partition">Partition</th>
        <th scope="col" class="number" data-label="offset">Offset</th>
        <th scope="col" class="number" data-label="kib">KiB</th>
        <th scope="col" data-label="writable">Raw write</th>
      </tr></thead><tbody id="partition-rows"></tbody></table>
    </div>
  </section>
</main>
<dialog id="result" aria-labelledby="result-title">
  <strong id="result-title" data-label="details">Operation details</strong>
  <p id="message"></p>
  <form method="dialog"><button data-label="close">Close</button></form>
</dialog>
<script type="module">
const byId = id => document.getElementById(id);
const languages = {
  en: {key:'Update key', image:'Application .bin', write:'Write and launch', restart:'Launch installed',
       details:'Operation details', close:'Close', ready:'Ready', working:'Working', done:'Restarting', error:'Failed',
       missingKey:'Enter the update key.', missingImage:'Choose an application .bin.',
       partitions:'Flash partitions', refresh:'Refresh', partition:'Partition', offset:'Offset', kib:'KiB',
       writable:'Raw write', yes:'Yes', read:'Read', invalidMap:'Invalid partition data.', files:'Files',
       offline:'Connection lost.', noApp:'The application did not respond.'},
  ru: {key:'Ключ обновления', image:'Приложение .bin', write:'Записать и запустить', restart:'Запустить установленное',
       details:'Подробности операции', close:'Закрыть', ready:'Готов', working:'Выполняется', done:'Перезапуск', error:'Ошибка',
       missingKey:'Введите ключ обновления.', missingImage:'Выберите образ приложения .bin.',
       partitions:'Разделы Flash', refresh:'Обновить', partition:'Раздел', offset:'Смещение', kib:'КиБ',
       writable:'Сырая запись', yes:'Да', read:'Считано', invalidMap:'Некорректные данные разделов.', files:'Файлы',
       offline:'Связь потеряна.', noApp:'Приложение не ответило.'}
};
const key = byId('key'), image = byId('image'), refresh = byId('partition-refresh'), state = byId('state');
const handoff = 'nabootloader.update-key', languageKey = 'nabootloader.language';
const savedLanguage = sessionStorage.getItem(languageKey);
let language = Object.hasOwn(languages, savedLanguage) ? savedLanguage : navigator.language.startsWith('ru') ? 'ru' : 'en';
let current = 'ready', percent = '';
key.value = sessionStorage.getItem(handoff) || '';
sessionStorage.removeItem(handoff);

function formatValues() {
  const size = new Intl.NumberFormat(language, {maximumFractionDigits:3});
  document.querySelectorAll('[data-bytes]').forEach(cell => cell.textContent = size.format(Number(cell.dataset.bytes) / 1024));
  document.querySelectorAll('[data-writable]').forEach(cell =>
    cell.textContent = cell.dataset.writable === 'true' ? languages[language].yes : '—');
}
function localize() {
  const labels = languages[language];
  document.documentElement.lang = language;
  document.querySelectorAll('[data-label]').forEach(node => node.textContent = labels[node.dataset.label]);
  const files = byId('modules').querySelector('a[href="/bootloader/files"]');
  if(files) files.textContent = labels.files;
  byId('language').textContent = language === 'ru' ? 'English' : 'Русский';
  byId('details').setAttribute('aria-label', labels.details);
  state.textContent = percent || labels[current];
  formatValues();
}
function busy() { return current === 'working' || current === 'done'; }
function report(next, detail = '') {
  current = next;
  percent = '';
  state.dataset.state = next;
  state.textContent = languages[language][next];
  byId('message').textContent = detail;
  for(const button of [byId('write'), byId('restart'), refresh]) button.disabled = busy();
}
function requireInput(field, message) {
  if(field.value) return true;
  field.setAttribute('aria-invalid', 'true');
  field.focus({preventScroll:true});
  report('error', languages[language][message]);
  return false;
}
async function readPartitions() {
  if(busy() || !requireInput(key, 'missingKey')) return;
  report('working');
  try {
    const response = await fetch('/api/bootloader/partitions', {headers:{'X-Update-Key':key.value}, cache:'no-store'});
    if(!response.ok) {
      if(response.status === 403) key.setAttribute('aria-invalid', 'true');
      report('error', `${response.status} ${await response.text()}`);
      return;
    }
    const parts = await response.json();
    if(!Array.isArray(parts)) throw new Error(languages[language].invalidMap);
    const fragment = document.createDocumentFragment();
    for(const part of parts) {
      if(!part || typeof part.name !== 'string' || !Number.isSafeInteger(part.offset) || part.offset < 0 ||
         !Number.isSafeInteger(part.bytes) || part.bytes <= 0 || typeof part.writable !== 'boolean')
        throw new Error(languages[language].invalidMap);
      const row = document.createElement('tr');
      row.insertCell().textContent = part.name;
      const offset = row.insertCell();
      offset.className = 'number address';
      offset.textContent = '0x' + part.offset.toString(16).padStart(6, '0');
      const size = row.insertCell();
      size.className = 'number';
      size.dataset.bytes = part.bytes;
      row.insertCell().dataset.writable = part.writable;
      fragment.appendChild(row);
    }
    byId('partition-rows').replaceChildren(fragment);
    formatValues();
    report('read');
  } catch(error) { report('error', String(error)); }
}
async function openApplication() {
  for(let i = 0; i < 60; ++i) {
    await new Promise(resolve => setTimeout(resolve, 750));
    try {
      const response = await fetch('/health', {cache:'no-store', signal:AbortSignal.timeout(1400)});
      if(response.ok) { location.assign('/'); return; }
    } catch {}
  }
  report('error', languages[language].noApp);
}
async function send(operation) {
  if(busy() || !requireInput(key, 'missingKey')) return;
  if(operation === 'firmware' && !requireInput(image, 'missingImage')) return;
  report('working');
  try {
    const xhr = new XMLHttpRequest();
    xhr.open('POST', '/api/bootloader/' + operation);
    xhr.setRequestHeader('X-Update-Key', key.value);
    const file = operation === 'firmware' ? image.files[0] : null;
    if(file) {
      const {firmwareHash} = await import('/bootloader-sha256.mjs');
      xhr.setRequestHeader('X-Firmware-SHA256', await firmwareHash(file));
      xhr.setRequestHeader('Content-Type', 'application/octet-stream');
      xhr.upload.onprogress = event => {
        if(event.lengthComputable) state.textContent = percent = Math.floor(event.loaded * 100 / event.total) + '%';
      };
    }
    xhr.onerror = () => report('error', languages[language].offline);
    xhr.onload = () => {
      if(xhr.status === 403) key.setAttribute('aria-invalid', 'true');
      const detail = `${xhr.status} ${xhr.responseText}`;
      report(xhr.status === 202 ? 'done' : 'error', detail);
      if(xhr.status === 202) openApplication();
    };
    xhr.send(file);
  } catch(error) { report('error', String(error)); }
}
key.oninput = () => key.removeAttribute('aria-invalid');
image.onchange = () => image.removeAttribute('aria-invalid');
byId('modules').onclick = event => {
  if(!event.target.closest('a')) return;
  if(busy()) event.preventDefault();
  else if(key.value) sessionStorage.setItem(handoff, key.value);
};
byId('language').onclick = () => {
  language = language === 'ru' ? 'en' : 'ru';
  sessionStorage.setItem(languageKey, language);
  localize();
};
byId('details').onclick = () => byId('result').showModal();
byId('restart').onclick = () => send('restart');
byId('update').onsubmit = event => { event.preventDefault(); send('firmware'); };
refresh.onclick = readPartitions;
localize();
if(key.value) readPartitions();
</script>
</html>)HTML";

    SendResult index(Response &response)
    {
        static constexpr nb::web::StyledPage page(html);
        static_assert(!page.tail.empty());
        return nb::web::serveStyledPage(response, page);
    }

    SendResult status(Response &response)
    {
        (void)response.header("Cache-Control", "no-store");
        return response.text(200, "NaBootloader");
    }

    SendResult accepted(Response &response)
    {
        const auto result = response.text(202, "Restarting application");
        if(result == SendResult::Ok)
        {
            reportMemory();
            restart = true;
        }
        return result;
    }

    SendResult reboot(Request &request, Response &response)
    {
        if(!nb::web::authorized(request.header(nb::web::key_header).value_or("")))
            return response.text(403, "Update key rejected");
        if(update.busy() || storageBusy()) return response.text(409, "Update in progress");
        return accepted(response);
    }

    SendResult hashModule(Response &response)
    {
        return response.sendImmutable(200, "text/javascript; charset=utf-8",
            {reinterpret_cast<const uint8_t *>(firmware_hash), sizeof(firmware_hash) - 1});
    }

    Route home("/", HttpMethod::Get, index);
    Route hash_route("/bootloader-sha256.mjs", HttpMethod::Get, hashModule);
    Route style_route("/bootloader.css", HttpMethod::Get, nb::web::serveStylesheet);
    Route page_route("/bootloader", HttpMethod::Get, index);
    Route status_route(nb::web::status_path, HttpMethod::Get, status);
    Route reboot_route("/api/bootloader/restart", HttpMethod::Post, reboot);
    Route firmware_route("/api/bootloader/firmware", HttpMethod::Post, accepted, {}, {}, {}, {},
        {BodyMode::Stream, PICO_FLASH_SIZE_BYTES, 1024, nullptr,
            [](void *, HttpExchange &exchange) { return update.begin(exchange); }});
    HandlerBase *const routes[]{&home, &hash_route, &style_route, &page_route, &status_route, &reboot_route, &firmware_route,
        &nb::web::partition_list, &nb::web::partition_download, &nb::web::partition_write,
        &nb::web::partition_erase, &nb::web::layout_download, &nb::web::layout_write,
#define NB_WEB_ROUTE(name) &nb::web::name,
#define NB_WEB_LINK(path, label)
#define NB_WEB_BUSY(name)
#include "web_modules.inc"
#undef NB_WEB_ROUTE
#undef NB_WEB_LINK
#undef NB_WEB_BUSY
    };

    TcpOptions options()
    {
        TcpOptions result;
        result.bind_address = "0.0.0.0";
        result.port = 80;
        result.backlog = 1;
        result.no_progress_timeout_ms = 10000;
        result.http_memory.enabled = true;
        result.http_memory.initial_requests = 1;
        result.http_memory.maximum_requests = 1;
        result.managed.header_bytes = 1536;
        return result;
    }

    HttpLimits limits()
    {
        HttpLimits result;
        result.max_connections = 1;
        result.max_header_bytes = 1536;
        result.max_body_size = 1024;
        result.exchange_timeout_ms = 120000;
        return result;
    }

    tcp::LwipTransport transport;
    TcpHttpBackend backend(transport, options());
    HttpServer server(backend, routes, limits());

    void service(void *)
    {
        std::printf("NaBootloader boot=%d app_offset=%08lx\n",
            static_cast<int>(boot_status), static_cast<unsigned long>(NB_APP_OFFSET));
        const bool wifi_started = cyw43_arch_init() == 0 && nb::wifi::start();
        bool listening = false;
        for(;;)
        {
            if(wifi_started && nb::wifi::online() && !listening)
            {
                listening = transport.start().status == tcp::Status::Ok && server.begin() == HttpError::Ok;
                if(listening) std::printf("NaBootloader HTTP ready\n");
            }
            const int input = getchar_timeout_us(0);
            if(nb::web::partitionLayoutPublished())
            {
                vTaskDelay(pdMS_TO_TICKS(750));
                nb_rp2350_request_service();
            }
            if(input == 'b' && !update.busy() && !storageBusy()) reset_usb_boot(0, 0);
            if((input == 'a' && !update.busy() && !storageBusy()) || restart)
            {
                vTaskDelay(pdMS_TO_TICKS(750));
                watchdog_reboot(0, 0, 10);
            }
            if(input == 'r')
            {
                char ip[16]{};
                if(listening)
                {
                    cyw43_arch_lwip_begin();
                    ip4addr_ntoa_r(netif_ip4_addr(&cyw43_state.netif[CYW43_ITF_STA]), ip, sizeof(ip));
                    cyw43_arch_lwip_end();
                }
                if(wifi_started)
                {
                    nb::wifi::report();
                    reportMemory();
                }
                const auto diagnostics = backend.diagnostics();
                std::printf("NaBootloader service IP=%s HTTP=%u state=%d native=%d\n",
                    ip, listening, static_cast<int>(diagnostics.state), diagnostics.native_error);
            }
            vTaskDelay(pdMS_TO_TICKS(20));
        }
    }
}

extern "C" void nb_web_run(const nb_flash *storage, nb_status boot)
{
    flash = storage;
    boot_status = boot;
    nb_rp2350_partition app{};
    app_bytes = nb_rp2350_partition_read(3, &app) == NB_OK ? app.span.size : 0;
    (void)nb::web::startPartitions();
    if(xTaskCreate(service, "service", 2048, nullptr, 3, nullptr) == pdPASS)
        vTaskStartScheduler();
}

extern "C" void nb_set_reent(struct _reent *value)
{
    _impure_ptr = value;
}

extern "C" void nb_rtos_fault()
{
    panic("NaBootloader FreeRTOS assertion failed");
}
