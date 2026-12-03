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
R"NBPAGE(</nav>
</div></header>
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
)NBPAGE"
#ifdef NB_WEB_ESP_PARTITIONS
R"NBPAGE(<section aria-labelledby="partition-title">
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
)NBPAGE"
#endif
R"NBPAGE(</main>
<dialog id="access-dialog" aria-labelledby="access-title">
  <h2 id="access-title">Access key</h2>
  <form id="access-form" novalidate>
    <div class="form-row">
      <label for="access-current">Current key</label>
      <div class="form-cell input-cell">
        <input id="access-current" type="password" autocomplete="off" spellcheck="false" autocapitalize="none">
      </div>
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
    <div class="form-footer"><button type="button" id="access-close">Close</button></div>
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
async function send(operation) {
  if(busy() || !firmwareInput(operation)) return;
  report('working');
  try {
    const headers = updateHeaders();
    const file = operation === 'firmware' ? image.files[0] : undefined;
    if(file) {
      const {firmwareHash} = await import('/bootloader-sha256.mjs');
      headers['X-Firmware-SHA256'] = await firmwareHash(file);
      headers['Content-Type'] = 'application/octet-stream';
    }
    const response = await fetch('/api/bootloader/' + operation, {method:'POST', headers, body:file});
    report(response.status === 202 ? 'done' : 'error', await responseMessage(response));
    if(response.status === 403) rejectMainKey();
  } catch(error) { report('error', String(error)); }
}
)NBPAGE"
#ifdef NB_WEB_ESP_PARTITIONS
R"NBPAGE(async function readPartitions() {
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
)NBPAGE"
#endif
R"NBPAGE(for(const input of [key, image, accessCurrent, accessNew])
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
</html>
)NBPAGE";
