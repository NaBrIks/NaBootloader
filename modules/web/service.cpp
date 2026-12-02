#include "access.hpp"
#include "partitions.hpp"
#include "nabootloader/rp2350.h"
#include "board_layout.h"
#include "image_id.h"
#include "wifi.hpp"
#include "firmware_hash.hpp"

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
<html lang="ru"><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>NaBootloader · Pico 2 W</title>
<style>
:root{color-scheme:light dark;font:15px system-ui}body{margin:20px;max-width:900px}
h1{font-size:19px;margin:0 0 12px}form{display:grid;grid-template-columns:max-content minmax(0,1fr);gap:7px 12px;align-items:center}
input,button{font:inherit;max-width:100%}.actions,output{grid-column:2}output{min-height:2.7em}progress{width:100%;grid-column:2}
table{border-collapse:collapse;width:100%;font-variant-numeric:tabular-nums}th,td{text-align:left;padding:3px 8px;border-bottom:1px solid GrayText}
th:nth-child(3),td:nth-child(3){text-align:right}
</style>
<h1>NaBootloader · Pico 2 W</h1>
<form id="update">
<label for="key">Ключ обновления</label><input id="key" type="password" autocomplete="off" required>
<label for="file">Образ приложения</label><input id="file" type="file" accept=".bin" required>
<div class="actions"><button>Записать прошивку</button> <button type="button" id="restart">Запустить приложение</button></div>
<progress id="progress" max="100" value="0"></progress><output id="status" role="status"></output>
</form>
<nav id="modules">)HTML"
#define NB_WEB_ROUTE(name)
#define NB_WEB_LINK(path, label) "<a href=\"" path "\">" label "</a> "
#define NB_WEB_BUSY(name)
#include "web_modules.inc"
#undef NB_WEB_ROUTE
#undef NB_WEB_LINK
#undef NB_WEB_BUSY
    R"HTML(</nav>
<section><h2>Разделы Flash</h2><button id="partitions" type="button">Обновить</button> <span id="partition-status" role="status"></span>
<table><thead><tr><th>Раздел</th><th>Адрес</th><th>КиБ</th><th>Сырая запись</th></tr></thead><tbody id="partition-rows"></tbody></table></section>
<script type="module">
import {firmwareHash} from "/bootloader-sha256.mjs";
const form=document.querySelector('#update'),key=document.querySelector('#key'),file=document.querySelector('#file');
const progress=document.querySelector('#progress'),status=document.querySelector('#status');
const buttons=[...form.querySelectorAll('button')];
key.value=sessionStorage.getItem('pico.update-key')||'';sessionStorage.removeItem('pico.update-key');
document.querySelector('#modules').onclick=e=>{
 if(e.target instanceof HTMLAnchorElement&&key.value)sessionStorage.setItem('pico.update-key',key.value);
};
async function partitions(){
 const msg=document.querySelector('#partition-status');
 try{
  const r=await fetch('/api/bootloader/partitions',{headers:{'X-Update-Key':key.value},cache:'no-store'});
  if(!r.ok)throw r.status;
  const body=document.querySelector('#partition-rows');
  body.replaceChildren();
  for(const p of await r.json()){
   const row=body.insertRow();
   for(const v of [p.name,'0x'+p.offset.toString(16).padStart(6,'0'),p.bytes/1024,p.writable?'Да':'—'])row.insertCell().textContent=v;
  }
  msg.textContent='';
 }catch(status){msg.textContent='Не удалось прочитать таблицу · '+status;}
}
document.querySelector('#partitions').onclick=partitions;
if(key.value)partitions();
async function openApplication(){
 for(let i=0;i<60;i++){
  await new Promise(resolve=>setTimeout(resolve,750));
  try{
   const r=await fetch('/health',{cache:'no-store',signal:AbortSignal.timeout(1400)});
   if(r.ok){location.assign('/');return;}
  }catch{}
 }
 status.value='Приложение не ответило';
}
function transact(path,body,hash){
 buttons.forEach(button=>button.disabled=true);
 const xhr=new XMLHttpRequest();
 xhr.open('POST',path);xhr.setRequestHeader('X-Update-Key',key.value);
 if(hash){xhr.setRequestHeader('X-Firmware-SHA256',hash);xhr.setRequestHeader('Content-Type','application/octet-stream');}
 xhr.upload.onprogress=e=>{if(e.lengthComputable){progress.value=100*e.loaded/e.total;status.value=e.loaded+'/'+e.total+' Б';}};
 xhr.onerror=()=>{status.value='Связь потеряна';buttons.forEach(button=>button.disabled=false);};
 xhr.onload=()=>{
  if(xhr.status!==202){status.value='Операция отклонена · HTTP '+xhr.status;buttons.forEach(button=>button.disabled=false);return;}
  status.value='Приложение запускается…';openApplication().finally(()=>buttons.forEach(button=>button.disabled=false));
 };
 xhr.send(body);
}
form.onsubmit=async e=>{
 e.preventDefault();progress.value=0;buttons.forEach(button=>button.disabled=true);
 try {
  status.value='Проверка образа…';
  const image=file.files[0];
  transact('/api/bootloader/firmware',image,await firmwareHash(image));
 } catch (error) {
  status.value=String(error);buttons.forEach(button=>button.disabled=false);
 }
};
document.querySelector('#restart').onclick=()=>{if(key.reportValidity())transact('/api/bootloader/restart',null);};
</script></html>)HTML";

    SendResult index(Response &response)
    {
        return response.sendImmutable(200, "text/html; charset=utf-8",
            {reinterpret_cast<const uint8_t *>(html), sizeof(html) - 1});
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
    Route page_route("/bootloader", HttpMethod::Get, index);
    Route status_route(nb::web::status_path, HttpMethod::Get, status);
    Route reboot_route("/api/bootloader/restart", HttpMethod::Post, reboot);
    Route firmware_route("/api/bootloader/firmware", HttpMethod::Post, accepted, {}, {}, {}, {},
        {BodyMode::Stream, PICO_FLASH_SIZE_BYTES, 1024, nullptr,
            [](void *, HttpExchange &exchange) { return update.begin(exchange); }});
    HandlerBase *const routes[]{&home, &hash_route, &page_route, &status_route, &reboot_route, &firmware_route,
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
