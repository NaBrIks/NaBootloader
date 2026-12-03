#include "access_http.hpp"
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
    std::atomic<bool> changing_key{};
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
            changing_key || nb::web::partitionOperationBusy();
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
            char digest[65];
            const auto hash = exchange.readHeader("X-Firmware-SHA256", digest, sizeof(digest));
            const auto size = exchange.head().content_length;
            if(!nb::web::requestAuthorized(exchange) ||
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
<header class="shell-header"><div class="shell-inner">
  <h1>NaBootloader</h1><nav class="shell-nav" id="modules">)HTML"
#define NB_WEB_ROUTE(name)
#define NB_WEB_LINK(path, label) "<a href=\"" path "\">" label "</a>"
#define NB_WEB_BUSY(name)
#include "web_modules.inc"
#undef NB_WEB_ROUTE
#undef NB_WEB_LINK
#undef NB_WEB_BUSY
    R"HTML(</nav></div></header>
<main class="shell-main">
<form id="update" novalidate>
  <div class="form-row">
    <label for="key">Update key</label>
    <div class="form-cell input-cell">
      <input id="key" type="password" autocomplete="off" spellcheck="false" autocapitalize="none">
      <button type="button" id="access" aria-haspopup="dialog">Access key</button>
    </div>
  </div>
  <div class="form-row">
    <label for="image">Application .bin</label>
    <div class="form-cell input-cell">
      <input id="image" type="file" accept=".bin" required>
      <button class="primary" id="write">Write and launch</button>
    </div>
  </div>
  <div class="form-row">
    <span>Installed application</span>
    <div class="form-cell"><button type="button" id="restart">Launch</button></div>
  </div>
  <div class="form-row">
    <span>Status</span>
    <div class="form-cell">
      <span class="operation-status">
        <output class="operation-state" id="state" role="status" data-state="ready">Ready</output>
        <button type="button" class="icon" id="details" aria-label="Operation details">&#9432;</button>
      </span>
    </div>
  </div>
</form>
<section aria-labelledby="partition-title">
  <div class="section-head">
    <h2 id="partition-title">Flash partitions</h2>
    <button type="button" id="partition-refresh">Refresh</button>
  </div>
  <div class="table-scroll" role="region" aria-labelledby="partition-title" tabindex="0">
    <table class="partition-table" aria-labelledby="partition-title">
      <thead><tr>
        <th scope="col">Partition</th>
        <th scope="col" class="number">Offset</th>
        <th scope="col" class="number">KiB</th>
        <th scope="col">Raw write</th>
      </tr></thead>
      <tbody id="partition-rows"></tbody>
    </table>
  </div>
</section>
</main>
<dialog id="access-dialog" aria-labelledby="access-title">
  <h2 id="access-title">Access key</h2>
  <form id="access-form" novalidate>
    <div class="form-row">
      <label for="access-current">Current key</label>
      <div class="form-cell input-cell"><input id="access-current" type="password" autocomplete="off" spellcheck="false" autocapitalize="none"></div>
    </div>
    <div class="form-row">
      <label for="access-new">New key</label>
      <div class="form-cell input-cell">
        <input id="access-new" type="password" autocomplete="off" spellcheck="false" autocapitalize="none">
        <button class="primary" id="access-save">Save key</button>
      </div>
    </div>
    <div class="form-row">
      <span>Protection</span>
      <div class="form-cell">
        <button type="button" id="access-clear">Clear key</button>
        <span class="operation-status">
          <output class="operation-state" id="access-state" role="status" data-state="ready">Unknown</output>
          <button type="button" class="icon" id="access-details" aria-label="Access key details">&#9432;</button>
        </span>
      </div>
    </div>
    <div class="form-footer">
      <button type="button" id="access-close">Close</button>
    </div>
  </form>
</dialog>
<dialog id="result" aria-labelledby="result-title">
  <h2 id="result-title">Operation details</h2>
  <p id="message"></p>
  <form method="dialog"><button>Close</button></form>
</dialog>
<script type="module">
const byId = id => document.getElementById(id);
const key = byId('key');
const image = byId('image');
const refresh = byId('partition-refresh');
const state = byId('state');
const accessDialog = byId('access-dialog');
const accessCurrent = byId('access-current');
const accessNew = byId('access-new');
const accessState = byId('access-state');
const accessPath = '/api/bootloader/access';
const handoff = 'nabootloader.update-key';
const labels = {ready:'Ready', working:'Working', done:'Restarting', error:'Failed', read:'Read'};
let accessRequired = null;
let detail = '';
let accessDetail = '';
key.value = sessionStorage.getItem(handoff) || '';
sessionStorage.removeItem(handoff);

function busy() { return state.dataset.state === 'working' || state.dataset.state === 'done'; }
function report(next, message = '') {
  state.dataset.state = next;
  state.textContent = labels[next];
  detail = message;
  for(const button of [byId('write'), byId('restart'), byId('access'), refresh])
    if(button) button.disabled = busy();
}
function markInvalid(field) {
  field.setAttribute('aria-invalid', 'true');
  field.focus({preventScroll:true});
}
function rejectMainKey() {
  accessRequired = true;
  markInvalid(key);
}
function updateHeaders(value = key.value) {
  return value ? {'X-Update-Key':value} : {};
}
async function responseMessage(response) { return response.status + ' ' + await response.text(); }
function showDetails(message) {
  byId('message').textContent = message;
  byId('result').showModal();
}

function reportAccess(next, text, message = '') {
  accessState.dataset.state = next;
  accessState.textContent = text;
  accessDetail = message;
  const pending = next === 'working';
  accessCurrent.disabled = pending || accessRequired === false;
  accessNew.disabled = pending;
  byId('access-save').disabled = pending;
  byId('access-clear').disabled = pending || accessRequired === false;
  byId('access-close').disabled = pending;
}
function openAccess() {
  accessCurrent.value = accessRequired === false ? '' : key.value;
  accessNew.value = '';
  accessCurrent.removeAttribute('aria-invalid');
  accessNew.removeAttribute('aria-invalid');
  const status = accessRequired === null ? 'Unknown' : accessRequired ? 'Key required' : 'Open access';
  reportAccess('ready', status, 'Save a key to require it for service operations. Clear the key to allow open access.');
  accessDialog.showModal();
}
async function changeAccess(method) {
  if(accessState.dataset.state === 'working') return;
  const newKey = accessNew.value;
  if(method === 'PUT' && (!newKey.length || newKey.length > 63 || /[^!-~]/.test(newKey))) {
    reportAccess('error', 'Invalid new key', 'Use 1–63 printable ASCII characters without spaces.');
    markInvalid(accessNew);
    return;
  }
  const headers = updateHeaders(accessCurrent.value);
  if(method === 'PUT') headers['X-New-Update-Key'] = newKey;
  reportAccess('working', 'Working');
  try {
    const response = await fetch(accessPath, {method, headers});
    if(response.status !== 204) {
      if(response.status === 403) accessRequired = true;
      reportAccess('error', response.status === 403 ? 'Key rejected' : 'Failed', await responseMessage(response));
      if(response.status === 403) markInvalid(accessCurrent);
      return;
    }
    accessRequired = method === 'PUT';
    key.value = accessRequired ? newKey : '';
    key.removeAttribute('aria-invalid');
    accessCurrent.value = key.value;
    accessNew.value = '';
    accessCurrent.removeAttribute('aria-invalid');
    accessNew.removeAttribute('aria-invalid');
    report('ready');
    reportAccess('saved', accessRequired ? 'Key saved' : 'Key cleared',
      accessRequired ? 'Service operations now require the new key.' : 'Service operations now use open access.');
  } catch(error) {
    reportAccess('error', 'Failed', String(error));
  }
}
function firmwareInput(operation) {
  if(operation !== 'firmware' || image.files.length) return true;
  report('error', 'Choose an application .bin.');
  markInvalid(image);
  return false;
}
async function readPartitions() {
  if(busy()) return;
  report('working');
  try {
    const response = await fetch('/api/bootloader/partitions', {headers:updateHeaders(), cache:'no-store'});
    if(!response.ok) {
      report('error', await responseMessage(response));
      if(response.status === 403) rejectMainKey();
      return;
    }
    const parts = await response.json();
    const invalid = 'Invalid partition data.';
    if(!Array.isArray(parts)) throw new Error(invalid);
    const formatKiB = new Intl.NumberFormat('en', {maximumFractionDigits:3});
    const fragment = document.createDocumentFragment();
    for(const part of parts) {
      if(!part || typeof part.name !== 'string' || !Number.isSafeInteger(part.offset) || part.offset < 0 ||
         !Number.isSafeInteger(part.bytes) || part.bytes <= 0 || typeof part.writable !== 'boolean')
        throw new Error(invalid);
      const row = document.createElement('tr');
      row.insertCell().textContent = part.name;
      const offset = row.insertCell();
      offset.className = 'number address';
      offset.textContent = '0x' + part.offset.toString(16).padStart(6, '0');
      const size = row.insertCell();
      size.className = 'number';
      size.textContent = formatKiB.format(part.bytes / 1024);
      row.insertCell().textContent = part.writable ? 'Yes' : '—';
      fragment.appendChild(row);
    }
    byId('partition-rows').replaceChildren(fragment);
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
  report('error', 'The application did not respond.');
}
async function send(operation) {
  if(busy() || !firmwareInput(operation)) return;
  report('working');
  try {
    const xhr = new XMLHttpRequest();
    xhr.open('POST', '/api/bootloader/' + operation);
    if(key.value) xhr.setRequestHeader('X-Update-Key', key.value);
    const file = operation === 'firmware' ? image.files[0] : null;
    if(file) {
      const {firmwareHash} = await import('/bootloader-sha256.mjs');
      xhr.setRequestHeader('X-Firmware-SHA256', await firmwareHash(file));
      xhr.setRequestHeader('Content-Type', 'application/octet-stream');
      xhr.upload.onprogress = event => {
        if(event.lengthComputable) state.textContent = Math.floor(event.loaded * 100 / event.total) + '%';
      };
    }
    xhr.onerror = () => report('error', 'Connection lost.');
    xhr.onload = () => {
      report(xhr.status === 202 ? 'done' : 'error', xhr.status + ' ' + xhr.responseText);
      if(xhr.status === 403) rejectMainKey();
      if(xhr.status === 202) openApplication();
    };
    xhr.send(file);
  } catch(error) { report('error', String(error)); }
}
for(const input of [key, image, accessCurrent, accessNew])
  input.oninput = () => input.removeAttribute('aria-invalid');
byId('modules').onclick = event => {
  if(!event.target.closest('a')) return;
  if(busy()) event.preventDefault();
  else if(key.value) sessionStorage.setItem(handoff, key.value);
};
byId('details').onclick = () => showDetails(detail);
byId('access').onclick = openAccess;
byId('access-close').onclick = () => accessDialog.close();
byId('access-details').onclick = () => showDetails(accessDetail);
byId('access-clear').onclick = () => changeAccess('DELETE');
byId('access-form').onsubmit = event => { event.preventDefault(); changeAccess('PUT'); };
accessDialog.oncancel = event => {
  if(accessState.dataset.state === 'working') event.preventDefault();
};
accessDialog.onclose = () => { accessCurrent.value = ''; accessNew.value = ''; };
byId('restart').onclick = () => send('restart');
byId('update').onsubmit = event => { event.preventDefault(); send('firmware'); };
if(refresh) refresh.onclick = readPartitions;

async function initialize() {
  report('working');
  try {
    const response = await fetch(accessPath, {cache:'no-store', signal:AbortSignal.timeout(4000)});
    if(!response.ok) throw new Error(await responseMessage(response));
    const data = await response.json();
    if(!data || typeof data.required !== 'boolean') throw new Error('Invalid access configuration.');
    accessRequired = data.required;
    report('ready');
    if(refresh && (accessRequired === false || key.value)) readPartitions();
  } catch(error) { report('error', String(error)); }
}
initialize();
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
        if(!nb::web::requestAuthorized(request))
            return response.text(403, "Update key rejected");
        if(update.busy() || storageBusy()) return response.text(409, "Update in progress");
        return accepted(response);
    }

    SendResult changeKey(Request &request, Response &response, bool clear)
    {
        if(update.busy() || restart || storageBusy() || changing_key.exchange(true))
            return nb::web::changeAccessKey(request, response, clear, true);
        const auto result = nb::web::changeAccessKey(request, response, clear);
        changing_key = false;
        return result;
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
    Route access_state(nb::web::access_path, HttpMethod::Get, nb::web::accessStatus);
    Route access_set(nb::web::access_path, HttpMethod::Put, +[](Request &request, Response &response) {
        return changeKey(request, response, false);
    });
    Route access_clear(nb::web::access_path, HttpMethod::Delete, +[](Request &request, Response &response) {
        return changeKey(request, response, true);
    });
    Route reboot_route("/api/bootloader/restart", HttpMethod::Post, reboot);
    nb::web::RequireAccessKey upload_key;
    const auto upload_key_chain = makeHeaderChain(upload_key);
    Route firmware_route("/api/bootloader/firmware", HttpMethod::Post, accepted, {}, {}, {}, upload_key_chain,
        {BodyMode::Stream, PICO_FLASH_SIZE_BYTES, 1024, nullptr,
            [](void *, HttpExchange &exchange) { return update.begin(exchange); }});
    HandlerBase *const routes[]{&home, &hash_route, &style_route, &page_route, &status_route, &access_state, &access_set, &access_clear,
        &reboot_route, &firmware_route,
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
        const bool access_ready = wifi_started && nb::web::initializeAccessKey();
        if(wifi_started && !access_ready) std::printf("NaBootloader access key storage unavailable\n");
        bool listening = false;
        for(;;)
        {
            if(access_ready && nb::wifi::online() && !listening)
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
                restart = true;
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
