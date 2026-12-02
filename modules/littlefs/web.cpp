#include "access.hpp"
#include "bootloader_style.hpp"
#include "storage.hpp"
#include "lfs.h"

#include <NaWServer/request.h>
#include <NaWServer/route.h>
#include <cstdio>
#include <cstring>

namespace nb::web
{
    namespace
    {
        using namespace NaWServer;

        constexpr auto path_header = "X-File-Path";
        constexpr auto temporary = "/.naboot-upload";
        constexpr unsigned sector = littlefs_sector, page = littlefs_page_size;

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
                if(!findLittlefsFlash(flash, region) || region.offset % sector || region.size % sector ||
                   region.size < 2 * sector || flash.geometry.erase_size != sector ||
                   page % flash.geometry.program_size) return false;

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
                unlockLittlefs();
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
            if(!lockLittlefs()) return response.text(409, "Filesystem busy");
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
            if(!lockLittlefs()) return response.text(409, "Filesystem busy");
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
               name.status != HeaderReadStatus::Ok || !lockLittlefs()) return {};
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

        constexpr char html[] = R"HTML(<!doctype html><html lang="en"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>NaBootloader · LittleFS</title>
<link rel="icon" href="data:,"><style></style>
<header class="shell-header"><div class="shell-inner"><h1>NaBootloader</h1>
<nav class="shell-nav"><a id="back" href="/bootloader" data-label="overview">Overview</a>
<a aria-current="page" data-label="files">Files</a></nav>
<button class="language" id="language" type="button">Русский</button></div></header>
<main class="shell-main">
<section aria-labelledby="files-title">
<div class="section-head"><h2 id="files-title">LittleFS</h2><span id="usage" class="usage"></span></div>
<div class="control-row">
<label class="field"><span data-label="key">Update key</span><input id="key" type="password" autocomplete="off"></label>
<button id="refresh" type="button" data-label="refresh">Refresh</button>
</div>
<div class="control-row">
<div class="actions"><button id="up" type="button" data-label="up" disabled>Up</button><strong id="dir" class="files-path" tabindex="0">/</strong></div>
<label class="field"><span data-label="file">File</span><input id="file" type="file"></label>
<div class="actions"><button id="send" class="primary" type="button" data-label="upload">Upload</button>
<output id="status" class="operation-state" role="status" data-state="ready">Ready</output>
<button id="details" class="icon" type="button" aria-label="LittleFS operation details" disabled>&#9432;</button></div>
</div>
<div class="table-scroll" id="files-scroll" role="region" aria-labelledby="files-title" tabindex="0">
<table class="file-table"><thead><tr><th scope="col" data-label="name">Name</th>
<th class="number" scope="col" data-label="bytes">Bytes</th></tr></thead><tbody id="entries"></tbody></table>
</div></section></main>
<dialog id="result" aria-labelledby="result-title"><strong id="result-title" data-label="details">LittleFS operation details</strong>
<p id="message"></p><form method="dialog"><button data-label="close">Close</button></form></dialog>
<script>
const el=id=>document.getElementById(id),key=el('key'),status=el('status');
const handoff='nabootloader.update-key',languageKey='nabootloader.language';
const labels={
 en:{overview:'Overview',files:'Files',key:'Update key',refresh:'Refresh',up:'Up',file:'File',
     upload:'Upload',name:'Name',bytes:'Bytes',details:'LittleFS operation details',close:'Close',
     ready:'Ready',working:'Working',saved:'Saved',error:'Failed',missingKey:'Enter the update key.',
     invalidList:'Incomplete LittleFS listing.',fileSaved:'File saved.',used:'used',free:'free',kib:'KiB'},
 ru:{overview:'Обзор',files:'Файлы',key:'Ключ обновления',refresh:'Обновить',up:'Вверх',file:'Файл',
     upload:'Загрузить',name:'Имя',bytes:'Байт',details:'Подробности операции LittleFS',close:'Закрыть',
     ready:'Готов',working:'Выполняется',saved:'Записано',error:'Ошибка',missingKey:'Введите ключ обновления.',
     invalidList:'Ответ LittleFS неполный.',fileSaved:'Файл записан.',used:'занято',free:'свободно',kib:'КиБ'}
};
let folder='/',pending=false,capacity;
const preferred=sessionStorage.getItem(languageKey);
let language=preferred==='ru'||preferred==='en'?preferred:navigator.language.startsWith('ru')?'ru':'en';
key.value=sessionStorage.getItem(handoff)||'';sessionStorage.removeItem(handoff);
el('back').onclick=()=>{if(key.value)sessionStorage.setItem(handoff,key.value);};
el('language').onclick=()=>{
 language=language==='ru'?'en':'ru';
 sessionStorage.setItem(languageKey,language);
 localize();
};
el('details').onclick=()=>el('result').showModal();
key.oninput=()=>key.removeAttribute('aria-invalid');
function showUsage(){
 const label=labels[language],used=capacity?.[0],total=capacity?.[1];
 el('usage').textContent=(used===undefined?'—':used/1024)+' '+label.used+' · '+
  (total===undefined?'—':(total-used)/1024)+' '+label.free+' · '+(total===undefined?'—':total/1024)+' '+label.kib;
}
function localize(){
 document.documentElement.lang=language;
 el('language').textContent=language==='ru'?'English':'Русский';
 document.querySelectorAll('[data-label]').forEach(node=>{node.textContent=labels[language][node.dataset.label];});
 status.textContent=labels[language][status.dataset.state];
 el('details').setAttribute('aria-label',labels[language].details);
 showUsage();
}
function report(state,detail=''){
 status.dataset.state=state;status.textContent=labels[language][state];
 el('message').textContent=detail;el('details').disabled=!detail;
}
const fetchFile=(url,path,init={})=>fetch('/api/bootloader/files'+url,{...init,cache:'no-store',
 headers:{'X-Update-Key':key.value,'X-File-Path':encodeURIComponent(path),'Content-Type':'application/octet-stream'}})
 .then(async r=>{
  if(r.ok)return r;
  if(r.status===403)key.setAttribute('aria-invalid','true');
  throw new Error('HTTP '+r.status+' '+await r.text());
 });
async function run(work){
 if(pending)return;
 if(!key.value){key.setAttribute('aria-invalid','true');key.focus({preventScroll:true});report('error',labels[language].missingKey);return;}
 pending=true;
 report('working');
 try{await work();if(status.dataset.state==='working')report('ready');}catch(e){report('error',e.message);}
 finally{pending=false;}
}
function join(dir,name){return dir==='/'?'/'+name:dir+'/'+name;}
async function load(dest){
 const data=(await (await fetchFile('',dest)).text()).trimEnd().split('\n');
 const [used,total]=data.shift().split('\t').map(Number);
 if(!Number.isFinite(used)||!Number.isFinite(total))throw new Error(labels[language].invalidList);
 const rows=document.createDocumentFragment();
 for(const line of data){
  const [kind,bytes,encoded]=line.split('\t'),name=decodeURIComponent(encoded),path=join(dest,name);
  const row=document.createElement('tr'),button=document.createElement('button');
  button.type='button';button.className='file-name';
  button.textContent=kind==='d'?name+'/':name;row.insertCell().append(button);
  const size=row.insertCell();size.className='number';size.textContent=kind==='d'?'—':bytes;
  button.onclick=()=>run(async()=>{
   if(kind==='d'){await load(path);return;}
   const url=URL.createObjectURL(await (await fetchFile('/file',path)).blob()),a=document.createElement('a');
   a.href=url;a.download=name;a.click();setTimeout(()=>URL.revokeObjectURL(url),1000);
  });
  rows.append(row);
 }
 const scroll=el('files-scroll'),left=scroll.scrollLeft,top=scroll.scrollTop;
 el('entries').replaceChildren(rows);
 scroll.scrollLeft=left;
 scroll.scrollTop=dest===folder?top:0;
 folder=dest;el('dir').textContent=folder;
 capacity=[used,total];showUsage();
 el('up').disabled=folder==='/';
}
el('refresh').onclick=()=>run(()=>load(folder));
el('up').onclick=()=>run(()=>load(folder.slice(0,folder.lastIndexOf('/'))||'/'));
el('send').onclick=()=>run(async()=>{
 const input=el('file'),file=input.files[0];
 if(!file)return;
 await fetchFile('/file',join(folder,file.name),{method:'POST',body:file});
 input.value='';await load(folder);report('saved',labels[language].fileSaved);
});
key.onchange=()=>run(()=>load('/'));
localize();if(key.value)run(()=>load('/'));
</script></html>)HTML";

        SendResult pageUi(Response &response)
        {
            static constexpr StyledPage page(html);
            static_assert(!page.tail.empty());
            return serveStyledPage(response, page);
        }
    }

    Route littlefs_page("/bootloader/files", HttpMethod::Get, pageUi);
    Route littlefs_list("/api/bootloader/files", HttpMethod::Get, list);
    Route littlefs_download("/api/bootloader/files/file", HttpMethod::Get, download);
    Route littlefs_upload("/api/bootloader/files/file", HttpMethod::Post,
        +[](Response &response) { return response.text(200, "Saved"); }, {}, {}, {}, {},
        {BodyMode::Stream, littlefsUploadLimit(), 1024, nullptr,
            [](void *, HttpExchange &exchange) { return upload(exchange); }});
}
