'use strict';

const links = [...document.querySelectorAll('.navigation a')];
const pages = [...document.querySelectorAll('main > section')];
const navigationError = document.getElementById('navigation-error');
const connection = document.getElementById('connection');
const requestError = document.getElementById('request-error');
const meter = document.getElementById('brightness-meter');
const values = [...document.querySelectorAll('[data-value]')];

const intervals = { display: 2000, sensors: 5000, diagnostics: 10000, config: 2000 };
const pageRoutes = { dashboard: ['display', 'sensors'], display: ['display'], sensors: ['sensors'], 'clock-weather': ['sensors'], system: ['diagnostics'] };
const viewNames = new Map([
  ['time', 'Time'], ['date', 'Date'], ['indoor', 'Indoor temperature'],
  ['outdoor', 'Outdoor temperature'], ['scrolling', 'Scrolling text']
]);
const statusText = {
  connecting: 'Connecting',
  connected: 'Connected',
  offline: 'Device unavailable · reconnecting',
  retrying: 'Service temporarily unavailable · retrying',
  throttled: 'Request rate limited · waiting',
  auth: 'Authentication required · refresh to try again'
};
const snapshots = {};
const due = {};
const errors = {};
const urgent = new Set(['system', 'config']);
let pageId = 'dashboard';
let mode = 'connecting';
let activeRequest = null;
let timer = null;
let retryAt = 0;
let failures = 0;
let confirmingBoot = false;
let mutation = null;

class RestFailure extends Error {
  constructor(kind, message, response, body) {
    super(message);
    this.kind = kind;
    this.status = response?.status;
    this.headers = response?.headers;
    this.detail = body?.error;
  }
}

async function readRest(route, edit) {
  const controller = new AbortController();
  const deadline = setTimeout(() => controller.abort(), 10000);
  let response;
  try {
    response = await fetch('/api/v1/' + route, {
      credentials: 'same-origin', mode: 'same-origin', cache: 'no-store',
      signal: controller.signal,
      ...(edit && {
        method: 'PATCH', headers: { 'If-Match': edit.tag, 'Content-Type': 'application/merge-patch+json' },
        body: edit.body
      })
    });
    let body;
    if (/^application\/json(?:;|$)/i.test(response.headers.get('Content-Type') || '')) {
      try {
        body = await response.json();
      } catch {
        if (controller.signal.aborted) throw new RestFailure('network', 'Request timed out');
      }
    }
    if (!response.ok)
      throw new RestFailure('http', 'HTTP ' + response.status, response, body);
    if (!body || typeof body !== 'object' || Array.isArray(body))
      throw new RestFailure('response', 'Invalid JSON response', response);
    return { body, headers: response.headers };
  } catch (error) {
    if (error instanceof RestFailure) throw error;
    throw new RestFailure('network', controller.signal.aborted ? 'Request timed out' : 'Connection failed');
  } finally {
    clearTimeout(deadline);
  }
}

const isNumber = value => typeof value === 'number' && Number.isFinite(value);
const isCount = value => Number.isInteger(value) && value >= 0;
const nullableCount = value => value === null || isCount(value);
const sampleStates = ['valid', 'disabled', 'unavailable', 'invalid', 'stale'];
const validSample = (sample, valueIsValid) => sample && sampleStates.includes(sample.status) &&
  nullableCount(sample.ageMs) && valueIsValid(sample, sample.status === 'valid');
const numericSample = (sample, key) => validSample(sample,
  (reading, valid) => valid ? isNumber(reading[key]) : reading[key] === null);

function decode(route, response) {
  const { body, headers } = response;
  switch (route) {
    case 'system':
      if (typeof body.deviceName === 'string' && typeof body.wifi?.connected === 'boolean' &&
          (typeof body.wifi.ipv4 === 'string' || body.wifi.ipv4 === null)) return body;
      break;
    case 'config': {
      const tag = /^"([0-9a-f]{32})-(\d+)"$/.exec(headers.get('ETag') || '');
      const persistence = headers.get('X-Config-Persistence');
      const restart = headers.get('X-Config-Restart-Required');
      const unit = body.display?.temperatureUnit;
      const ssid = body.services?.wifi?.ssid;
      if (body.schemaVersion === 16 && tag && ['saved', 'pending', 'failed'].includes(persistence) &&
          ['true', 'false'].includes(restart) && ['celsius', 'fahrenheit'].includes(unit) &&
          typeof ssid === 'string' && Array.isArray(body.display.brightness?.curve) &&
          Array.isArray(body.display.sequence) && body.display.views && body.display.overlays &&
          body.sensors && body.device?.location && Array.isArray(body.services.dateTime?.ntpServers) &&
          body.services.weather)
        return { body, tag: tag[0], boot: tag[1], unit, ssid, persistence, restart: restart === 'true' };
      break;
    }
    case 'display':
      if ((typeof body.viewId === 'string' || body.viewId === null) &&
          ['sequence', 'manual', 'modal'].includes(body.mode) &&
          ['manual', 'automatic'].includes(body.brightnessMode) &&
          isCount(body.outputBrightness) && body.outputBrightness <= 255) return body;
      break;
    case 'sensors':
      if (numericSample(body.indoorTemperature, 'celsius') && numericSample(body.weather, 'celsius') &&
          numericSample(body.ambientLight, 'lux') && validSample(body.presence, (reading, valid) =>
            ['moving', 'stationary'].every(key => valid ? typeof reading[key] === 'boolean' : reading[key] === null)))
        return body;
      break;
    case 'diagnostics':
      if (['freeHeapBytes', 'minimumFreeHeapBytes', 'largestFreeBlockBytes'].every(key => isCount(body[key])) &&
          ['usedBytes', 'totalBytes'].every(key => nullableCount(body.littleFs?.[key])) &&
          ['http', 'display', 'weather'].every(key => nullableCount(body.taskStackHeadroomBytes?.[key]))) return body;
      break;
  }
  throw new RestFailure('response', 'Unexpected response fields');
}

function label(value) {
  return value[0].toUpperCase() + value.slice(1);
}

function reading(sample, format) {
  if (!sample) return '—';
  return sample.status === 'valid' ? format(sample) : label(sample.status);
}

const number = new Intl.NumberFormat(undefined, { maximumFractionDigits: 2 });
const bytes = count => isCount(count) ? number.format(count) + ' B' : '—';

function render() {
  const system = snapshots.system?.data;
  const config = snapshots.config?.data;
  const display = snapshots.display?.data;
  const sensors = snapshots.sensors?.data;
  const diagnostics = snapshots.diagnostics?.data;
  const fahrenheit = config?.unit === 'fahrenheit';
  const temperature = ({ celsius }) =>
    number.format(fahrenheit ? celsius * 9 / 5 + 32 : celsius) + (fahrenheit ? ' °F' : ' °C');
  const sampled = (route) => {
    const snapshot = snapshots[route];
    if (!snapshot) return '';
    const stale = mode !== 'connected' || confirmingBoot || errors[route] ||
      ((route === 'config' ? config.persistence === 'pending' : intervals[route]) &&
        Date.now() - snapshot.at > intervals[route] * 2);
    const time = new Date(snapshot.at).toLocaleTimeString();
    if (stale) return 'Last known · ' + time;
    return (route === 'config' && config.persistence !== 'pending' ? 'Config snapshot · ' : 'Last checked · ') + time;
  };
  const text = {
    'device-name': system?.deviceName || 'Matrix Clock',
    view: display ? (display.viewId === null ? 'No normal view' : viewNames.get(display.viewId) || display.viewId) : '—',
    mode: display ? label(display.mode) : '—',
    'brightness-mode': display ? label(display.brightnessMode) : '—',
    brightness: display ? Math.round(display.outputBrightness * 100 / 255) + '%' : '—',
    indoor: reading(sensors?.indoorTemperature, temperature),
    outdoor: reading(sensors?.weather, temperature),
    light: reading(sensors?.ambientLight, value => number.format(value.lux) + ' lx'),
    presence: reading(sensors?.presence, value =>
      value.moving && value.stationary ? 'Moving and stationary' :
        value.moving ? 'Moving' : value.stationary ? 'Stationary' : 'No presence'),
    wifi: system ? (system.wifi.connected ? 'Connected' : 'Disconnected') : '—',
    ssid: config?.ssid || '—',
    ip: system?.wifi.ipv4 || '—',
    persistence: config ? label(config.persistence) : '—',
    restart: config ? (config.restart ? 'Yes' : 'No') : '—',
    free: bytes(diagnostics?.freeHeapBytes),
    minimum: bytes(diagnostics?.minimumFreeHeapBytes),
    largest: bytes(diagnostics?.largestFreeBlockBytes),
    filesystem: isCount(diagnostics?.littleFs.usedBytes) && isCount(diagnostics?.littleFs.totalBytes) ?
      bytes(diagnostics.littleFs.usedBytes) + ' / ' + bytes(diagnostics.littleFs.totalBytes) : '—',
    'http-stack': bytes(diagnostics?.taskStackHeadroomBytes.http),
    'display-stack': bytes(diagnostics?.taskStackHeadroomBytes.display),
    'weather-stack': bytes(diagnostics?.taskStackHeadroomBytes.weather)
  };
  for (const route of ['system', 'config', 'display', 'sensors', 'diagnostics'])
    text[route + '-time'] = sampled(route);
  for (const node of values) {
    const next = text[node.dataset.value];
    if (node.textContent !== next) node.textContent = next;
  }
  meter.hidden = !display;
  if (display) meter.value = display.outputBrightness;
  if (connection.textContent !== statusText[mode]) connection.textContent = statusText[mode];
  const details = ['system', 'config', ...scopedRoutes()].filter(route => errors[route])
    .map(route => label(route) + ': ' + errors[route]).join(' · ');
  requestError.hidden = !details;
  if (requestError.textContent !== details) requestError.textContent = details;
  renderEditors(config);
}

function scopedRoutes() {
  return pageRoutes[pageId] || [];
}

function pollRoutes() {
  return editors[pageId] || ['pending', 'failed'].includes(snapshots.config?.data.persistence)
    ? ['config', ...scopedRoutes()] : scopedRoutes();
}

function nextUrgent() {
  return ['system', 'config', ...scopedRoutes()].find(route => urgent.has(route));
}

function schedule() {
  clearTimeout(timer);
  if (document.hidden || activeRequest || mode === 'auth') return;
  const priority = mutation || nextUrgent();
  const next = priority ? Date.now() : Math.min(...pollRoutes().map(route => due[route] ?? 0));
  if (Number.isFinite(next))
    timer = setTimeout(runNext, Math.min(2147483647, Math.max(0, Math.max(next, retryAt) - Date.now())));
}

function handleFailure(route, error, wasUrgent) {
  const message = typeof error.detail?.message === 'string'
    ? error.message + ' · ' + error.detail.message : error.message;
  errors[route] = message;
  if (error.status === 401) {
    mode = 'auth';
  } else if (error.status === 429) {
    const after = error.headers.get('Retry-After')?.trim();
    const delay = /^\d+$/.test(after || '') ? Number(after) * 1000 : Date.parse(after) - Date.now();
    retryAt = Date.now() + (Number.isFinite(delay) ? Math.max(1000, delay) : 2000);
    if (wasUrgent) urgent.add(route);
    mode = 'throttled';
  } else if (error.kind === 'network' || [502, 503, 504].includes(error.status)) {
    mode = error.kind === 'network' ? 'offline' : 'retrying';
    confirmingBoot = true;
    retryAt = Date.now() + Math.min(15000, 1000 * 2 ** Math.min(failures++, 4));
    urgent.add('system');
    urgent.add('config');
  } else {
    mode = 'connected';
  }
}

async function runNext() {
  if (document.hidden || activeRequest || mode === 'auth') return;
  if (Date.now() < retryAt) { schedule(); return; }
  const edit = mutation;
  const route = (edit && 'config') || nextUrgent() ||
    pollRoutes().filter(name => (due[name] ?? 0) <= Date.now())
      .sort((a, b) => (due[a] ?? 0) - (due[b] ?? 0))[0];
  if (!route) { schedule(); return; }
  const wasUrgent = urgent.delete(route);
  const reloads = !edit && route === 'config' ? Object.values(editors).filter(editor => editor.reload) : [];
  activeRequest = route;
  const relevant = () => route === 'system' || route === 'config' || scopedRoutes().includes(route);
  try {
    const response = await readRest(route, edit);
    if (!relevant()) return;
    const data = decode(route, response);
    if (route === 'config' && snapshots.config && snapshots.config.data.boot !== data.boot) {
      for (const name of ['system', 'display', 'sensors', 'diagnostics']) {
        delete snapshots[name];
        delete errors[name];
        delete due[name];
      }
      urgent.add('system');
    }
    snapshots[route] = { data, at: Date.now() };
    if (route === 'config') observeConfig(data, edit, reloads);
    if (route === 'config') confirmingBoot = false;
    delete errors[route];
    mode = 'connected';
    if (!urgent.has('system') && !urgent.has('config')) failures = 0;
  } catch (error) {
    if (edit) mutationFailed(edit, error);
    if ((!edit && relevant()) || error.status === 401 || error.status === 429 ||
        (edit && (error.kind === 'network' || error.status >= 500)))
      handleFailure(route, error, !edit && wasUrgent);
  } finally {
    if (intervals[route]) due[route] = Date.now() + intervals[route];
    activeRequest = null;
    if (edit) mutation = null;
    render();
    schedule();
  }
}

function refresh() {
  if (mode === 'auth') {
    mode = 'connecting';
    for (const route of Object.keys(errors)) delete errors[route];
  }
  for (const route of ['system', 'config', ...scopedRoutes()])
    if (route !== activeRequest) urgent.add(route);
  render();
  schedule();
}

function showPage(focusHeading) {
  const hash = location.hash;
  if (hash === '#main') {
    document.getElementById('main').focus();
    return;
  }

  const requested = hash.slice(1) || 'dashboard';
  const page = pages.find(section => section.id === requested);
  const active = page || pages[0];
  pageId = active.id;
  if (editors[pageId] && activeRequest !== 'config') urgent.add('config');
  for (const route of urgent)
    if (route !== 'system' && route !== 'config' && !scopedRoutes().includes(route)) urgent.delete(route);
  navigationError.hidden = Boolean(page);
  for (const section of pages) section.hidden = section !== active;
  for (const link of links) {
    if (link.hash === '#' + active.id) link.setAttribute('aria-current', 'page');
    else link.removeAttribute('aria-current');
  }

  const heading = active.querySelector('h1');
  document.title = heading.textContent + ' | Matrix Clock';
  if (focusHeading) heading.focus();
  render();
  schedule();
}

document.getElementById('refresh').addEventListener('click', refresh);
document.addEventListener('visibilitychange', () => {
  if (!document.hidden)
    for (const route of pollRoutes()) due[route] = 0;
  schedule();
});
window.addEventListener('hashchange', () => showPage(true));

const editors = {};
const uint32 = 4294967295;
const palette = new Map(Object.entries({
  black: '00000000', silver: 'C0C0C000', gray: '80808000', white: '000000FF',
  maroon: '80000000', red: 'FF000000', purple: '80008000', magenta: 'FF00FF00',
  green: '00800000', lime: '00FF0000', olive: '80800000', yellow: 'FFFF0000',
  navy: '00008000', blue: '0000FF00', teal: '00808000', cyan: '00FFFF00',
  orange: 'FFA50000', amber: 'FFBF0000', rgbwhite: 'FFFFFF00', aqua: '00FFFF00',
  fuchsia: 'FF00FF00'
}));
const same = (a, b) => JSON.stringify(a) === JSON.stringify(b);
const at = (value, path) => path.split('.').reduce((object, key) => object?.[key], value);
const colorHex = value => /^#[0-9a-f]{8}$/i.test(value) ? value.slice(1) : palette.get(value?.toLowerCase?.());

function element(tag, text, attributes) {
  const node = document.createElement(tag);
  if (text) node.textContent = text;
  for (const [key, value] of Object.entries(attributes || {})) node.setAttribute(key, value);
  return node;
}

function button(text, action, name) {
  const node = element('button', text, { type: 'button' });
  if (name) node.setAttribute('aria-label', name);
  node.addEventListener('click', action);
  return node;
}

function group(parent, title, expandable = false) {
  const box = element(expandable ? 'details' : 'section', '', { class: 'panel edit-group' });
  box.append(element(expandable ? 'summary' : 'h2', title));
  parent.append(box);
  return box;
}

function control(parent, title, value, options) {
  const label = element('label', title);
  const select = Array.isArray(options);
  const input = element(select ? 'select' : 'input', '', select ? {} : options);
  if (select) {
    for (const item of options) {
      const [id, name] = Array.isArray(item) ? item : [item, item];
      input.append(element('option', name, { value: id }));
    }
  }
  if (input.type === 'checkbox') input.checked = value;
  else input.value = value ?? '';
  label.append(input);
  parent.append(label);
  return input;
}

function inputValue(input) {
  if (input.type === 'number') return input.validity.valid ? input.valueAsNumber : NaN;
  return input.type === 'checkbox' ? input.checked : input.value;
}

function colorControl(parent, title, value) {
  const box = element('fieldset', '', { class: 'rgbw' });
  parent.append(box);
  box.append(element('legend', title));
  const text = control(box, 'Name or #RRGGBBWW', value, { list: 'color-names' });
  const rgb = control(box, 'RGB', '#000000', { type: 'color' });
  const white = control(box, 'White channel', 0, range(0, 255));
  function sync() {
    const hex = colorHex(text.value);
    text.setCustomValidity(hex ? '' : 'Use a palette name or #RRGGBBWW.');
    if (hex) {
      rgb.value = '#' + hex.slice(0, 6);
      white.value = parseInt(hex.slice(6), 16);
    }
  }
  function combine() {
    if (white.validity.valid)
      text.value = (rgb.value + Number(white.value).toString(16).padStart(2, '0')).toUpperCase();
    text.setCustomValidity('');
  }
  text.addEventListener('input', sync);
  rgb.addEventListener('input', combine);
  white.addEventListener('input', combine);
  sync();
  return () => white.validity.valid ? text.value : NaN;
}

const range = (min = 0, max = uint32, step = 1) => ({ type: 'number', min, max, step, required: '' });
const toggle = { type: 'checkbox' };
const line = maxlength => ({ maxlength });
const modes = ['auto', 'manual', 'off'];

function fields(editor, parent, prefix, definitions) {
  const grid = element('div', '', { class: 'edit-grid' });
  parent.append(grid);
  for (const [key, title, options] of definitions) {
    const path = prefix + '.' + key;
    const value = at(editor.base.body, path);
    if (options === 'color') {
      editor.readers.set(path, colorControl(grid, title, value));
    } else {
      const input = control(grid, title, value, options);
      editor.readers.set(path, () => inputValue(input));
    }
  }
}

function appearance(editor, parent, prefix) {
  const box = group(parent, 'Appearance and scrolling (restart required)', true);
  fields(editor, box, prefix + '.appearance', [
    ['foregroundColor', 'Foreground color', 'color'], ['backgroundColor', 'Background color', 'color'],
    ['foregroundBrightness', 'Foreground brightness (0–255)', range(0, 255)],
    ['backgroundBrightness', 'Background brightness (0–255)', range(0, 255)],
    ['alignment', 'Alignment', ['left', 'center', 'right']], ['overflow', 'Overflow', ['clip', 'scroll']],
    ['scrollMode', 'Scroll mode', ['once', 'loop', 'bounce']], ['scrollSpeed', 'Speed (px/s)', range(1, 65535)],
    ['scrollStartDelayMs', 'Start delay (ms)', range()], ['scrollEndDelayMs', 'End delay (ms)', range()],
    ['scrollGapPixels', 'Gap (px)', range(0, 65535)]
  ]);
}

function validCurve(rows) {
  return rows.length >= 2 && rows.length <= 16 && rows.every(({ lux, brightnessPercent }, i) =>
    Math.fround(lux) >= 0 && Number.isFinite(Math.fround(lux)) && Number.isInteger(brightnessPercent) &&
    brightnessPercent >= 0 && brightnessPercent <= 100 &&
    (!i || (Math.fround(lux) > Math.fround(rows[i - 1].lux) &&
      brightnessPercent >= rows[i - 1].brightnessPercent)));
}

function plotCurve(canvas, rows) {
  const ctx = canvas.getContext('2d');
  if (!ctx) return;
  ctx.clearRect(0, 0, 440, 145);
  if (!validCurve(rows)) return;
  const end = rows.at(-1).lux * 1.25;
  const logEnd = Math.log1p(end);
  const x = lux => 42 + 372 * Math.log1p(lux) / logEnd;
  const y = percent => 112 - percent;
  ctx.strokeStyle = ctx.fillStyle = getComputedStyle(canvas).color;
  ctx.font = '12px system-ui';
  ctx.beginPath();
  ctx.moveTo(42, 12);
  ctx.lineTo(42, 112);
  ctx.lineTo(414, 112);
  ctx.stroke();
  for (const percent of [0, 50, 100]) ctx.fillText(percent + '%', 2, y(percent) + 4);
  ctx.fillText('0', 42, 128);
  ctx.textAlign = 'right';
  ctx.fillText(end >= 1e6 || end < .01 ? end.toExponential(2) : number.format(end), 414, 128);
  ctx.textAlign = 'center';
  ctx.fillText('Illumination (lx, log(1 + lux))', 228, 143);
  ctx.textAlign = 'left';
  ctx.beginPath();
  ctx.moveTo(42, y(rows[0].brightnessPercent));
  for (const row of rows) ctx.lineTo(x(row.lux), y(row.brightnessPercent));
  ctx.lineTo(414, y(rows.at(-1).brightnessPercent));
  ctx.stroke();
}

function arrayEditor(editor, parent, curve) {
  const path = curve ? 'display.brightness.curve' : 'display.sequence';
  const box = group(parent, curve ? 'Automatic brightness curve' : 'Display sequence (restart required)');
  const table = element(curve ? 'table' : 'ol', '', { class: 'edit-array' });
  const body = curve ? element('tbody') : table;
  const info = element('p', '', { role: 'status' });
  const canvas = curve && element('canvas', '', {
    width: 440, height: 145, role: 'img', 'aria-label': 'Automatic brightness curve, logarithmic lux axis'
  });
  let rows = structuredClone(at(editor.base.body, path));
  if (curve) {
    const header = element('tr');
    for (const title of ['Illumination (lx)', 'Brightness (%)', 'Actions'])
      header.append(element('th', title, { scope: 'col' }));
    const head = element('thead');
    head.append(header);
    table.append(head, body);
  }
  const limit = curve ? 16 : 32;
  const minimum = curve ? 2 : 1;
  const add = button(curve ? 'Add point' : 'Add entry', () => {
    const last = rows.at(-1);
    rows.push(curve ? { lux: Math.min(3.4028235e38, last.lux * 2 + 1), brightnessPercent: last.brightnessPercent }
      : { id: 'time', durationMs: 3000 });
    draw(rows.length - 1);
    renderEditors(snapshots.config?.data);
  });
  box.append(table, add, info);
  if (canvas) box.append(canvas);
  editor.readers.set(path, () => rows);
  const update = () => {
    if (curve) {
      info.textContent = validCurve(rows) ? '' : 'Lux must increase and brightness must stay level or increase.';
      plotCurve(canvas, rows);
    } else {
      const total = rows.reduce((sum, row) => sum + row.durationMs, 0);
      info.textContent = Number.isFinite(total) ?
        'Configured total ' + number.format(total) + ' ms. Runtime timing depends on view mode and duration policy.' : '';
    }
  };
  function draw(focusIndex) {
    body.replaceChildren();
    add.disabled = rows.length >= limit;
    rows.forEach((row, index) => {
      const item = element(curve ? 'tr' : 'li');
      const cells = curve ? ['td', 'td', 'td'].map(tag => element(tag)) : [item, item, item];
      const n = index + 1;
      const first = curve ? control(cells[0], '', row.lux, range(0, 3.4028235e38, 'any'))
        : control(cells[0], 'View', row.id, [...viewNames]);
      const second = control(cells[1], curve ? '' : 'Duration (ms)', curve ? row.brightnessPercent : row.durationMs,
        curve ? range(0, 100) : range());
      if (curve) {
        first.setAttribute('aria-label', 'Point ' + n + ' lux');
        second.setAttribute('aria-label', 'Point ' + n + ' brightness percent');
        item.append(...cells);
      }
      first.addEventListener('input', () => { row[curve ? 'lux' : 'id'] = inputValue(first); update(); });
      second.addEventListener('input', () => { row[curve ? 'brightnessPercent' : 'durationMs'] = inputValue(second); update(); });
      const remove = button('Remove', () => {
        rows.splice(index, 1);
        draw(Math.min(index, rows.length - 1));
        renderEditors(snapshots.config?.data);
      }, 'Remove ' + (curve ? 'point ' : 'entry ') + n);
      remove.disabled = rows.length <= minimum;
      if (!curve) for (const [name, offset] of [['Up', -1], ['Down', 1]]) {
        const next = index + offset;
        const move = button(name, () => {
          [rows[index], rows[next]] = [rows[next], rows[index]];
          draw(next);
          renderEditors(snapshots.config?.data);
        }, 'Move entry ' + n + ' ' + name.toLowerCase());
        move.disabled = next < 0 || next >= rows.length;
        cells[2].append(move);
      }
      cells[2].append(remove);
      body.append(item);
      if (index === focusIndex) first.focus();
    });
    update();
  }
  draw();
}

function displayFields(editor, parent) {
  fields(editor, group(parent, 'General'), 'display', [
    ['temperatureUnit', 'Temperature unit', ['celsius', 'fahrenheit']],
    ['manualViewTimeoutMs', 'Manual view timeout (ms)', range(1)]
  ]);
  const brightness = group(parent, 'Global brightness');
  fields(editor, brightness, 'display.brightness', [
    ['mode', 'Brightness mode', ['automatic', 'manual']],
    ['manualPercent', 'Manual brightness (%)', range(5, 100)]
  ]);
  const correction = at(editor.base.body, 'display.brightness.automaticCorrectionPercent');
  brightness.append(element('p', 'Automatic correction: ' + correction + '% (read-only)'));
  arrayEditor(editor, parent, true);
  arrayEditor(editor, parent, false);
  const views = group(parent, 'Views');
  const specifics = {
    time: [['use24HourFormat', '24-hour format', toggle], ['blinkColon', 'Blink colon', toggle]],
    date: [['format', 'Date format', [['dayMonth', 'Day / Month'], ['monthDay', 'Month / Day']]]],
    indoor: [['showIcon', 'Show icon', toggle]],
    outdoor: [['showIcon', 'Show icon', toggle]],
    scrolling: [['text', 'Scrolling text (restart required)', line(255)]]
  };
  for (const [id, name] of viewNames) {
    const prefix = 'display.views.' + id;
    const view = group(views, name, true);
    fields(editor, view, prefix, [['mode', 'View mode', modes], ...specifics[id]]);
    const duration = group(view, 'Duration policy (restart required)', true);
    fields(editor, duration, prefix, [
      ['durationPolicy', 'Policy', ['timed', 'content', 'extended']],
      ['minimumDurationMs', 'Minimum duration (ms)', range()],
      ['maximumDurationMs', 'Maximum duration (ms)', range(1)]
    ]);
    appearance(editor, view, prefix);
  }
  const overlays = group(parent, 'Overlays (restart required)');
  for (const id of ['brightness', 'settings']) {
    const box = group(overlays, label(id) + ' overlay', true);
    const prefix = 'display.overlays.' + id;
    fields(editor, box, prefix, id === 'brightness'
      ? [['durationMs', 'Duration (ms)', range(1)]]
      : [['inactivityTimeoutMs', 'Inactivity timeout (ms)', range(1)],
        ['editingForegroundColor', 'Editing foreground color', 'color']]);
    appearance(editor, box, prefix);
  }
}

function sensorFields(editor, parent) {
  for (const [id, title] of [['ambientLight', 'Ambient light'], ['presence', 'Presence'],
    ['temperature', 'Indoor temperature']]) {
    const definitions = [['enabled', 'Enabled', toggle]];
    if (id === 'presence') definitions.push(
      ['inactivityTimeoutMs', 'Inactivity timeout (ms)', range(30000, 1800000)],
      ['inactiveMode', 'Inactive mode', ['dimmed', 'off']],
      ['dimBrightnessPercent', 'Dim brightness (%)', range(5, 100)]);
    fields(editor, group(parent, title), 'sensors.' + id, definitions);
  }
}

function clockFields(editor, parent) {
  const date = group(parent, 'Date and time (restart required)');
  fields(editor, date, 'services.dateTime', [
    ['timezone', 'POSIX timezone', { ...line(127), required: '' }],
    ['syncIntervalMs', 'Sync interval (ms)', range(15000)]
  ]);
  const ntp = 'services.dateTime.ntpServers';
  const grid = element('div', '', { class: 'edit-grid' });
  date.append(grid);
  const slots = at(editor.base.body, ntp);
  const servers = Array.from({ length: 3 }, (_, i) => control(grid, 'NTP server ' + (i + 1),
    slots[i], i === 0 ? { ...line(253), required: '' } : line(253)));
  editor.readers.set(ntp, () => servers.map(input => input.value));
  fields(editor, group(parent, 'Location'), 'device.location', [
    ['countryCode', 'Country code (uppercase ISO alpha-2)', { maxlength: 2, pattern: '[A-Z]{2}' }],
    ['postalCode', 'Postal code', line(16)]
  ]);
  fields(editor, group(parent, 'Weather (restart required)'), 'services.weather', [
    ['enabled', 'Enabled', toggle], ['provider', 'Provider', [['openMeteo', 'Open-Meteo']]],
    ['updateIntervalMs', 'Update interval (ms)', range(300000, 86400000)],
    ['retryIntervalMs', 'Retry interval (ms)', range(30000, 86400000)],
    ['requestTimeoutMs', 'Request timeout (ms)', range(1000, 30000)],
    ['staleTimeoutMs', 'Stale timeout (ms)', range(300001, 172800000)]
  ]);
}

function pagePatch(editor) {
  const patch = {};
  for (const [path, read] of editor.readers) {
    const value = read();
    if (same(value, at(editor.base.body, path))) continue;
    const parts = path.split('.');
    const key = parts.pop();
    const object = parts.reduce((object, name) => object[name] ??= {}, patch);
    object[key] = value;
  }
  return patch;
}

function validationMessage(editor, patch) {
  const lookup = path => at(patch, path) ?? at(editor.base.body, path);
  const display = patch.display;
  if (display?.brightness?.curve && !validCurve(display.brightness.curve))
    return 'The brightness curve needs increasing lux and non-decreasing brightness.';
  if (display?.sequence || display?.views) {
    let available = false;
    for (const [id, name] of viewNames) {
      const path = 'display.views.' + id;
      const mode = lookup(path + '.mode');
      available ||= mode !== 'off';
      if (lookup(path + '.minimumDurationMs') > lookup(path + '.maximumDurationMs'))
        return name + ': duration minimum exceeds maximum.';
      const rows = lookup('display.sequence').filter(row => row.id === id);
      if (mode === 'auto' && (display.sequence || rows.length) && !rows.some(row => row.durationMs > 0))
        return name + ': automatic mode requires a positive-duration sequence row.';
    }
    if (!available) return 'Keep at least one view available.';
  }
  if (patch.services?.weather) {
    const update = lookup('services.weather.updateIntervalMs');
    if (lookup('services.weather.retryIntervalMs') > update ||
        lookup('services.weather.staleTimeoutMs') <= update)
      return 'Weather retry must be at most the update interval, and stale timeout must exceed it.';
  }
  return '';
}

function populate(editor, config) {
  editor.base = config;
  editor.readers.clear();
  editor.content.replaceChildren();
  editor.build(editor, editor.content);
}

function dirty(editor) {
  return Boolean(editor.base && Object.keys(pagePatch(editor)).length);
}

function observeConfig(config, edit, reloads = []) {
  for (const editor of Object.values(editors)) {
    const reload = reloads.includes(editor);
    if (edit?.editor === editor || reload || (!editor.block && !dirty(editor))) {
      if (reload) editor.reload = false;
      editor.block = '';
      if (edit?.editor === editor) editor.notice = 'Configuration accepted.';
      if (reload || edit?.editor === editor || !editor.base ||
          [...editor.readers.keys(), 'display.brightness.automaticCorrectionPercent']
            .some(path => !same(at(editor.base.body, path), at(config.body, path)))) {
        populate(editor, config);
      } else {
        editor.base = config;
      }
      continue;
    }
    if (editor.base.tag !== config.tag && !editor.block) {
      editor.block = 'Configuration changed externally.';
      if (mutation?.editor === editor && !edit) mutation = null;
    }
  }
}

function mutationFailed(edit, error) {
  const editor = edit.editor;
  if (error.status === 412) {
    editor.block = 'Configuration changed externally.';
    urgent.add('config');
  } else if (error.kind !== 'http' || error.detail?.code === 'outcome_unknown' ||
      (error.status >= 500 && !['busy', 'request_canceled'].includes(error.detail?.code))) {
    editor.block = 'Mutation outcome unknown. Review the device configuration before applying again.';
    urgent.add('config');
  } else {
    editor.notice = (error.status === 422 ? 'Validation failed. ' : '') +
      (error.detail?.message || error.message);
  }
}

function renderEditors(config) {
  const location = config?.body.device?.location;
  const resolved = document.getElementById('resolved-location');
  const locationText = location?.latitude != null && location.longitude != null
    ? 'Resolved location: ' + (location.name || '') + ' (' + location.latitude + ', ' + location.longitude + ')'
    : config ? 'Location unresolved' : '';
  if (resolved.textContent !== locationText) resolved.textContent = locationText;
  let unsaved = Boolean(mutation);
  for (const editor of Object.values(editors)) {
    const changed = dirty(editor);
    unsaved ||= changed;
    const busy = mutation?.editor === editor || editor.reload;
    const words = [
      mutation?.editor === editor ? 'Applying configuration' : editor.reload ? 'Reloading configuration' :
        changed ? 'Unsaved browser edits' : '',
      config && { saved: 'Saved on device', pending: 'Accepted, awaiting persistence',
        failed: 'Device persistence failed' }[config.persistence],
      config?.restart && 'Restart required', editor.block, editor.notice,
      mode !== 'connected' && statusText[mode]
    ].filter(Boolean).join(' · ');
    if (editor.status.textContent !== words) editor.status.textContent = words;
    editor.content.disabled = Boolean(busy);
    editor.apply.disabled = !changed || Boolean(mutation || busy || editor.block ||
      confirmingBoot || mode !== 'connected' || !config);
    editor.discard.disabled = !changed || Boolean(busy);
    editor.load.disabled = Boolean(mutation || editor.reload || mode === 'auth');
  }
  if (unsaved) window.addEventListener('beforeunload', warnBeforeLeaving);
  else window.removeEventListener('beforeunload', warnBeforeLeaving);
}

function warnBeforeLeaving(event) {
  event.preventDefault();
  event.returnValue = true;
}

function addEditor(id, build) {
  const parent = document.querySelector('#' + id + ' [data-editor]');
  const editor = editors[id] = { build, readers: new Map(), block: '', notice: '' };
  const form = element('form', '', { novalidate: '', class: 'config-editor' });
  const actions = element('div', '', { class: 'edit-actions' });
  editor.status = element('p', '', { role: 'status' });
  editor.content = element('fieldset', '', { class: 'edit-content', 'aria-label': 'Configuration fields' });
  editor.apply = element('button', 'Apply', { type: 'submit' });
  editor.discard = button('Discard', () => {
    populate(editor, editor.base);
    editor.notice = '';
    render();
  });
  editor.load = button('Reload configuration', () => {
    if (dirty(editor) && !window.confirm('Reload device configuration and discard this page’s edits?')) return;
    editor.reload = true;
    editor.notice = '';
    urgent.add('config');
    render();
    schedule();
  });
  actions.append(editor.apply, editor.discard, editor.load, editor.status);
  form.append(actions, editor.content);
  parent.append(form);
  form.addEventListener('input', () => {
    editor.notice = '';
    renderEditors(snapshots.config?.data);
  });
  form.addEventListener('submit', event => {
    event.preventDefault();
    if (editor.apply.disabled) return;
    const invalid = form.querySelector(':invalid:not(fieldset):not(form)');
    if (invalid) {
      for (let parent = invalid.parentElement; parent !== form; parent = parent.parentElement)
        if (parent.tagName === 'DETAILS') parent.open = true;
      editor.notice = invalid.validationMessage;
      invalid.reportValidity();
      render();
      return;
    }
    const patch = pagePatch(editor);
    if (!Object.keys(patch).length) return;
    const body = JSON.stringify(patch);
    editor.notice = validationMessage(editor, patch) ||
      (new TextEncoder().encode(body).length > 4096 ? 'Edit exceeds 4,096 bytes. Apply fewer changes at a time.' : '');
    if (!editor.notice) mutation = { editor, tag: editor.base.tag, body };
    render();
    schedule();
  });
}

const colorNames = element('datalist', '', { id: 'color-names' });
for (const name of palette.keys()) colorNames.append(element('option', '', { value: name }));
document.body.append(colorNames);

addEditor('display', displayFields);
addEditor('sensors', sensorFields);
addEditor('clock-weather', clockFields);
showPage(false);
