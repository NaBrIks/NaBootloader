#pragma once

inline constexpr char nb_esp_web_page[] = R"NBPAGE(<!doctype html>
<html lang="en">
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>NaBootloader</title>
<style>
:root{color-scheme:light dark;--gap:6px;--pad:8px;--ready:#177240;--wait:#8d5600;--error:#b0261c}
@media(prefers-color-scheme:dark){:root{--ready:#72d99a;--wait:#ffd082;--error:#ffa097}}
body{margin:var(--pad);font:14px/1.35 system-ui,sans-serif}
header,form,.controls{display:flex;flex-wrap:wrap;align-items:center;gap:var(--gap)}
header{margin-bottom:var(--gap)}
h1{margin:0;font-size:16px} label{display:flex;align-items:center;gap:var(--gap)}
input,button{font:inherit} input[type=file]{width:16rem;max-width:100%}
output{display:inline-block;min-width:9rem;font-variant-numeric:tabular-nums}
output[data-state=ready]{color:var(--ready)} output[data-state=working]{color:var(--wait)}
output[data-state=error]{color:var(--error)}
button.icon{background:none;border:0;padding:0 var(--gap);color:inherit;cursor:pointer}
button.icon:focus-visible{outline:2px solid currentColor} dialog{max-width:min(32rem,90vw)}
</style>
<header><h1>NaBootloader</h1><button type="button" id="language">Русский</button></header>
<form id="update">
  <label><span data-label="key">Update key</span><input id="key" type="password" required autocomplete="off"></label>
  <label><span data-label="image">Application .bin</span><input id="image" type="file" accept=".bin" required></label>
  <div class="controls">
    <button data-label="write">Write and launch</button>
    <button type="button" id="restart" data-label="restart">Launch installed</button>
    <output id="state" role="status" data-state="ready">Ready</output>
    <button type="button" class="icon" id="details" aria-label="Operation details">&#9432;</button>
  </div>
</form>
<dialog id="result" aria-labelledby="result-title">
  <strong id="result-title" data-label="details">Operation details</strong>
  <p id="message"></p>
  <form method="dialog"><button data-label="close">Close</button></form>
</dialog>
<script type="module">
import {firmwareHash} from '/bootloader-sha256.mjs';
const byId = id => document.getElementById(id);
const languages = {
  en: {key:'Update key', image:'Application .bin', write:'Write and launch', restart:'Launch installed',
       details:'Operation details', close:'Close', ready:'Ready', working:'Working', done:'Restarting', error:'Failed'},
  ru: {key:'Ключ обновления', image:'Приложение .bin', write:'Записать и запустить', restart:'Запустить установленное',
       details:'Подробности операции', close:'Закрыть', ready:'Готов', working:'Выполняется', done:'Перезапуск', error:'Ошибка'}
};
let language = navigator.language.startsWith('ru') ? 'ru' : 'en';
let currentState = 'ready';
function localize() {
  const labels = languages[language];
  document.documentElement.lang = language;
  document.querySelectorAll('[data-label]').forEach(node => { node.textContent = labels[node.dataset.label]; });
  byId('language').textContent = language === 'ru' ? 'English' : 'Русский';
  byId('state').textContent = labels[currentState];
  byId('details').setAttribute('aria-label', labels.details);
  byId('details').title = labels.details;
}
function report(state, detail = '') {
  currentState = state;
  byId('state').dataset.state = state;
  byId('state').textContent = languages[language][state];
  byId('message').textContent = detail;
  byId('restart').disabled = state === 'working';
  byId('update').querySelector('button:not([type])').disabled = state === 'working';
}
async function send(operation, file) {
  if (currentState === 'working' || !byId('key').reportValidity()) return;
  report('working');
  try {
    const headers = {'X-Update-Key': byId('key').value};
    if (file) {
      headers['X-Firmware-SHA256'] = await firmwareHash(file);
      headers['Content-Type'] = 'application/octet-stream';
    }
    const response = await fetch('/api/bootloader/' + operation, {method:'POST', headers, body:file});
    const detail = await response.text();
    report(response.status === 202 ? 'done' : 'error', `${response.status} ${detail}`);
  } catch (error) {
    report('error', String(error));
  }
}
byId('language').onclick = () => { language = language === 'ru' ? 'en' : 'ru'; localize(); };
byId('details').onclick = () => byId('result').showModal();
byId('restart').onclick = () => send('restart');
byId('update').onsubmit = event => { event.preventDefault(); send('firmware', byId('image').files[0]); };
localize();
</script>
</html>
)NBPAGE";
