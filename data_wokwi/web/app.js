'use strict';

const links = [...document.querySelectorAll('.navigation a')];
const pages = [...document.querySelectorAll('main > section')];
const navigationError = document.getElementById('navigation-error');
const connection = document.getElementById('connection');
const requestError = document.getElementById('request-error');
const meter = document.getElementById('brightness-meter');
const values = [...document.querySelectorAll('[data-value]')];

const intervals = { display: 2000, sensors: 5000, diagnostics: 10000, config: 2000 };
const pageRoutes = { dashboard: ['display', 'sensors'], sensors: ['sensors'], system: ['diagnostics'] };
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

class RestFailure extends Error {
  constructor(kind, message, response, body) {
    super(message);
    this.kind = kind;
    this.status = response?.status;
    this.headers = response?.headers;
    this.detail = body?.error;
  }
}

async function readRest(route) {
  const controller = new AbortController();
  const deadline = setTimeout(() => controller.abort(), 10000);
  let response;
  try {
    response = await fetch('/api/v1/' + route, {
      credentials: 'same-origin', mode: 'same-origin', cache: 'no-store',
      signal: controller.signal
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
          typeof ssid === 'string')
        return { boot: tag[1], revision: tag[2], unit, ssid, persistence, restart: restart === 'true' };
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
}

function scopedRoutes() {
  return pageRoutes[pageId] || [];
}

function pollRoutes() {
  return pageId === 'dashboard' && snapshots.config?.data.persistence === 'pending'
    ? ['config', ...scopedRoutes()] : scopedRoutes();
}

function nextUrgent() {
  return ['system', 'config', ...scopedRoutes()].find(route => urgent.has(route));
}

function schedule() {
  clearTimeout(timer);
  if (document.hidden || activeRequest || mode === 'auth') return;
  const priority = nextUrgent();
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
  const route = nextUrgent() ||
    pollRoutes().filter(name => (due[name] ?? 0) <= Date.now())
      .sort((a, b) => (due[a] ?? 0) - (due[b] ?? 0))[0];
  if (!route) { schedule(); return; }
  const wasUrgent = urgent.delete(route);
  activeRequest = route;
  const relevant = () => route === 'system' || route === 'config' || scopedRoutes().includes(route);
  try {
    const response = await readRest(route);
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
    if (route === 'config') confirmingBoot = false;
    delete errors[route];
    mode = 'connected';
    if (!urgent.has('system') && !urgent.has('config')) failures = 0;
  } catch (error) {
    if (relevant() || error.status === 401 || error.status === 429)
      handleFailure(route, error, wasUrgent);
  } finally {
    if (intervals[route]) due[route] = Date.now() + intervals[route];
    activeRequest = null;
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
showPage(false);
