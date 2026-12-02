#include "access.hpp"
#include "board_layout.h"
#include "nabootloader/rp2350.h"
#include "boot/picobin.h"
#include "lfs.h"
#include "pico.h"

#include <NaWServer/request.h>
#include <NaWServer/route.h>
#include <atomic>
#include <cstdio>
#include <cstring>

namespace nb::web
{
    namespace
    {
        using namespace NaWServer;

        constexpr auto path_header = "X-File-Path";
        constexpr auto temporary = "/.naboot-upload";
        constexpr unsigned sector = 4096, page = 256;
        constexpr nb_span protected_ranges[]{{0, NB_APP_OFFSET}};
        std::atomic<bool> busy{false};

        int hex(char c)
        {
            if(c >= '0' && c <= '9') return c - '0';
            if(c >= 'a' && c <= 'f') return c - 'a' + 10;
            if(c >= 'A' && c <= 'F') return c - 'A' + 10;
            return -1;
        }

        bool path(std::string_view encoded, char (&out)[512], bool directory)
        {
            if(encoded.empty()) return false;
            unsigned length = 0;
            for(std::size_t i = 0; i < encoded.size(); ++i)
            {
                unsigned char c = encoded[i];
                if(c == '%')
                {
                    if(encoded.size() - i < 3) return false;
                    const int a = hex(encoded[i + 1]), b = hex(encoded[i + 2]);
                    if(a < 0 || b < 0) return false;
                    c = static_cast<unsigned char>(a * 16 + b);
                    i += 2;
                }
                if(c < 32 || c == 127 || c == '\\' || length + 1 == sizeof(out)) return false;
                out[length++] = static_cast<char>(c);
            }
            out[length] = 0;
            if(out[0] != '/') return false;
            if(length == 1) return directory;
            for(const char *component = out + 1;;)
            {
                const char *slash = std::strchr(component, '/');
                const std::size_t size = slash ? static_cast<std::size_t>(slash - component) : std::strlen(component);
                if(!size || size > LFS_NAME_MAX || (size == 1 && component[0] == '.') ||
                   (size == 2 && std::memcmp(component, "..", 2) == 0)) return false;
                if(!slash) break;
                component = slash + 1;
            }
            return std::strcmp(out, temporary) != 0;
        }

        bool unescaped(unsigned char c)
        {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                   (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.';
        }

        bool allow(Request &request)
        {
            return authorized(request.header(key_header).value_or(""));
        }

        struct Filesystem
        {
            nb_flash flash{};
            nb_span region{};
            lfs_t fs{};
            lfs_config config{};
            lfs_file_t file{};
            lfs_file_config file_config{};
            lfs_dir_t dir{};
            alignas(4) uint8_t read_buffer[page], prog_buffer[page], file_buffer[page], lookahead[16];
            char target[512], row[3 * LFS_NAME_MAX + 32];
            unsigned row_size = 0, row_offset = 0;
            lfs_soff_t length = 0;
            uint32_t received = 0;
            bool mounted = false, file_open = false, dir_open = false, writing = false;

            static nb_span span(const lfs_config *cfg, lfs_block_t block, lfs_off_t offset, lfs_size_t size)
            {
                auto &self = *static_cast<Filesystem *>(cfg->context);
                if(block >= cfg->block_count || offset > sector || size > sector - offset) return {};
                return {self.region.offset + block * sector + offset, size};
            }

            bool mount()
            {
                const int count = nb_rp2350_partition_count();
                nb_rp2350_partition app{};
                if(nb_rp2350_partition_read(3, &app) != NB_OK || app.span.offset != NB_APP_OFFSET) return false;
                for(int i = 4; i < count; ++i)
                {
                    nb_rp2350_partition part{};
                    if(nb_rp2350_partition_read(i, &part) != NB_OK || std::strcmp(part.name, "LittleFS")) continue;
                    constexpr auto required = PICOBIN_PARTITION_PERMISSION_S_W_BITS | PICOBIN_PARTITION_PERMISSION_S_R_BITS;
                    if((part.flags & required) != required || part.span.offset < app.span.offset + app.span.size ||
                       part.span.offset >= PICO_FLASH_SIZE_BYTES || part.span.size > PICO_FLASH_SIZE_BYTES - part.span.offset ||
                       part.span.offset % sector || part.span.size % sector ||
                       nb_rp2350_flash_init(&flash, protected_ranges, 1) != NB_OK) return false;
                    region = part.span;
                    config.context = this;
                    config.read = [](const lfs_config *cfg, lfs_block_t block, lfs_off_t offset, void *data, lfs_size_t size) {
                        auto &self = *static_cast<Filesystem *>(cfg->context);
                        const auto range = span(cfg, block, offset, size);
                        return range.size && nb_flash_read(&self.flash, range, data) == NB_OK ? 0 : LFS_ERR_IO;
                    };
                    config.prog = [](const lfs_config *cfg, lfs_block_t block, lfs_off_t offset, const void *data, lfs_size_t size) {
                        auto &self = *static_cast<Filesystem *>(cfg->context);
                        const auto range = span(cfg, block, offset, size);
                        return range.size && nb_flash_program(&self.flash, range, data) == NB_OK ? 0 : LFS_ERR_IO;
                    };
                    config.erase = [](const lfs_config *cfg, lfs_block_t block) {
                        auto &self = *static_cast<Filesystem *>(cfg->context);
                        const auto range = span(cfg, block, 0, sector);
                        return range.size && nb_flash_erase(&self.flash, range) == NB_OK ? 0 : LFS_ERR_IO;
                    };
                    config.sync = [](const lfs_config *) { return 0; };
                    config.read_size = page;
                    config.prog_size = page;
                    config.block_size = sector;
                    config.block_count = region.size / sector;
                    config.block_cycles = 500;
                    config.cache_size = page;
                    config.lookahead_size = sizeof(lookahead);
                    config.read_buffer = read_buffer;
                    config.prog_buffer = prog_buffer;
                    config.lookahead_buffer = lookahead;
                    file_config.buffer = file_buffer;
                    mounted = lfs_mount(&fs, &config) == 0;
                    return mounted;
                }
                return false;
            }

            int open(const char *name, int flags)
            {
                const int result = lfs_file_opencfg(&fs, &file, name, flags, &file_config);
                file_open = result == 0;
                return result;
            }

            int close()
            {
                file_open = false;
                return lfs_file_close(&fs, &file);
            }

            void cancelUpload()
            {
                if(file_open) close();
                if(writing) lfs_remove(&fs, temporary);
                writing = false;
            }

            void release()
            {
                if(dir_open) lfs_dir_close(&fs, &dir);
                cancelUpload();
                if(mounted) lfs_unmount(&fs);
                dir_open = mounted = false;
                busy.store(false);
            }

            BodyReadResult directory(uint8_t *out, std::size_t capacity)
            {
                while(row_offset == row_size)
                {
                    lfs_info entry{};
                    const int result = lfs_dir_read(&fs, &dir, &entry);
                    if(result <= 0)
                        return {result ? BodyReadStatus::TransportError : BodyReadStatus::End, 0};
                    if(!std::strcmp(entry.name, ".") || !std::strcmp(entry.name, "..") ||
                       (!std::strcmp(target, "/") && !std::strcmp(entry.name, temporary + 1))) continue;
                    row_size = std::snprintf(row, sizeof(row), "%c\t%lu\t", entry.type == LFS_TYPE_DIR ? 'd' : 'f',
                        static_cast<unsigned long>(entry.size));
                    constexpr char digits[] = "0123456789ABCDEF";
                    for(auto *p = reinterpret_cast<const unsigned char *>(entry.name); *p; ++p)
                    {
                        if(unescaped(*p)) row[row_size++] = static_cast<char>(*p);
                        else
                        {
                            row[row_size++] = '%';
                            row[row_size++] = digits[*p >> 4];
                            row[row_size++] = digits[*p & 15];
                        }
                    }
                    row[row_size++] = '\n';
                    row_offset = 0;
                }
                const std::size_t count = row_size - row_offset < capacity ? row_size - row_offset : capacity;
                std::memcpy(out, row + row_offset, count);
                row_offset += count;
                return {BodyReadStatus::Data, count};
            }

            BodyReadResult download(std::size_t offset, uint8_t *out, std::size_t capacity)
            {
                if(static_cast<std::size_t>(lfs_file_tell(&fs, &file)) != offset)
                    return {BodyReadStatus::TransportError, 0};
                const auto count = lfs_file_read(&fs, &file, out, capacity);
                return {count > 0 ? BodyReadStatus::Data : BodyReadStatus::TransportError,
                    count > 0 ? static_cast<std::size_t>(count) : 0};
            }

            bool commit()
            {
                if(received != static_cast<uint32_t>(length) || close() < 0) return false;
                if(lfs_rename(&fs, temporary, target) < 0) return false;
                writing = false;
                return true;
            }
        } disk;

        SendResult fail(Response &response, int status, const char *message)
        {
            disk.release();
            return response.text(status, message);
        }

        SendResult list(Request &request, Response &response)
        {
            if(!allow(request)) return response.text(403, "Update key rejected");
            if(busy.exchange(true)) return response.text(409, "Filesystem busy");
            if(!path(request.header(path_header).value_or("/"), disk.target, true))
                return fail(response, 400, "Invalid path");
            if(!disk.mount()) return fail(response, 503, "LittleFS unavailable");
            if(lfs_dir_open(&disk.fs, &disk.dir, disk.target) < 0) return fail(response, 404, "Directory not found");
            disk.dir_open = true;
            const auto allocated = lfs_fs_size(&disk.fs);
            if(allocated < 0) return fail(response, 500, "Cannot read filesystem usage");
            disk.row_size = std::snprintf(disk.row, sizeof(disk.row), "%lu\t%lu\n",
                static_cast<unsigned long>(allocated) * sector, static_cast<unsigned long>(disk.region.size));
            disk.row_offset = 0;
            (void)response.header("Cache-Control", "no-store");
            return response.sendOwnedSource(200, "text/plain; charset=utf-8",
                {{&disk, static_cast<std::size_t>(disk.region.size) * 4,
                    [](void *self, std::size_t, uint8_t *bytes, std::size_t capacity) {
                        return static_cast<Filesystem *>(self)->directory(bytes, capacity);
                    }, true}, [](void *self) { static_cast<Filesystem *>(self)->release(); }});
        }

        SendResult download(Request &request, Response &response)
        {
            if(!allow(request)) return response.text(403, "Update key rejected");
            if(busy.exchange(true)) return response.text(409, "Filesystem busy");
            if(!path(request.header(path_header).value_or(""), disk.target, false))
                return fail(response, 400, "Invalid path");
            if(!disk.mount()) return fail(response, 503, "LittleFS unavailable");
            if(disk.open(disk.target, LFS_O_RDONLY) < 0) return fail(response, 404, "File not found");
            const auto bytes = lfs_file_size(&disk.fs, &disk.file);
            if(bytes < 0) return fail(response, 500, "Cannot read file size");
            (void)response.header("Cache-Control", "no-store");
            return response.sendOwnedSource(200, "application/octet-stream",
                {{&disk, static_cast<std::size_t>(bytes),
                    [](void *self, std::size_t offset, uint8_t *out, std::size_t capacity) {
                        return static_cast<Filesystem *>(self)->download(offset, out, capacity);
                    }}, [](void *self) { static_cast<Filesystem *>(self)->release(); }});
        }

        BodyReceiver upload(HttpExchange &exchange)
        {
            char token[64], encoded[768];
            const auto key = exchange.readHeader(key_header, token, sizeof(token));
            const auto name = exchange.readHeader(path_header, encoded, sizeof(encoded));
            if(key.status != HeaderReadStatus::Ok || !authorized({token, key.size}) ||
               name.status != HeaderReadStatus::Ok || busy.exchange(true)) return {};
            const auto bytes = exchange.head().content_length;
            if(!path({encoded, name.size}, disk.target, false) || !disk.mount() || bytes > disk.region.size)
            {
                disk.release();
                return {};
            }
            // The reserved staging name can survive a reset between write and publication.
            if(disk.open(temporary, LFS_O_WRONLY | LFS_O_CREAT | LFS_O_TRUNC) < 0)
            {
                disk.release();
                return {};
            }
            disk.writing = true;
            disk.length = static_cast<lfs_soff_t>(bytes);
            disk.received = 0;
            return {&disk,
                [](void *self, ByteView chunk) {
                    auto &fs = *static_cast<Filesystem *>(self);
                    if(lfs_file_write(&fs.fs, &fs.file, chunk.data(), chunk.size()) !=
                       static_cast<lfs_ssize_t>(chunk.size())) return BodyConsumeResult::Error;
                    fs.received += chunk.size();
                    return BodyConsumeResult::Accepted;
                },
                [](void *self) { return static_cast<Filesystem *>(self)->commit(); },
                [](void *self) { static_cast<Filesystem *>(self)->cancelUpload(); },
                [](void *self) { static_cast<Filesystem *>(self)->release(); }};
        }

        constexpr char html[] = R"HTML(<!doctype html><html lang="ru"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>NaBootloader · Файлы</title>
<style>
:root{color-scheme:light dark;font:15px system-ui}body{margin:20px;max-width:900px}
h1{font-size:19px}.bar{display:flex;align-items:center;gap:8px;flex-wrap:wrap}
input,button{font:inherit}table{width:100%;border-collapse:collapse;font-variant-numeric:tabular-nums}
th,td{text-align:left;border-bottom:1px solid GrayText;padding:3px 8px}th:nth-child(2),td:nth-child(2){text-align:right}
td button{background:none;border:0;color:LinkText;text-decoration:underline;padding:0;cursor:pointer}
#status{display:inline-block;min-width:12em}#dir{overflow-wrap:anywhere}
</style>
<a id="back" href="/bootloader">Загрузчик</a><h1>LittleFS</h1>
<div class="bar"><label for="key">Ключ обновления</label><input id="key" type="password" autocomplete="off">
<button id="refresh" type="button">Обновить</button><span id="usage"></span></div>
<p class="bar"><button id="up" type="button">Вверх</button><strong id="dir">/</strong>
<input id="file" type="file" aria-label="Файл для загрузки">
<button id="send" type="button">Загрузить</button><span id="status" role="status"></span></p>
<table><thead><tr><th>Имя</th><th>Байт</th></tr></thead><tbody id="entries"></tbody></table>
<script>
const el=id=>document.getElementById(id),key=el('key'),status=el('status');
let folder='/',pending=false;
key.value=sessionStorage.getItem('pico.update-key')||'';sessionStorage.removeItem('pico.update-key');
el('back').onclick=()=>{if(key.value)sessionStorage.setItem('pico.update-key',key.value);};
const fetchFile=(url,path,init={})=>fetch('/api/bootloader/files'+url,{...init,cache:'no-store',
 headers:{'X-Update-Key':key.value,'X-File-Path':encodeURIComponent(path),'Content-Type':'application/octet-stream'}})
 .then(r=>{if(!r.ok)throw new Error('HTTP '+r.status);return r;});
async function run(work){
 if(pending)return;
 if(!key.value){key.focus();return;}
 pending=true;
 try{status.textContent='';await work();}catch(e){status.textContent=e.message;}
 finally{pending=false;}
}
function join(dir,name){return dir==='/'?'/'+name:dir+'/'+name;}
async function load(dest){
 const data=(await (await fetchFile('',dest)).text()).trimEnd().split('\n');
 const [used,total]=data.shift().split('\t').map(Number);
 if(!Number.isFinite(total))throw new Error('Ответ LittleFS неполный');
 const rows=el('entries');
 rows.replaceChildren();
 for(const line of data){
  const [kind,bytes,encoded]=line.split('\t'),name=decodeURIComponent(encoded),path=join(dest,name);
  const row=rows.insertRow(),button=document.createElement('button');
  button.textContent=kind==='d'?name+'/':name;row.insertCell().append(button);
  row.insertCell().textContent=kind==='d'?'—':bytes;
  button.onclick=()=>run(async()=>{
   if(kind==='d'){await load(path);return;}
   const url=URL.createObjectURL(await (await fetchFile('/file',path)).blob()),a=document.createElement('a');
   a.href=url;a.download=name;a.click();setTimeout(()=>URL.revokeObjectURL(url),1000);
  });
 }
 folder=dest;el('dir').textContent=folder;
 el('usage').textContent=(used/1024)+' занято · '+((total-used)/1024)+' свободно · '+(total/1024)+' КиБ';
 el('up').disabled=folder==='/';
}
el('refresh').onclick=()=>run(()=>load(folder));
el('up').onclick=()=>run(()=>load(folder.slice(0,folder.lastIndexOf('/'))||'/'));
el('send').onclick=()=>run(async()=>{
 const input=el('file'),file=input.files[0];
 if(!file)return;
 await fetchFile('/file',join(folder,file.name),{method:'POST',body:file});
 input.value='';await load(folder);status.textContent='Файл записан';
});
key.onchange=()=>run(()=>load('/'));if(key.value)run(()=>load('/'));
</script></html>)HTML";

        SendResult pageUi(Response &response)
        {
            return response.sendImmutable(200, "text/html; charset=utf-8",
                {reinterpret_cast<const uint8_t *>(html), sizeof(html) - 1});
        }
    }

    bool littlefsBusy() { return busy.load(); }
    Route littlefs_page("/bootloader/files", HttpMethod::Get, pageUi);
    Route littlefs_list("/api/bootloader/files", HttpMethod::Get, list);
    Route littlefs_download("/api/bootloader/files/file", HttpMethod::Get, download);
    Route littlefs_upload("/api/bootloader/files/file", HttpMethod::Post,
        +[](Response &response) { return response.text(200, "Saved"); }, {}, {}, {}, {},
        {BodyMode::Stream, PICO_FLASH_SIZE_BYTES, 1024, nullptr,
            [](void *, HttpExchange &exchange) { return upload(exchange); }});
}
