#pragma once

inline constexpr char nb_esp_web_page[] = R"NBPAGE(<!doctype html>
<html lang="en">
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>NaBootloader</title>
<link rel="icon" href="data:,"><style></style>
<header class="shell-header"><div class="shell-inner">
  <h1>NaBootloader</h1><nav class="shell-nav" id="modules">)NBPAGE"
#define NB_WEB_ROUTE(name)
#define NB_WEB_LINK(path, label) "<a href=\"" path "\">" label "</a>"
#define NB_WEB_BUSY(name)
#include "web_modules.inc"
#undef NB_WEB_ROUTE
#undef NB_WEB_LINK
#undef NB_WEB_BUSY
R"NBPAGE(</nav><button class="language" type="button" id="language">Русский</button>
</div></header>
<main class="shell-main">
<form id="update" novalidate>
  <div class="control-row">
    <label class="field"><span data-label="key">Update key</span><input id="key" type="password" required autocomplete="off" spellcheck="false" autocapitalize="none"></label>
    <label class="field"><span data-label="image">Application .bin</span><input id="image" type="file" accept=".bin" required></label>
  </div>
  <div class="actions">
    <button class="primary" id="write" data-label="write">Write and launch</button>
    <button type="button" id="restart" data-label="restart">Launch installed</button>
    <span class="operation-status">
      <output class="operation-state" id="state" role="status" data-state="ready">Ready</output>
      <button type="button" class="icon" id="details" aria-label="Operation details">&#9432;</button>
    </span>
  </div>
</form>
)NBPAGE"
#ifdef NB_WEB_ESP_PARTITIONS
R"NBPAGE(<section aria-labelledby="partition-title">
  <div class="section-head">
    <h2 id="partition-title" data-label="partitions">Flash partitions</h2>
    <button type="button" id="partition-refresh" data-label="refresh">Refresh</button>
  </div>
  <div class="table-scroll" role="region" aria-labelledby="partition-title" tabindex="0">
    <table class="partition-table" aria-labelledby="partition-title">
      <thead><tr>
        <th scope="col" data-label="partition">Partition</th>
        <th scope="col" class="number" data-label="offset">Offset</th>
        <th scope="col" class="number" data-label="kib">KiB</th>
        <th scope="col" data-label="writable">Raw write</th>
      </tr></thead>
      <tbody id="partition-rows"></tbody>
    </table>
  </div>
</section>
)NBPAGE"
#endif
R"NBPAGE(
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
       writable:'Raw write', yes:'Yes', read:'Read', invalidMap:'Invalid partition data.', files:'Files'},
  ru: {key:'Ключ обновления', image:'Приложение .bin', write:'Записать и запустить', restart:'Запустить установленное',
       details:'Подробности операции', close:'Закрыть', ready:'Готов', working:'Выполняется', done:'Перезапуск', error:'Ошибка',
       missingKey:'Введите ключ обновления.', missingImage:'Выберите образ приложения .bin.',
       partitions:'Разделы Flash', refresh:'Обновить', partition:'Раздел', offset:'Смещение', kib:'КиБ',
       writable:'Сырая запись', yes:'Да', read:'Считано', invalidMap:'Некорректные данные разделов.', files:'Файлы'}
};
const languagePreference = 'nabootloader.language';
const savedLanguage = sessionStorage.getItem(languagePreference);
let language = savedLanguage === 'en' || savedLanguage === 'ru' ? savedLanguage :
  (navigator.language.startsWith('ru') ? 'ru' : 'en');
let currentState = 'ready';
const key = byId('key');
const image = byId('image');
const refresh = byId('partition-refresh');
const handoff = 'nabootloader.update-key';
key.value = sessionStorage.getItem(handoff) || '';
sessionStorage.removeItem(handoff);

function localizePartitionValues() {
  const sizeFormat = new Intl.NumberFormat(language, {maximumFractionDigits:3});
  document.querySelectorAll('#partition-rows [data-bytes]').forEach(cell => {
    cell.textContent = sizeFormat.format(Number(cell.dataset.bytes) / 1024);
  });
  document.querySelectorAll('#partition-rows [data-writable]').forEach(cell => {
    cell.textContent = cell.dataset.writable === 'true' ? languages[language].yes : '—';
  });
}
function localize() {
  const labels = languages[language];
  document.documentElement.lang = language;
  document.querySelectorAll('[data-label]').forEach(node => { node.textContent = labels[node.dataset.label]; });
  const files = byId('modules').querySelector('a[href="/bootloader/files"]');
  if (files) files.textContent = labels.files;
  byId('language').textContent = language === 'ru' ? 'English' : 'Русский';
  byId('state').textContent = labels[currentState];
  byId('details').setAttribute('aria-label', labels.details);
  localizePartitionValues();
}
function busy() { return currentState === 'working' || currentState === 'done'; }
function report(state, detail = '') {
  currentState = state;
  byId('state').dataset.state = state;
  byId('state').textContent = languages[language][state];
  byId('message').textContent = detail;
  byId('restart').disabled = busy();
  byId('write').disabled = busy();
  if (refresh) refresh.disabled = busy();
}
function requireInput(field, message) {
  if (field.value) return true;
  field.setAttribute('aria-invalid', 'true');
  field.focus({preventScroll:true});
  report('error', languages[language][message]);
  return false;
}
async function send(operation) {
  if (busy() || !requireInput(key, 'missingKey')) return;
  if (operation === 'firmware' && !requireInput(image, 'missingImage')) return;
  report('working');
  try {
    const headers = {'X-Update-Key': key.value};
    const file = operation === 'firmware' ? image.files[0] : undefined;
    if (file) {
      const {firmwareHash} = await import('/bootloader-sha256.mjs');
      headers['X-Firmware-SHA256'] = await firmwareHash(file);
      headers['Content-Type'] = 'application/octet-stream';
    }
    const response = await fetch('/api/bootloader/' + operation, {method:'POST', headers, body:file});
    const detail = await response.text();
    if (response.status === 403) key.setAttribute('aria-invalid', 'true');
    report(response.status === 202 ? 'done' : 'error', `${response.status} ${detail}`);
  } catch (error) {
    report('error', String(error));
  }
}
key.oninput = () => key.removeAttribute('aria-invalid');
image.onchange = () => image.removeAttribute('aria-invalid');
byId('modules').onclick = event => {
  if (!event.target.closest('a')) return;
  if (busy()) event.preventDefault();
  else if (key.value) sessionStorage.setItem(handoff, key.value);
};
byId('language').onclick = () => {
  language = language === 'ru' ? 'en' : 'ru';
  sessionStorage.setItem(languagePreference, language);
  localize();
};
byId('details').onclick = () => byId('result').showModal();
byId('restart').onclick = () => send('restart');
byId('update').onsubmit = event => { event.preventDefault(); send('firmware'); };
localize();
)NBPAGE"
#ifdef NB_WEB_ESP_PARTITIONS
R"NBPAGE(
function renderPartitions(partitions) {
  if (!Array.isArray(partitions)) throw new Error(languages[language].invalidMap);
  const fragment = document.createDocumentFragment();
  for (const part of partitions) {
    if (!part || typeof part.name !== 'string' || !Number.isSafeInteger(part.offset) || part.offset < 0 ||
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
  localizePartitionValues();
}
async function readPartitions() {
  if (busy() || !requireInput(key, 'missingKey')) return;
  report('working');
  try {
    const response = await fetch('/api/bootloader/partitions', {
      headers:{'X-Update-Key':key.value}, cache:'no-store'
    });
    if (!response.ok) {
      if (response.status === 403) key.setAttribute('aria-invalid', 'true');
      report('error', `${response.status} ${await response.text()}`);
      return;
    }
    renderPartitions(await response.json());
    report('read');
  } catch (error) {
    report('error', String(error));
  }
}
refresh.onclick = readPartitions;
if (key.value) readPartitions();
)NBPAGE"
#endif
R"NBPAGE(
</script>
</html>
)NBPAGE";
