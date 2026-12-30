'use strict';

const links = [...document.querySelectorAll('.navigation a')];
const pages = [...document.querySelectorAll('main > section')];
const navigationError = document.getElementById('navigation-error');
const connection = document.getElementById('connection-text');
const refreshButton = document.getElementById('refresh');
const refreshLabel = document.getElementById('refresh-label');
const statusBar = document.getElementById('page-status-bar');
const statusTextNode = statusBar.querySelector('p');
const statusMessages = new Map();
const statusPriority = {
  critical: 8, error: 7, validation: 6, progress: 5,
  pending: 4, info: 3, runtime: 2, normal: 1
};
let statusOrder = 0;
let statusTimer;
const meter = document.getElementById('brightness-meter');
const filesystemMeter = document.getElementById('filesystem-meter');
const ledTestPattern = document.getElementById('led-test-pattern');
const ledTestStart = document.getElementById('led-test-start');
const ledTestStop = document.getElementById('led-test-stop');
const ledTestPatterns = new Map([...ledTestPattern.options].map(option => [option.value, option.text]));
addSystemStatisticsCards();
addWifiAssociationRows();
addWifiStatusIcon();
const values = [...document.querySelectorAll('[data-value]')];

const intervals = { 'system/network': 2500, display: 2000, sensors: 5000, diagnostics: 10000, system: 10000, config: 2000 };
const pageRoutes = { dashboard: ['display', 'sensors', 'diagnostics'], system: ['system'] };
const viewNames = new Map([
  ['time', 'Time'], ['date', 'Date'], ['indoor', 'Indoor temperature'],
  ['outdoor', 'Outdoor temperature'], ['text', 'Text'],
  ['humidity', 'Outdoor humidity'], ['pressure', 'Atmospheric pressure']
]);
const configuredViews = schemaVersion => schemaVersion >= 23
  ? [...viewNames, ['copyright', 'Copyright']] : [...viewNames];
const maxViewTextBytes = 255;
const statusText = {
  connecting: 'Connecting',
  connected: 'Connected',
  offline: 'Offline · reconnecting',
  retrying: 'Service unavailable · retrying',
  throttled: 'Rate limited · waiting',
  auth: 'Authentication required · refresh to retry'
};
const snapshots = {};
const due = {};
const readRetryAt = {};
const errors = {};
const urgent = new Set(['system', 'config']);
const manualRefresh = new Set();
let pageId = 'dashboard';
let mode = 'connecting';
let activeRequest = null;
let pendingDisplayCommand = null;
let timer = null;
let retryAt = 0;
let configRetryAt = 0;
let failures = 0;
let confirmingBoot = false;
let mutation = null;
let deferredReconciliation = null;
let confirmedPatch = null;
let reviewedConflicts = null;
let administration = null;
let adminRecovery = null;
let wifiJob = null;
let displayNeedsStatus = false;
let systemTab = 'general';
let diagnosticsTab = 'resources';

class RestFailure extends Error {
  constructor(kind, message, response, body) {
    super(message);
    this.kind = kind;
    this.status = response?.status;
    this.headers = response?.headers;
    this.detail = body?.error;
  }
}

function schedulerBusy(error) {
  return error.status === 503 && error.detail?.code === 'scheduler_busy';
}

function schedulerRetryDeadline(error) {
  const after = error.headers.get('Retry-After')?.trim();
  const now = Date.now();
  const wait = /^\d+$/.test(after || '') ? Number(after) * 1000 : Date.parse(after) - now;
  return now + (Number.isFinite(wait) ? Math.max(0, wait) : 1000);
}

const operationIdPattern = /^[0-9a-f]{32}-[1-9][0-9]*$/;
const configTagPattern = /^"([0-9a-f]{32})-(\d+)"$/;
const mutationKinds = ['patch', 'restart', 'factory-reset'];

function olderConfig(config, baseline) {
  return baseline?.boot === config.boot &&
    BigInt(configTagPattern.exec(config.tag)[2]) < BigInt(configTagPattern.exec(baseline.tag)[2]);
}

async function readRest(route, edit, post, mutationKind, until = Infinity) {
  const timeout = Math.min(10000, until - performance.now());
  if (timeout <= 0) throw new RestFailure('network', 'Request timed out');
  const controller = new AbortController();
  const deadline = setTimeout(() => controller.abort(), Math.ceil(timeout));
  let response;
  try {
    response = await fetch('/api/v1/' + route, {
      credentials: 'same-origin', mode: 'same-origin', cache: 'no-store',
      signal: controller.signal,
      ...(post ? {
        method: 'POST', headers: { 'Content-Type': post.type || 'application/json' }, body: post.body
      } : edit && {
        method: 'PATCH', headers: { 'If-Match': edit.tag, 'Content-Type': 'application/merge-patch+json' },
        body: edit.body
      })
    });
    if (!mutationKind && post && response.status === 204 && post.action === 'password') return;
    let body;
    if (/^application\/json(?:;|$)/i.test(response.headers.get('Content-Type') || '')) {
      try {
        body = await response.json();
      } catch {
        if (controller.signal.aborted) throw new RestFailure('network', 'Request timed out');
      }
    }
    if (performance.now() >= until) throw new RestFailure('network', 'Request timed out');
    if (!response.ok) {
      const failure = new RestFailure('http', 'HTTP ' + response.status, response, body);
      if (route === 'config' && schedulerBusy(failure)) {
        configRetryAt = schedulerRetryDeadline(failure);
        urgent.add('config');
      }
      throw failure;
    }
    if (mutationKind) {
      if (!mutationKinds.includes(mutationKind) || response.status !== 202 || body?.status !== 'queued' ||
          typeof body.operationId !== 'string' || !operationIdPattern.test(body.operationId) ||
          body.kind !== (mutationKind === 'patch' ? undefined : mutationKind))
        throw new RestFailure('response', 'Unexpected operation response', response);
      if (mutationKind === 'patch' &&
          body.operationId.slice(0, 32) !== configTagPattern.exec(edit?.tag)?.[1])
        throw new RestFailure('response', 'PATCH admission boot mismatch', response);
    } else if (post && (['display/test', 'display/navigation'].includes(route) ? response.status !== 200 :
      post.action === 'password' || response.status !== 202 || body?.status !== 'accepted'))
      throw new RestFailure('response', 'Unexpected operation response');
    if (!body || typeof body !== 'object' || Array.isArray(body))
      throw new RestFailure('response', 'Invalid JSON response', response);
    if (route === 'config' && !edit && !post) configRetryAt = 0;
    return { body, headers: response.headers };
  } catch (error) {
    if (error instanceof RestFailure) throw error;
    throw new RestFailure('network', controller.signal.aborted ? 'Request timed out' : 'Connection failed');
  } finally {
    clearTimeout(deadline);
  }
}

async function readOperation(operationId, kind, until) {
  if (typeof operationId !== 'string' || !operationIdPattern.test(operationId))
    throw new RestFailure('response', 'Invalid operation ID');
  if (!mutationKinds.includes(kind))
    throw new RestFailure('response', 'Invalid operation kind');
  const { body, headers } = await readRest('config/operations/' + operationId, null, null, null, until);
  const patch = kind === 'patch';
  if (body.operationId === operationId && body.kind === (patch ? undefined : kind)) {
    if (body.status === 'queued' || body.status === 'executing' || (!patch && body.status === 'rebooting'))
      return body;
    if (patch && body.status === 'applied' && typeof body.etag === 'string' &&
        configTagPattern.exec(body.etag)?.[1] === operationId.slice(0, 32) &&
        body.etag === headers.get('ETag'))
      return body;
    if (patch ? body.status === 'rejected' :
        body.status === 'failed' || (kind === 'factory-reset' && body.status === 'reset_pending')) {
      const status = patch ? body.httpStatus : body.error?.httpStatus;
      const { code, message } = body.error ?? {};
      if (Number.isInteger(status) && status >= 400 && status < 600 &&
          typeof code === 'string' && typeof message === 'string') {
        const failure = new RestFailure('http', 'HTTP ' + status, { status, headers }, body);
        failure.operationId = operationId;
        throw failure;
      }
    }
  }
  throw new RestFailure('response', 'Invalid operation status');
}

const isNumber = value => typeof value === 'number' && Number.isFinite(value);
const isCount = value => Number.isInteger(value) && value >= 0;
const nullableCount = value => value === null || isCount(value);
const sampleStates = ['valid', 'disabled', 'unavailable', 'invalid', 'stale'];
const validSample = (sample, valueIsValid) => sample && sampleStates.includes(sample.status) &&
  nullableCount(sample.ageMs) && valueIsValid(sample, sample.status === 'valid');
const numericSample = (sample, key) => validSample(sample,
  (reading, valid) => valid ? isNumber(reading[key]) : reading[key] === null);

const hasExactFields = (value, ...fields) => value !== null && typeof value === 'object' &&
  !Array.isArray(value) && Object.keys(value).length === fields.length &&
  fields.every(field => Object.hasOwn(value, field));
const auxActions = new Map([
  ['none', 'None'], ['nextView', 'Next view'], ['previousView', 'Previous view'],
  ['selectView', 'Select view'], ['toggleDisplay', 'Toggle display'],
  ['toggleAutomaticCycling', 'Toggle automatic cycling'], ['toggleBrightnessMode', 'Toggle brightness mode'],
  ['increaseBrightness', 'Increase brightness'], ['decreaseBrightness', 'Decrease brightness'],
  ['toggleBackgroundEffects', 'Toggle background effects'], ['refreshWeather', 'Refresh weather'],
  ['restart', 'Restart'], ['ledMatrixTest', 'LED matrix test']
]);
const auxGestures = [
  ['shortPress', 'Short press'], ['longPress', 'Long press'], ['doublePress', 'Double press']
];
const auxViews = new Map([
  ['time', 'Time'], ['date', 'Date'], ['indoor', 'Indoor Temperature'],
  ['outdoor', 'Outdoor Temperature'], ['humidity', 'Humidity'], ['pressure', 'Pressure'],
  ['copyright', 'Copyright'], ['text', 'Text']
]);
const validAuxAssignment = assignment => hasExactFields(assignment, 'action', 'viewId') &&
  auxActions.has(assignment.action) &&
  (assignment.action === 'selectView'
    ? auxViews.has(assignment.viewId)
    : assignment.viewId === '');
const uint = (value, max = 0xffffffff) => isCount(value) && value <= max;

const validViewText = value => typeof value === 'string' &&
  !/[\u0000\uD800-\uDFFF]/u.test(value) &&
  new TextEncoder().encode(value).length <= maxViewTextBytes;

function validCopyright(view, schemaVersion) {
  const fields = ['appearance', 'mode', 'durationPolicy', 'minimumDurationMs', 'maximumDurationMs'];
  if (schemaVersion >= 24) fields.push('text');
  if (!hasExactFields(view, ...fields) ||
      (schemaVersion >= 24 && !validViewText(view.text)) ||
      !['auto', 'manual', 'off'].includes(view.mode) ||
      !['timed', 'content', 'extended'].includes(view.durationPolicy) ||
      !uint(view.minimumDurationMs) || !uint(view.maximumDurationMs) ||
      view.maximumDurationMs === 0 || view.minimumDurationMs > view.maximumDurationMs)
    return false;

  const appearance = view.appearance;
  if (!hasExactFields(appearance, 'foreground', 'background', 'alignment', 'overflow', 'scrollMode',
      'scrollSpeed', 'scrollStartDelayMs', 'scrollEndDelayMs', 'scrollGapPixels'))
    return false;

  const { foreground, background } = appearance;
  const paint = value => typeof value.color === 'string' && uint(value.brightness, 255);
  return hasExactFields(foreground, 'global', 'color', 'brightness') &&
    typeof foreground.global === 'boolean' && paint(foreground) &&
    hasExactFields(background, 'global', 'type', 'solid', 'animation') &&
    typeof background.global === 'boolean' && ['solid', 'animated'].includes(background.type) &&
    hasExactFields(background.solid, 'color', 'brightness') && paint(background.solid) &&
    hasExactFields(background.animation, 'effect', 'primaryColor', 'secondaryColor', 'brightness', 'speed') &&
    ['effect', 'primaryColor', 'secondaryColor'].every(key => typeof background.animation[key] === 'string') &&
    uint(background.animation.brightness, 255) && uint(background.animation.speed, 0xffff) &&
    ['left', 'center', 'right'].includes(appearance.alignment) && ['clip', 'scroll'].includes(appearance.overflow) &&
    ['once', 'loop', 'bounce'].includes(appearance.scrollMode) && uint(appearance.scrollSpeed, 0xffff) &&
    uint(appearance.scrollStartDelayMs) && uint(appearance.scrollEndDelayMs) && uint(appearance.scrollGapPixels, 0xffff);
}

function validConfigWithAux(body) {
  return hasExactFields(body, 'schemaVersion', 'device', 'services', 'sensors', 'display', 'aux') &&
    hasExactFields(body.aux, ...auxGestures.map(([id]) => id)) &&
    Object.values(body.aux).every(validAuxAssignment) &&
    hasExactFields(body.display?.views, ...viewNames.keys(), 'copyright') &&
    validCopyright(body.display.views.copyright, body.schemaVersion);
}

function validLedTestStatus(test) {
  if (!hasExactFields(test, 'active', 'selection', 'pattern')) return false;
  if (test.active === false) return test.selection === null && test.pattern === null;
  return test.active === true && ledTestPatterns.has(test.selection) &&
    test.pattern !== 'full' && ledTestPatterns.has(test.pattern) &&
    (test.selection === 'full' || test.selection === test.pattern);
}

function decode(route, response) {
  const { body, headers } = response;
  switch (route) {
    case 'system/network':
      if (Array.isArray(body.networks) && typeof body.state === 'string') return body;
      break;
    case 'system':
      if (typeof body.deviceName === 'string' && typeof body.wifi?.connected === 'boolean' &&
          (typeof body.wifi.ipv4 === 'string' || body.wifi.ipv4 === null)) return body;
      break;
    case 'config': {
      const tag = configTagPattern.exec(headers.get('ETag') || '');
      const persistence = headers.get('X-Config-Persistence');
      const restart = headers.get('X-Config-Restart-Required');
      const unit = body.display?.temperatureUnit;
      const gammaTenths = body.display?.brightness?.gammaTenths;
      if ((body.schemaVersion === 22 || ([23, 24, 25].includes(body.schemaVersion) && validConfigWithAux(body))) &&
          (body.schemaVersion !== 25 || (Number.isInteger(gammaTenths) && gammaTenths >= 10 && gammaTenths <= 30)) &&
          ['hPa', 'inHg'].includes(body.display?.pressureUnit) && tag && ['saved', 'pending', 'failed'].includes(persistence) &&
          ['true', 'false'].includes(restart) && ['celsius', 'fahrenheit'].includes(unit) &&
          Array.isArray(body.display.brightness?.curve) &&
          Array.isArray(body.display.sequence) && body.display.views && body.display.overlays && body.display.appearance &&
          body.sensors && body.device?.location && Array.isArray(body.services?.dateTime?.ntpServers) &&
          body.services.weather)
        return { body, tag: tag[0], boot: tag[1], unit, persistence, restart: restart === 'true' };
      break;
    }
    case 'display':
      if ((typeof body.viewId === 'string' || body.viewId === null) &&
          ['sequence', 'manual', 'modal'].includes(body.mode) &&
          ['manual', 'automatic'].includes(body.brightnessMode) &&
          typeof body.enabled === 'boolean' && isCount(body.outputBrightness) && body.outputBrightness <= 255 &&
          (!Object.hasOwn(body, 'test') || validLedTestStatus(body.test))) return body;
      break;
    case 'sensors':
      if (numericSample(body.indoorTemperature, 'celsius') && validSample(body.weather, (sample, valid) =>
          ['celsius', 'humidityPercent', 'pressureHpa'].every(key =>
            sample[key] === null || (valid && isNumber(sample[key]))) &&
          ['unknown', 'rising', 'falling', 'stable'].includes(sample.pressureTrend)) &&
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

function statusGlyph(state) {
  switch (state) {
    case 'synchronized': case 'valid': case 'connected': case 'saved': return 'success';
    case 'connecting': case 'waiting': case 'retrying': case 'throttled':
    case 'pending': case 'stale': case 'overdue': return 'warning';
    case 'offline': case 'auth': case 'disconnected': case 'failed':
    case 'invalid': case 'unavailable': return 'error';
    default: return 'unavailable';
  }
}

const number = new Intl.NumberFormat(undefined, { maximumFractionDigits: 2 });
const localTime = ms => new Date(ms).toLocaleString();
const elapsed = ms => !isCount(ms) ? '—' : ms >= 3600000 ? number.format(ms / 3600000) + ' h' :
  ms >= 60000 ? number.format(ms / 60000) + ' min' : number.format(ms / 1000) + ' s';
const bytes = count => isCount(count) ? number.format(count) + ' B' : '—';
const watts = value => isNumber(value) ? value.toFixed(2) + ' W' : '—';

function formatEnergy(wh) {
  if (!isNumber(wh)) return '—';
  return wh < 1000 ? wh.toFixed(2) + ' Wh' : (wh / 1000).toFixed(3) + ' kWh';
}

function formatProtectedTime(ms) {
  if (!isNumber(ms) || ms < 0) return '—';
  if (ms === 0) return '0 ms';
  if (ms < 1000) {
    const hundredths = Math.round(ms * 100);
    if (hundredths < 100000) return (hundredths / 100).toFixed(2) + ' ms';
  }
  const minutes = Math.floor(ms / 60000);
  const hundredths = Math.round((ms % 60000) / 10);
  if (hundredths === 6000) return number.format(minutes + 1) + ' min 0.00 s';
  const seconds = (hundredths / 100).toFixed(2) + ' s';
  return minutes ? number.format(minutes) + ' min ' + seconds : seconds;
}

const formatMeasurement = (value, divisor, unit) =>
  isNumber(value) && value >= 0 ? (value / divisor).toFixed(2) + unit : '—';

function formatUptime(ms) {
  if (!isCount(ms)) return '—';
  const total = Math.floor(ms / 1000);
  const days = Math.floor(total / 86400);
  const hours = Math.floor(total / 3600) % 24;
  const minutes = Math.floor(total / 60) % 60;
  const seconds = total % 60;
  if (!days && !hours && !minutes) return seconds + 's';
  const pad = value => String(value).padStart(2, '0');
  const prefix = (days ? days + 'd ' : '') + (days || hours ? hours + 'h ' : '');
  return prefix + (prefix ? pad(minutes) : minutes) + 'm ' + pad(seconds) + 's';
}

function render() {
  const system = snapshots.system?.data;
  const matrixPower = system?.matrixPower;
  const config = snapshots.config?.data;
  const network = snapshots['system/network']?.data;
  const association = network?.associationStatistics;
  const associated = association?.connected === true;
  const duration = association?.connectionDurationSeconds;
  const formatCount = value => uint(value, Number.MAX_SAFE_INTEGER) ? number.format(value) : '—';
  const wifiConfig = config?.body.services?.wifi;
  const display = snapshots.display?.data;
  const sensors = snapshots.sensors?.data;
  const diagnostics = snapshots.diagnostics?.data;
  const { usedBytes, totalBytes } = diagnostics?.littleFs ?? {};
  const filesystemUsed = isCount(usedBytes) && isCount(totalBytes);
  const filesystemUtilization = filesystemUsed && totalBytes > 0 && usedBytes <= totalBytes ?
    usedBytes / totalBytes * 100 : null;
  const displayPerformance = diagnostics?.displayPerformance;
  const flashProtection = diagnostics?.flashProtection;
  const configurationPersistence = diagnostics?.configurationPersistence;
  const ntp = diagnostics?.ntp;
  const weatherRetrieval = diagnostics?.weather;
  const locationResolution = diagnostics?.locationResolution;
  const scheduler = diagnostics?.operationScheduler;
  const http = diagnostics?.http;
  const serviceStatus = value => typeof value === 'string' && value ? label(value).replaceAll('-', ' ') : '—';
  const { successfulRetrievals, failedRetrievals } = weatherRetrieval ?? {};
  const scoredRetrievals = isCount(successfulRetrievals) && isCount(failedRetrievals) ?
    successfulRetrievals + failedRetrievals : 0;
  const weather = sensors?.weather;
  const location = config?.body.device?.location;
  const wifiState = system?.wifi.connected ? 'connected' :
    wifiConfig?.enabled === false ? 'disabled' : system ? 'disconnected' : undefined;
  const sensorState = (sample, settings) => sample?.status ??
    (settings?.enabled === false ? 'disabled' :
      !errors.sensors && ['connecting', 'connected'].includes(mode) ? 'waiting' : undefined);
  const sensorSettings = config?.body.sensors;
  const sensorStates = {
    indoor: sensorState(sensors?.indoorTemperature, sensorSettings?.temperature),
    light: sensorState(sensors?.ambientLight, sensorSettings?.ambientLight),
    presence: sensorState(sensors?.presence, sensorSettings?.presence)
  };
  const statuses = {
    ...sensorStates, ntp: ntp?.status, weather: weather?.status,
    wifi: wifiState, persistence: config?.persistence, connection: mode
  };
  const pressureUnit = config?.body.display.pressureUnit;
  const pressure = weather?.pressureHpa;
  const fahrenheit = config?.unit === 'fahrenheit';
  const temperature = ({ celsius }) =>
    number.format(fahrenheit ? celsius * 9 / 5 + 32 : celsius) + (fahrenheit ? ' °F' : ' °C');
  const sampled = (route) => {
    const snapshot = snapshots[route];
    if (!snapshot) return '';
    const stale = mode !== 'connected' || confirmingBoot || errors[route] ||
      ((route === 'config' ? config.persistence === 'pending' : intervals[route]) &&
        Date.now() - snapshot.at > intervals[route] * 2);
    const time = localTime(snapshot.at);
    if (stale) return 'Last known · ' + time;
    return (route === 'config' && config.persistence !== 'pending' ? 'Config snapshot · ' : 'Last checked · ') + time;
  };
  const text = {
    'device-name': system?.deviceName || 'Matrix Clock',
    view: display ? (display.viewId === null ? 'No active view' : viewNames.get(display.viewId) || display.viewId) : '—',
    mode: display ? label(display.mode) : '—',
    'brightness-mode': display ? label(display.brightnessMode) : '—',
    brightness: display ? Math.round(display.outputBrightness * 100 / 255) + '%' : '—',
    indoor: reading(sensors?.indoorTemperature, temperature),
    humidity: weather?.humidityPercent == null ? '\u2014' : Math.round(weather.humidityPercent) + '%',
    pressure: pressure == null || !pressureUnit ? '\u2014' :
      (pressureUnit === 'inHg' ? (pressure * 0.029529983).toFixed(1) : Math.round(pressure)) + ' ' + pressureUnit,
    trend: pressure == null ? '\u2014' : label(weather.pressureTrend),
    outdoor: weather?.celsius != null ? temperature(weather) : '—',
    'weather-location': location?.latitude != null && location.longitude != null ? location.name || '—' : '—',
    weather: weather ? label(weather.status) : 'Unavailable',
    'outdoor-age': elapsed(weather?.ageMs),
    light: reading(sensors?.ambientLight, value => number.format(value.lux) + ' lx'),
    presence: reading(sensors?.presence, value =>
      value.moving && value.stationary ? 'Moving and stationary' :
        value.moving ? 'Moving' : value.stationary ? 'Stationary' : 'No presence'),
    uptime: formatUptime(system?.uptimeMs),
    firmware: system?.firmware || '—',
    'matrix-power-current': watts(matrixPower?.currentWatts),
    'matrix-power-average': watts(matrixPower?.averageWatts),
    'matrix-power-energy': formatEnergy(matrixPower?.totalEnergyWh),
    'display-target-fps': isNumber(displayPerformance?.targetFps) && displayPerformance.targetFps >= 0 ?
      number.format(Math.round(displayPerformance.targetFps)) + ' fps' : '—',
    'display-rendering-fps': formatMeasurement(displayPerformance?.renderingFps, 1, ' fps'),
    'display-transmission-fps': formatMeasurement(displayPerformance?.transmissionFps, 1, ' fps'),
    'display-measurement-interval': formatMeasurement(displayPerformance?.measurementIntervalMs, 1000, ' s'),
    'display-accepted-transmissions': formatCount(displayPerformance?.acceptedTransmissions),
    'display-completed-transmissions': formatCount(displayPerformance?.completedTransmissions),
    'display-transmission-failures': formatCount(displayPerformance?.transmissionFailures),
    'display-transmission-timeouts': formatCount(displayPerformance?.transmissionTimeouts),
    'flash-successful-acquisitions': formatCount(flashProtection?.successfulAcquisitions),
    'flash-completed-cycles': formatCount(flashProtection?.completedCycles),
    'flash-acquisition-timeouts': formatCount(flashProtection?.acquisitionTimeouts),
    'flash-total-protected-time': formatProtectedTime(flashProtection?.totalProtectedMs),
    'flash-average-protected-time': formatProtectedTime(flashProtection?.averageProtectedMs),
    'flash-max-protected-time': formatProtectedTime(flashProtection?.maxProtectedMs),
    'config-save-status': ['saved', 'pending', 'failed'].includes(configurationPersistence?.status) ?
      label(configurationPersistence.status) : '—',
    'config-save-pending': typeof configurationPersistence?.savePending === 'boolean' ?
      (configurationPersistence.savePending ? 'Yes' : 'No') : '—',
    'config-save-attempts': formatCount(configurationPersistence?.saveAttempts),
    'config-save-successful': formatCount(configurationPersistence?.successfulSaves),
    'config-save-failed': formatCount(configurationPersistence?.failedSaves),
    'config-save-last-duration': formatProtectedTime(configurationPersistence?.lastSaveDurationMs),
    'config-save-average-duration': formatProtectedTime(configurationPersistence?.averageSaveDurationMs),
    'config-save-max-duration': formatProtectedTime(configurationPersistence?.maxSaveDurationMs),
    'config-save-success-age': elapsed(configurationPersistence?.lastSuccessfulSaveAgeMs),
    'services-ntp-status': serviceStatus(ntp?.status),
    'services-ntp-successes': formatCount(ntp?.successfulSyncCount),
    'services-ntp-time': ntp?.hasSynchronized === true && isCount(ntp.lastSuccessfulSyncUtc) ?
      localTime(ntp.lastSuccessfulSyncUtc * 1000) : '—',
    'services-ntp-age': elapsed(ntp?.syncAgeMs),
    'services-ntp-interval': elapsed(ntp?.activeSyncIntervalMs),
    'services-weather-status': serviceStatus(weatherRetrieval?.status),
    'services-weather-attempts': formatCount(weatherRetrieval?.retrievalAttempts),
    'services-weather-successes': formatCount(successfulRetrievals),
    'services-weather-failures': formatCount(failedRetrievals),
    'services-weather-discards': formatCount(weatherRetrieval?.discardedRetrievals),
    'services-weather-success-rate': scoredRetrievals ?
      (successfulRetrievals / scoredRetrievals * 100).toFixed(1) + '%' : '—',
    'services-weather-last-duration': formatProtectedTime(weatherRetrieval?.lastRetrievalDurationMs),
    'services-weather-average-duration': formatProtectedTime(weatherRetrieval?.averageRetrievalDurationMs),
    'services-weather-max-duration': formatProtectedTime(weatherRetrieval?.maxRetrievalDurationMs),
    'services-weather-success-age': elapsed(weatherRetrieval?.lastSuccessfulRetrievalAgeMs),
    'services-weather-next': elapsed(weatherRetrieval?.nextRetrievalInMs),
    'services-location-status': serviceStatus(locationResolution?.status),
    'services-location-resolved': typeof locationResolution?.resolved === 'boolean' ?
      (locationResolution.resolved ? 'Yes' : 'No') : '—',
    'services-location-attempts': formatCount(locationResolution?.resolutionAttempts),
    'services-location-successes': formatCount(locationResolution?.successfulResolutions),
    'services-location-failures': formatCount(locationResolution?.failedResolutions),
    'services-location-discards': formatCount(locationResolution?.discardedResolutions),
    'services-location-last-duration': formatProtectedTime(locationResolution?.lastResolutionDurationMs),
    'services-scheduler-active': scheduler?.activeOperation === null ? 'Idle' : serviceStatus(scheduler?.activeOperation),
    'services-scheduler-pending': formatCount(scheduler?.pendingCount),
    'services-scheduler-completed': formatCount(scheduler?.completedLeases),
    'services-scheduler-deferred': formatCount(scheduler?.deferredIntents),
    'services-scheduler-cancelled': formatCount(scheduler?.cancelledIntents),
    'services-scheduler-average-wait': formatProtectedTime(scheduler?.averageWaitMs),
    'services-scheduler-max-wait': formatProtectedTime(scheduler?.maximumWaitMs),
    'services-scheduler-average-hold': formatProtectedTime(scheduler?.averageHoldMs),
    'services-scheduler-max-hold': formatProtectedTime(scheduler?.maximumHoldMs),
    'services-http-total': formatCount(http?.totalRequests),
    'services-http-rest': formatCount(http?.restRequests),
    'services-http-assets': formatCount(http?.assetRequests),
    'services-http-client-errors': formatCount(http?.clientErrorResponses),
    'services-http-server-errors': formatCount(http?.serverErrorResponses),
    'services-http-scheduler-busy': formatCount(http?.schedulerBusyResponses),
    'services-http-auth-failures': formatCount(http?.authenticationFailures),
    'services-http-last-duration': formatProtectedTime(http?.lastRequestDurationMs),
    'services-http-average-duration': formatProtectedTime(http?.averageRequestDurationMs),
    'services-http-max-duration': formatProtectedTime(http?.maxRequestDurationMs),
    'network-ssid': network?.ssid || '—',
    'network-mac': network?.mac || '—',
    'network-rssi': isNumber(network?.rssi) ? network.rssi + ' dBm' : '—',
    'network-hostname': network?.hostname ? network.hostname + (network.mdns ? '' : ' (unavailable)') : '—',
    'network-channel': associated && uint(association.channel, 255) ? String(association.channel) : '—',
    'network-duration': associated && uint(duration, Number.MAX_SAFE_INTEGER / 1000) ?
      formatUptime(duration * 1000) : '—',
    'network-successful-connections': formatCount(association?.successfulConnections),
    'network-reconnects': formatCount(association?.reconnects),
    'network-disconnections': formatCount(association?.disconnections),
    'network-last-disconnection-reason': uint(association?.lastDisconnectionReason, 255) ?
      String(association.lastDisconnectionReason) : '—',
    'wifi-enabled': wifiConfig ? (wifiConfig.enabled ? 'Enabled' : 'Disabled') : '—',
    'wifi-timeout': elapsed(wifiConfig?.connectionTimeoutMs),
    'wifi-delay': elapsed(wifiConfig?.reconnectDelayMs),
    'wifi-poll': elapsed(wifiConfig?.pollIntervalMs),
    ntp: ntp ? label(ntp.status) : '—',
    'ntp-time': ntp?.lastSuccessfulSyncUtc == null ? '—' : localTime(ntp.lastSuccessfulSyncUtc * 1000),
    'ntp-age': elapsed(ntp?.syncAgeMs),
    wifi: wifiState ? label(wifiState) : '—',
    ip: system?.wifi.ipv4 || '—',
    persistence: config ? label(config.persistence) : '—',
    restart: config ? (config.restart ? 'Yes' : 'No') : '—',
    free: bytes(diagnostics?.freeHeapBytes),
    minimum: bytes(diagnostics?.minimumFreeHeapBytes),
    largest: bytes(diagnostics?.largestFreeBlockBytes),
    filesystem: filesystemUsed ? bytes(usedBytes) + ' / ' + bytes(totalBytes) : '—',
    'filesystem-utilization': filesystemUtilization === null ? '—' : number.format(filesystemUtilization) + '%',
    'http-stack': bytes(diagnostics?.taskStackHeadroomBytes.http),
    'display-stack': bytes(diagnostics?.taskStackHeadroomBytes.display),
    'weather-stack': bytes(diagnostics?.taskStackHeadroomBytes.weather)
  };
  for (const route of ['system', 'config', 'display', 'sensors', 'diagnostics'])
    text[route + '-time'] = sampled(route);
  for (const [id, sample] of [['indoor', sensors?.indoorTemperature],
    ['light', sensors?.ambientLight], ['presence', sensors?.presence]])
    text[id + '-age'] = isCount(sample?.ageMs) ? 'Sample age ' + elapsed(sample.ageMs) : '';
  for (const node of values) {
    const next = text[node.dataset.value];
    if (node.textContent !== next) node.textContent = next;
  }
  for (const icon of document.querySelectorAll('[data-status-icon]')) {
    const key = icon.dataset.statusIcon;
    const state = statuses[key];
    const href = '#icon-' + statusGlyph(state);
    if (icon.getAttribute('href') !== href) icon.setAttribute('href', href);
    if (Object.hasOwn(sensorStates, key))
      icon.closest('dd').title = state === 'valid' ? 'Sensor operational' : 'Sensor ' + (state || 'status unknown');
  }
  meter.hidden = !display;
  if (display) meter.value = display.outputBrightness;
  filesystemMeter.hidden = filesystemUtilization === null;
  if (filesystemUtilization !== null) filesystemMeter.value = filesystemUtilization;
  if (connection.textContent !== statusText[mode]) connection.textContent = statusText[mode];
  const refreshing = manualRefresh.size > 0;
  refreshLabel.textContent = refreshing ? 'Refreshing…' : 'Refresh';
  refreshButton.setAttribute('aria-busy', refreshing);
  refreshButton.setAttribute('aria-disabled', refreshing || Boolean(
    (administration && mode !== 'auth') || wifiJob));
  renderEditors(config);
  renderWifi(network);
  renderDisplayControls();
  for (const button of adminButtons)
    button.disabled = Boolean(wifiJob || mutation || deferredReconciliation || administration || adminRecovery);
}

function diagnosticsRoute() {
  return diagnosticsTab === 'power' ? 'system' : 'diagnostics';
}

function publishStatus(id, text, severity, { page, expires } = {}) {
  if (!text) {
    statusMessages.delete(id);
    return;
  }
  const previous = statusMessages.get(id);
  if (!expires && previous?.text === text && previous.severity === severity) return;
  statusMessages.set(id, { text, severity, priority: statusPriority[severity], page,
    expires, order: ++statusOrder });
}

function scheduleStatusExpiry() {
  clearTimeout(statusTimer);
  const now = performance.now();
  let next = Infinity;
  for (const [id, message] of statusMessages) {
    if (message.expires === undefined) continue;
    if (message.expires <= now) statusMessages.delete(id);
    else next = Math.min(next, message.expires);
  }
  if (Number.isFinite(next)) {
    statusTimer = setTimeout(() => {
      scheduleStatusExpiry();
      renderPageStatus();
    }, Math.ceil(next - now));
  }
}

function setOperationFeedback(origin, text, severity = 'info', source = 'operation') {
  publishStatus('feedback:' + source + ':' + origin, text, severity, {
    expires: performance.now() + (severity === 'error' ? 10000 : 5000)
  });
  scheduleStatusExpiry();
}

function renderPageStatus() {
  for (const route of Object.keys(intervals)) {
    const error = errors[route];
    const show = error && !error.operation && error.kind !== 'network' && error.coveredBy !== mode;
    const name = route === 'system/network' ? 'Network' : route === 'config' ? 'Configuration' : label(route);
    publishStatus('read:' + route, show ? name + ': ' + error.message : '', 'critical');
  }
  publishLedTestStatus();
  const now = performance.now();
  let selected;
  for (const message of statusMessages.values()) {
    if ((message.expires !== undefined && message.expires <= now) ||
        (message.page && message.page !== pageId)) continue;
    if (!selected || message.priority > selected.priority ||
        (message.priority === selected.priority && message.order > selected.order)) selected = message;
  }
  const text = selected?.text || '';
  if (statusTextNode.textContent !== text) statusTextNode.textContent = text;
  for (const editor of Object.values(editors)) editor.actions.hidden = editor.id !== pageId;
  const wifiNotice = statusMessages.get('feedback:wifi:system');
  wifi('dismiss').hidden = !(selected && (
    (selected === wifiNotice && selected.severity === 'error') ||
    (selected === statusMessages.get('wifi') && !wifiJob)));
  sizeActionBar();
}

function pollsDisplay(tab) {
  return tab === undefined || tab === 'general' || tab === 'brightness';
}

function scopedRoutes() {
  if (pageId === 'display' && pollsDisplay(editors.display?.tab)) return ['display'];
  if (pageId === 'system') {
    if (systemTab === 'administration') return ['system', 'display'];
    if (systemTab === 'network') return ['system', 'system/network', 'config'];
    if (systemTab === 'diagnostics' && diagnosticsRoute() === 'diagnostics') return ['system', 'diagnostics'];
  }
  return pageRoutes[pageId] || [];
}

function pollRoutes() {
  return adminRecovery || configRetryAt || pageId === 'dashboard' || editors[pageId] ||
    Object.values(editors).some(editor => editor.reload) ||
    ['pending', 'failed'].includes(snapshots.config?.data.persistence)
    ? ['config', ...scopedRoutes()] : scopedRoutes();
}

function urgentRoutes() {
  return ['system', 'config', ...scopedRoutes()].filter(route => urgent.has(route));
}

function readRetryDeadline(route) {
  return route === 'config' ? configRetryAt : readRetryAt[route] ?? 0;
}

function nextUrgent(now) {
  return urgentRoutes().find(route => now >= readRetryDeadline(route));
}

function pollDue(route) {
  if (route === 'config' && configRetryAt && urgent.has(route)) return configRetryAt;
  return Math.max(due[route] ?? 0, readRetryDeadline(route));
}

function mutationDue() {
  return Math.max(mutation?.pollAt || 0, mutation?.reconcile ? configRetryAt : 0);
}

function schedule() {
  clearTimeout(timer);
  if (activeRequest) return;
  const deadline = administration?.until || mutation?.reconcileUntil ||
    (mutation && !mutation.reconcile && mutation.until) || Infinity;
  const remaining = Math.max(0, deadline - performance.now());
  if (document.hidden || mode === 'auth') {
    if (Number.isFinite(remaining))
      timer = setTimeout(runNext, Math.ceil(remaining));
    return;
  }
  if (administration) {
    const now = Date.now();
    const delay = administration.until
      ? Math.min(remaining, Math.max(
        administration.operationId ? 500 : 1500, configRetryAt - now,
        administration.action !== 'password' ? retryAt - now : 0))
      : administration.action === 'password' ? 0 : Math.max(0, configRetryAt - now);
    timer = setTimeout(runNext, Math.ceil(delay));
    return;
  }
  if (wifiJob) {
    const now = Date.now();
    const next = wifiJob.retryAt ?? now + 1500;
    const delay = wifiJob.wait ? Math.max(0, Math.min(wifiJob.wait, next) - now) : 0;
    timer = setTimeout(runNext, delay);
    return;
  }
  const now = Date.now();
  const next = mutation ? mutationDue() :
    Math.min(...urgentRoutes().map(readRetryDeadline), ...pollRoutes().map(pollDue));
  const delay = Math.min(remaining, Math.max(next, retryAt) - Date.now());
  if (Number.isFinite(delay))
    timer = setTimeout(runNext, Math.min(2147483647, Math.ceil(Math.max(0, delay))));
}

function failureMessage(error, fallback) {
  const code = error.detail?.code;
  if (code === 'outcome_unknown') return 'The device did not confirm the outcome. Check its current status.';
  if (error.status === 401) return 'Sign in again to continue.';
  if (error.status === 429) return 'Too many requests. Wait a moment before continuing.';
  if (code === 'scheduler_busy' || code === 'mutation_pending' || code === 'busy')
    return 'The device is busy. Wait for the current operation to finish.';
  if (code === 'request_canceled') return 'The request was canceled before the device could process it.';
  const detail = typeof error.detail?.message === 'string' ? error.detail.message.trim() : '';
  if (detail && !/\bHTTP\b|\b[45]\d{2}\b|\b[a-z]+(?:_[a-z]+)+\b|\b\w*Error\b|[{}]/i.test(detail))
    return detail;
  if (error.kind === 'network') return 'Could not reach the device.';
  return fallback;
}

function handleFailure(route, error, wasUrgent, operation = false) {
  const failure = {
    message: failureMessage(error, 'Could not read the current status.'),
    kind: error.kind, coveredBy: null, operation
  };
  if (route) errors[route] = failure;
  if (error.status === 401) {
    mode = 'auth';
    failure.coveredBy = mode;
  } else if (error.status === 429) {
    const after = error.headers.get('Retry-After')?.trim();
    const delay = /^\d+$/.test(after || '') ? Number(after) * 1000 : Date.parse(after) - Date.now();
    retryAt = Date.now() + (Number.isFinite(delay) ? Math.max(1000, delay) : 2000);
    if (wasUrgent) urgent.add(route);
    mode = 'throttled';
    failure.coveredBy = mode;
  } else if (error.kind === 'network' || [502, 503, 504].includes(error.status) ||
      ((mutation || (administration && administration.action !== 'password')) && error.status >= 500)) {
    mode = error.kind === 'network' ? 'offline' : 'retrying';
    if (error.kind === 'http' && !error.detail?.message) failure.coveredBy = mode;
    confirmingBoot = true;
    retryAt = Date.now() + Math.min(15000, 1000 * 2 ** Math.min(failures++, 4));
    urgent.add('system');
    urgent.add('config');
  } else {
    mode = 'connected';
  }
}

function expireReconciliation(edit) {
  if (mutation !== edit || !edit?.reconcileUntil || performance.now() < edit.reconcileUntil) return false;
  deferredReconciliation = edit;
  mutation = null;
  return true;
}

function resolveDeferredEditor(editor) {
  if (!deferredReconciliation?.editors.includes(editor)) return;
  const remaining = deferredReconciliation.editors.filter(participant => participant !== editor);
  deferredReconciliation = remaining.length
    ? { ...deferredReconciliation, editor: remaining[0], editors: remaining }
    : null;
}

async function runNext() {
  if (activeRequest) return;
  if (administration) { await runAdministration(); return; }
  const edit = mutation;
  if (expireReconciliation(edit)) {
    render();
    schedule();
    return;
  }
  const now = Date.now();
  if (edit && !edit.reconcile && edit.until && performance.now() >= edit.until) {
    mutationFailed(edit, new RestFailure('response', 'Operation status timed out'));
    edit.reconcile = true;
    edit.pollAt = 0;
    render();
  }
  if (document.hidden || mode === 'auth') { schedule(); return; }
  if (wifiJob) { await runWifiJob(); return; }
  if (now < Math.max(retryAt, mutationDue())) { schedule(); return; }
  const route = (edit && 'config') || nextUrgent(now) ||
    pollRoutes().filter(name => pollDue(name) <= now)
      .sort((a, b) => pollDue(a) - pollDue(b))[0];
  if (!route) { schedule(); return; }
  const wasUrgent = (!edit || edit.reconcile) && urgent.delete(route);
  const reloads = !edit && route === 'config' ? Object.values(editors).filter(editor => editor.reload) : [];
  const sameBootRecovery = adminRecovery?.allowSameBoot;
  const refreshPage = !edit && manualRefresh.has(route) ? pageId : null;
  activeRequest = route;
  renderDisplayControls();
  let contention = false;
  const relevant = () => route === 'system' || route === 'config' || scopedRoutes().includes(route);
  try {
    if (edit && !edit.reconcile) {
      if (!edit.until) {
        edit.until = performance.now() + 45000;
        const { body } = await readRest('config', edit, null, 'patch');
        edit.operationId = body.operationId;
      } else {
        const status = await readOperation(edit.operationId, 'patch', edit.until);
        if (status.status === 'applied') {
          edit.appliedTag = status.etag;
          edit.reconcileUntil = performance.now() + 5000;
          confirmedPatch = { tag: status.etag, previousTag: edit.tag };
          edit.reconcile = true;
        }
      }
      edit.pollAt = edit.reconcile ? 0 : Date.now() + 500;
      retryAt = failures = 0;
      mode = 'connected';
      return;
    }
    const response = await readRest(route, null, null, null, edit?.reconcileUntil);
    if (!relevant()) return;
    const data = decode(route, response);
    if (expireReconciliation(edit)) return;
    if (route === 'config' && olderConfig(data, snapshots.config?.data)) return;
    const reconciliation = route === 'config' ? (edit?.appliedTag ? edit : deferredReconciliation) : null;
    const applied = reconciliation && reconciliation.appliedTag === data.tag;
    let newer = false;
    if (reconciliation && !applied) {
      const [, boot, revision] = configTagPattern.exec(reconciliation.appliedTag);
      if (boot === data.boot) {
        const current = BigInt(configTagPattern.exec(data.tag)[2]);
        const expected = BigInt(revision);
        if (current < expected) {
          if (edit) edit.pollAt = Date.now() + 500;
          return;
        }
        newer = current > expected;
      }
    }
    if (route === 'config' && snapshots.config && snapshots.config.data.boot !== data.boot) {
      invalidateRuntime();
      if (manualRefresh.size) {
        for (const name of ['system', ...scopedRoutes()].filter(name => name !== 'config')) {
          manualRefresh.add(name);
          urgent.add(name);
        }
      }
    }
    snapshots[route] = { data, at: Date.now() };
    if (route === 'display') displayNeedsStatus = false;
    if (route === 'config') {
      if (confirmedPatch) {
        if (data.tag === confirmedPatch.tag) confirmedPatch.previousTag = null;
        else if (data.tag !== confirmedPatch.previousTag) confirmedPatch = null;
      }
      if (reconciliation && !applied && !newer) {
        for (const participant of reconciliation.editors ?? [reconciliation.editor]) {
          participant.block = 'Configuration changed after Apply. Reload to apply.';
          participant.reconcileRevision = false;
        }
      }
      if (edit) mutation = null;
      // The serialized request body is the immutable record of submitted values.
      observeConfig(data, applied || newer ? reconciliation : null, reloads, manualRefresh.has(route),
        sameBootRecovery);
      if (reconciliation === deferredReconciliation) deferredReconciliation = null;
    }
    if (route === 'config') confirmingBoot = false;
    delete errors[route];
    mode = 'connected';
    if (refreshPage && manualRefresh.has(route) && manualRefresh.size === 1 &&
        !['system', 'config', ...scopedRoutes()].some(name => errors[name]))
      setOperationFeedback(refreshPage, 'Status refreshed.', 'info', 'refresh');
    if (!urgent.has('system') && !urgent.has('config')) failures = 0;
  } catch (error) {
    contention = (route === 'config' || !edit) && schedulerBusy(error);
    if (contention && route !== 'config' && relevant()) {
      readRetryAt[route] = schedulerRetryDeadline(error);
      if (wasUrgent || manualRefresh.has(route)) urgent.add(route);
    }
    if (!edit) {
      if (!contention && (relevant() || error.status === 401 || error.status === 429)) {
        handleFailure(route, error, wasUrgent, Boolean(refreshPage));
        if (refreshPage)
          setOperationFeedback(refreshPage, failureMessage(error, 'Could not refresh the status.'),
            'error', 'refresh');
      }
    } else if (error.operationId) {
      mutationFailed(edit, error);
      edit.reconcile = true;
      edit.pollAt = 0;
    } else {
      const transient = error.kind === 'network' || error.status >= 500 ||
        error.status === 401 || error.status === 429;
      if (!edit.reconcile && (!edit.operationId || !transient)) {
        mutationFailed(edit, edit.operationId
          ? new RestFailure('response', 'Operation status unavailable') : error);
        edit.reconcile = true;
        edit.pollAt = 0;
      } else {
        edit.pollAt = Date.now() + 500;
      }
      if (transient && !contention) handleFailure(route, error, wasUrgent, true);
    }
  } finally {
    expireReconciliation(edit);
    if (!contention) delete readRetryAt[route];
    if (intervals[route]) due[route] = readRetryAt[route] ?? Date.now() + intervals[route];
    activeRequest = null;
    if (!contention) {
      if (mode !== 'connected') manualRefresh.clear();
      else if (!mutation) manualRefresh.delete(route);
      else if (manualRefresh.has(route)) urgent.add(route);
    }
    if (pendingDisplayCommand) {
      const { route: commandRoute, payload } = pendingDisplayCommand;
      pendingDisplayCommand = null;
      void sendDisplayCommand(commandRoute, payload);
    }
    render();
    schedule();
  }
}

function invalidateRuntime() {
  for (const route of Object.keys(readRetryAt)) delete readRetryAt[route];
  for (const name of ['system', 'display', 'sensors', 'diagnostics']) {
    delete snapshots[name];
    delete errors[name];
    delete due[name];
  }
  urgent.add('system');
}

function refresh(manual = false) {
  if (manual && ((administration && mode !== 'auth') || wifiJob ||
      (manualRefresh.size && !adminRecovery))) return;
  if (manual && !administration && adminRecovery && !adminRecovery.allowSameBoot &&
      !adminRecovery.resetPending && !adminRecovery.failed &&
      window.confirm('Allow editing after a fresh configuration read, even if the clock has not rebooted? ' +
        'The original operation may still execute.')) {
    adminRecovery.allowSameBoot = true;
    urgent.add('config');
  }
  if (mode === 'auth') {
    mode = 'connecting';
    for (const route of Object.keys(errors)) delete errors[route];
  }
  for (const route of ['system', 'config', ...scopedRoutes()]) {
    if (manual) manualRefresh.add(route);
    if (route !== activeRequest) urgent.add(route);
  }
  render();
  schedule();
}

function showPage(focusHeading) {
  const hash = location.hash;
  if (hash === '#main') {
    document.getElementById('main').focus();
    return;
  }

  const requested = hash === '#clock-weather' ? 'services' : hash.slice(1) || 'dashboard';
  const diagnosticsMatch = /^system-diagnostics(?:-(display|power|storage|services))?$/.exec(requested);
  const switchingDiagnostics = pageId === 'system' && systemTab === 'diagnostics' && diagnosticsMatch;
  const tab = requested === 'network' || requested === 'system-network' ? 'network' :
    requested === 'system-administration' ? 'administration' : diagnosticsMatch ? 'diagnostics' : null;
  systemTab = tab || 'general';
  diagnosticsTab = diagnosticsMatch?.[1] || 'resources';
  const systemSection = document.getElementById('system');
  for (const panel of systemSection.querySelectorAll('[data-system-panel]'))
    panel.hidden = panel.dataset.systemPanel !== systemTab;
  for (const link of systemSection.querySelectorAll('.system-primary-nav a'))
    link.setAttribute('aria-pressed', link.hash === (systemTab === 'general' ? '#system' : '#system-' + systemTab));
  for (const link of systemSection.querySelectorAll('.system-diagnostics-nav a'))
    link.setAttribute('aria-pressed', link.hash === (diagnosticsTab === 'resources' ?
      '#system-diagnostics' : '#system-diagnostics-' + diagnosticsTab));
  for (const panel of systemSection.querySelectorAll('[data-diagnostics-panel]'))
    panel.hidden = panel.dataset.diagnosticsPanel !== diagnosticsTab;
  for (const sample of systemSection.querySelectorAll('[data-diagnostics-sample]'))
    sample.hidden = sample.dataset.diagnosticsSample !== diagnosticsRoute();
  if (tab === 'network') {
    urgent.add('system/network');
    urgent.add('system');
  }
  const page = pages.find(section => section.id === (tab ? 'system' : requested));
  const active = page || pages[0];
  pageId = active.id;
  if (editors[pageId] && activeRequest !== 'config') urgent.add('config');
  for (const route of urgent)
    if (route !== 'system' && route !== 'config' && !scopedRoutes().includes(route)) urgent.delete(route);
  for (const route of manualRefresh)
    if (route !== 'system' && route !== 'config' && !scopedRoutes().includes(route)) manualRefresh.delete(route);
  navigationError.hidden = Boolean(page);
  for (const section of pages) section.hidden = section !== active;
  for (const link of links) {
    if (link.hash === '#' + active.id) link.setAttribute('aria-current', 'page');
    else link.removeAttribute('aria-current');
  }

  const heading = active.querySelector('h1');
  document.title = heading.textContent + ' | Matrix Clock';
  render();
  if (focusHeading && !switchingDiagnostics)
    (hash === '#clock-weather' && document.getElementById('clock-weather') || heading).focus();
  schedule();
}

refreshButton.addEventListener('click', () => refresh(true));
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
function same(a, b) {
  if (Object.is(a, b) || a === b) return true;
  if (!a || !b || typeof a !== 'object' || typeof b !== 'object') return false;
  if ((Array.isArray(a) || Array.isArray(b)) &&
      (!Array.isArray(a) || !Array.isArray(b) || a.length !== b.length)) return false;
  const keys = Object.keys(a);
  return keys.length === Object.keys(b).length &&
    keys.every(key => Object.hasOwn(b, key) && same(a[key], b[key]));
}
const at = (value, path) => path.split('.').reduce((object, key) => object?.[key], value);
const colorHex = value => /^#[0-9a-f]{8}$/i.test(value) ? value.slice(1) : palette.get(value?.toLowerCase?.());

function element(tag, text, attributes) {
  const node = document.createElement(tag);
  if (text) node.textContent = text;
  for (const [key, value] of Object.entries(attributes || {})) node.setAttribute(key, value);
  return node;
}

function systemStatisticsCard(title, iconName, fields, description) {
  const panel = element('div', '', { class: 'panel' });
  const heading = element('h2');
  const svgNamespace = 'http://www.w3.org/2000/svg';
  const icon = document.createElementNS(svgNamespace, 'svg');
  icon.setAttribute('class', 'icon');
  icon.setAttribute('aria-hidden', 'true');
  icon.setAttribute('focusable', 'false');
  const glyph = document.createElementNS(svgNamespace, 'use');
  glyph.setAttribute('href', '#icon-' + iconName);
  icon.append(glyph);
  heading.append(icon, ' ' + title);
  const metrics = element('dl', '', { class: 'metrics' });
  for (const [label, key] of fields) {
    const row = element('div');
    row.append(element('dt', label), element('dd', '—', { 'data-value': key }));
    metrics.append(row);
  }
  panel.append(heading, metrics);
  if (description) panel.append(element('p', description, { class: 'system-monitoring-note' }));
  return panel;
}

function addSystemStatisticsCards() {
  const matrixPower = systemStatisticsCard('Matrix Power Consumption', 'light', [
    ['Current power', 'matrix-power-current'],
    ['Average power', 'matrix-power-average'],
    ['Total energy consumed', 'matrix-power-energy']
  ], 'Estimated LED matrix consumption since startup. Excludes controller, sensors and power supply losses.');
  const displayPerformance = systemStatisticsCard('Display Performance', 'clock', [
    ['Target frame rate', 'display-target-fps'],
    ['Rendering frame rate', 'display-rendering-fps'],
    ['Transmission frame rate', 'display-transmission-fps'],
    ['Measurement interval', 'display-measurement-interval'],
    ['Accepted transmissions', 'display-accepted-transmissions'],
    ['Completed transmissions', 'display-completed-transmissions'],
    ['Transmission failures', 'display-transmission-failures'],
    ['Transmission timeouts', 'display-transmission-timeouts']
  ], 'Frame rates are measured over approximately 10 seconds. Transmission rates depend on display content changes. Counters are cumulative since firmware startup.');
  const flashProtection = systemStatisticsCard('Flash Protection', 'lock', [
    ['Successful acquisitions', 'flash-successful-acquisitions'],
    ['Completed cycles', 'flash-completed-cycles'],
    ['Acquisition timeouts', 'flash-acquisition-timeouts'],
    ['Total protected time', 'flash-total-protected-time'],
    ['Average protected time', 'flash-average-protected-time'],
    ['Maximum protected time', 'flash-max-protected-time']
  ], 'Durations measure how long the flash protection guard is held, rather than physical flash write time. Duration statistics cover completed cycles only. Counters are cumulative since firmware startup.');
  document.querySelector('[data-diagnostics-panel="power"]').append(matrixPower);
  document.querySelector('[data-diagnostics-panel="display"]').append(displayPerformance);
  document.querySelector('[data-diagnostics-panel="storage"]').append(flashProtection);
  document.querySelector('[data-diagnostics-panel="services"]').append(
    systemStatisticsCard('Date & Time (NTP)', 'clock', [
      ['Status', 'services-ntp-status'],
      ['Successful synchronizations', 'services-ntp-successes'],
      ['Last successful synchronization', 'services-ntp-time'],
      ['Synchronization age', 'services-ntp-age'],
      ['Synchronization interval', 'services-ntp-interval']
    ]),
    systemStatisticsCard('Weather Retrieval', 'weather', [
      ['Status', 'services-weather-status'],
      ['Retrieval attempts', 'services-weather-attempts'],
      ['Successful retrievals', 'services-weather-successes'],
      ['Failed retrievals', 'services-weather-failures'],
      ['Discarded retrievals', 'services-weather-discards'],
      ['Success rate', 'services-weather-success-rate'],
      ['Last retrieval duration', 'services-weather-last-duration'],
      ['Average retrieval duration', 'services-weather-average-duration'],
      ['Maximum retrieval duration', 'services-weather-max-duration'],
      ['Last successful retrieval age', 'services-weather-success-age'],
      ['Next retrieval eligibility', 'services-weather-next']
    ], 'Eligibility is measured at the last check. Retrieval still depends on network readiness and scheduler admission.'),
    systemStatisticsCard('Location Resolution', 'weather', [
      ['Status', 'services-location-status'],
      ['Durable location available', 'services-location-resolved'],
      ['Resolution attempts', 'services-location-attempts'],
      ['Successful resolutions', 'services-location-successes'],
      ['Failed resolutions', 'services-location-failures'],
      ['Discarded resolutions', 'services-location-discards'],
      ['Last resolution duration', 'services-location-last-duration']
    ]),
    systemStatisticsCard('Operation Scheduler', 'system', [
      ['Active operation', 'services-scheduler-active'],
      ['Pending operations', 'services-scheduler-pending'],
      ['Completed leases', 'services-scheduler-completed'],
      ['Deferred intents', 'services-scheduler-deferred'],
      ['Cancelled intents', 'services-scheduler-cancelled'],
      ['Average wait duration', 'services-scheduler-average-wait'],
      ['Maximum wait duration', 'services-scheduler-max-wait'],
      ['Average hold duration', 'services-scheduler-average-hold'],
      ['Maximum hold duration', 'services-scheduler-max-hold']
    ]),
    systemStatisticsCard('HTTP / REST', 'system', [
      ['Total requests', 'services-http-total'],
      ['REST requests', 'services-http-rest'],
      ['Web asset requests', 'services-http-assets'],
      ['Client error responses (4xx)', 'services-http-client-errors'],
      ['Server error responses (5xx)', 'services-http-server-errors'],
      ['Scheduler-busy responses', 'services-http-scheduler-busy'],
      ['Authentication failures', 'services-http-auth-failures'],
      ['Last request duration', 'services-http-last-duration'],
      ['Average request duration', 'services-http-average-duration'],
      ['Maximum request duration', 'services-http-max-duration']
    ])
  );
}

function addWifiAssociationRows() {
  const metrics = document.querySelector('[data-value="network-hostname"]')?.closest('dl');
  if (!metrics) return;
  for (const [label, key] of [
    ['Channel', 'network-channel'],
    ['Connection duration', 'network-duration'],
    ['Successful connections', 'network-successful-connections'],
    ['Reconnects', 'network-reconnects'],
    ['Disconnections', 'network-disconnections'],
    ['Last disconnection reason', 'network-last-disconnection-reason']
  ]) {
    const row = element('div');
    row.append(element('dt', label), element('dd', '—', { 'data-value': key }));
    metrics.append(row);
  }
  metrics.after(element('p', 'Connection statistics since firmware startup.'));
}

function addWifiStatusIcon() {
  const metrics = document.querySelector('[data-value="network-hostname"]')?.closest('dl');
  const status = metrics?.querySelector('[data-value="wifi"]');
  const reading = status?.closest('dd');
  if (!reading || reading.querySelector('[data-status-icon="wifi"]')) return;

  if (status === reading) {
    const text = element('span', status.textContent, { 'data-value': 'wifi' });
    status.removeAttribute('data-value');
    reading.replaceChildren(text);
  }

  const svgNamespace = 'http://www.w3.org/2000/svg';
  const icon = document.createElementNS(svgNamespace, 'svg');
  icon.setAttribute('class', 'icon status-icon');
  icon.setAttribute('aria-hidden', 'true');
  const glyph = document.createElementNS(svgNamespace, 'use');
  glyph.setAttribute('data-status-icon', 'wifi');
  glyph.setAttribute('href', '#icon-unavailable');
  icon.append(glyph);
  reading.classList.add('status-reading');
  reading.append(icon);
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

function control(parent, title, value, options, helper = '') {
  const field = element('label', '', { class: 'edit-field' });
  const sliderOptions = options?.slider;
  if (sliderOptions) field.classList.add('edit-slider');
  if (title) field.append(element('span', title));
  const select = Array.isArray(options);
  const input = element(select ? 'select' : 'input', '', select ? {} : sliderOptions ?? options);
  if (select) {
    for (const item of options) {
      const [id, name] = Array.isArray(item) ? item : [item, item === 'auto' ? 'Automatic' : label(item)];
      input.append(element('option', name, { value: id }));
    }
  }
  if (input.type === 'checkbox') input.checked = value;
  else input.value = input.hasAttribute('data-seconds') ? value / 1000 : value ?? '';
  field.append(input);
  if (sliderOptions) {
    const { format, minLabel, maxLabel, preserveOffStep } = options;
    const readout = element('span', '', { class: 'slider-value', 'aria-hidden': 'true' });
    const endpoints = element('small', '', { class: 'slider-endpoints', 'aria-hidden': 'true' });
    endpoints.append(element('span', minLabel), element('span', maxLabel));
    field.insertBefore(readout, input);
    field.append(endpoints);
    // Native range inputs clamp or round values on assignment.
    if (typeof value !== 'number' || input.valueAsNumber !== value) {
      inputDraftReaders.set(input, () => value);
      if (!(preserveOffStep && Number.isInteger(value) && value >= sliderOptions.min && value <= sliderOptions.max))
        input.setCustomValidity('Choose a valid slider value.');
    }
    const updateReadout = () => {
      if (!input.validity.valid) {
        readout.textContent = 'Invalid value';
        input.removeAttribute('aria-valuetext');
        return;
      }
      readout.textContent = format(inputDraftReaders.get(input)?.() ?? input.valueAsNumber);
      input.setAttribute('aria-valuetext', readout.textContent);
    };
    input.addEventListener('input', () => {
      inputDraftReaders.delete(input);
      input.setCustomValidity('');
      updateReadout();
    });
    updateReadout();
  }
  const seconds = input.hasAttribute('data-seconds');
  const hint = helper || (seconds ? Number(input.dataset.max) === uint32
    ? (Number(input.dataset.min) ? 'Minimum ' + input.dataset.min / 1000 + ' s. ' : '') + 'Up to 3 decimals'
    : input.dataset.min / 1000 + '–' + input.dataset.max / 1000 + ' s'
    : input.type === 'number' ? (Number(input.max) >= 65535 ? 'Minimum ' + input.min : input.min + '–' + input.max) :
      input.maxLength > 0 ? 'Up to ' + input.maxLength + ' characters' : '');
  if (title) input.setAttribute('aria-label', title);
  if (hint) {
    const id = 'field-help-' + ++errorId;
    field.append(element('small', hint, { id }));
    input.setAttribute('aria-describedby', id);
  }
  if (seconds) {
    const validate = () => {
      const ms = milliseconds(input.value);
      const min = Number(input.dataset.min), max = Number(input.dataset.max);
      input.setCustomValidity(Number.isNaN(ms) ? 'Enter seconds with up to three decimal places.' :
        ms < min ? 'Enter at least ' + min / 1000 + ' s.' :
        ms > max ? 'Enter no more than ' + max / 1000 + ' s.' : '');
    };
    input.addEventListener('input', validate);
    validate();
  }
  parent.append(field);
  return input;
}

function milliseconds(value) {
  const match = /^(\d*)(?:\.(\d{1,3}))?$/.exec(value);
  if (!match || !(match[1] || match[2])) return NaN;
  const ms = Number(match[1]) * 1000 + Number((match[2] || '').padEnd(3, '0'));
  return Number.isSafeInteger(ms) ? ms : NaN;
}

function inputValue(input) {
  if (input.hasAttribute?.('data-seconds')) return milliseconds(input.value);
  if (input.type === 'number' || input.type === 'range') return input.validity.valid ? input.valueAsNumber : NaN;
  return input.type === 'checkbox' ? input.checked : input.value;
}

const inputPresentations = new WeakMap();
const inputDraftReaders = new WeakMap();

function displayedInput(input) {
  return [input.value, input.checked, input.validity.badInput];
}

function inputDraft(input) {
  const displayed = displayedInput(input);
  const presentation = inputPresentations.get(input);
  if (presentation && same(displayed, presentation.displayed)) return presentation;
  return { raw: displayed };
}

function presentInputValue(input, value, { from, to, update, baseline } = {}) {
  const draft = inputDraft(input);
  const invalid = update && !input.validity.valid;
  const message = input.validationMessage;
  update?.();
  if (invalid || Number.isNaN(value)) {
    if (invalid && input.validity.valid) {
      input.setCustomValidity(message || 'Correct this value for the selected format.');
      input.addEventListener('input', () => input.setCustomValidity(''), { once: true });
    }
    return;
  }
  const variants = draft.variants ?? new Map();
  // Keep the user's spelling available when returning to a prior presentation.
  if (from !== undefined) variants.set(from, input.value);
  input.value = variants.get(to) ?? value;
  inputPresentations.set(input, {
    displayed: displayedInput(input), raw: baseline ?? draft.raw, variants
  });
}

function colorControl(parent, title, value, path) {
  const box = element('fieldset', '', { class: 'rgbw' });
  if (path) box.dataset.draftPath = path;
  parent.append(box);
  box.append(element('legend', title));
  const text = control(box, 'Name or #RRGGBBWW', value, { list: 'color-names' });
  const rgb = control(box, 'RGB', '#000000', { type: 'color' });
  const white = control(box, 'White channel', 0, range(0, 255));
  function sync() {
    const hex = colorHex(text.value);
    text.setCustomValidity(hex ? '' : 'Use a name or #RRGGBBWW.');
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
const slider = (min, max, step = 1, {
  format = String, minLabel = format(min), maxLabel = format(max), preserveOffStep = false
} = {}) => ({
  slider: { type: 'range', min, max, step }, format, minLabel, maxLabel, preserveOffStep
});
const seconds = (min = 0, max = uint32) => ({
  inputmode: 'decimal', required: '', 'data-seconds': '', 'data-min': min, 'data-max': max
});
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
      editor.readers.set(path, colorControl(grid, title, value, path));
    } else {
      const input = control(grid, title, value, options);
      if (!input.readOnly) {
        input.dataset.draftPath = path;
        editor.readers.set(path, () => {
          const readDraft = inputDraftReaders.get(input);
          if (readDraft) return readDraft();
          return typeof value === 'boolean' && Array.isArray(options)
            ? input.value === 'true' : inputValue(input);
        });
      }
    }
  }
  return grid;
}

function appearance(editor, parent, prefix) {
  const box = group(parent, 'Appearance and scrolling', true);
  if (prefix.startsWith('display.views.')) {
    individualAppearance(editor, box, prefix + '.appearance', 'foreground');
    individualAppearance(editor, box, prefix + '.appearance', 'background');
  } else {
    fields(editor, box, prefix + '.appearance', [
      ['foregroundColor', 'Foreground color', 'color'], ['backgroundColor', 'Background color', 'color'],
      ['foregroundBrightness', 'Foreground brightness', range(0, 255)],
      ['backgroundBrightness', 'Background brightness', range(0, 255)]
    ]);
  }
  fields(editor, box, prefix + '.appearance', [
    ['alignment', 'Alignment', ['left', 'center', 'right']], ['overflow', 'Overflow', ['clip', 'scroll']],
    ['scrollMode', 'Scroll mode', ['once', 'loop', 'bounce']], ['scrollSpeed', 'Speed (px/s)', range(1, 65535)],
    ['scrollStartDelayMs', 'Start delay (s)', seconds()], ['scrollEndDelayMs', 'End delay (s)', seconds()],
    ['scrollGapPixels', 'Gap (px)', range(0, 65535)]
  ]);
}

function appearancePaintFields(editor, parent, prefix, layer, global = false) {
  return fields(editor, parent, layer === 'background' ? prefix + '.solid' : prefix, [
    ['color', layer === 'background' ? 'Solid color' : global ? 'Color' : 'Foreground color', 'color'],
    ['brightness', global ? 'Brightness' : layer === 'background' ? 'Solid brightness' : 'Foreground brightness', range(0, 255)]
  ]);
}

function backgroundEffects() {
  const items = snapshots.system?.data.backgroundEffects;
  return Array.isArray(items) ? items.filter(item =>
    typeof item?.id === 'string' && typeof item.name === 'string') : [];
}

function backgroundFields(editor, parent, prefix, global = false) {
  const typeRow = fields(editor, parent, prefix, [['type', 'Background type', ['solid', 'animated']]]);
  const type = typeRow.querySelector('select');
  const solid = element('fieldset');
  const animation = element('fieldset', '', { class: 'animation-fields' });
  parent.append(solid, animation);
  const solidFields = appearancePaintFields(editor, solid, prefix, 'background', global);

  const path = prefix + '.animation';
  const current = at(editor.base.body, path + '.effect');
  const animationFields = fields(editor, animation, path, [
    ['effect', 'Effect', [[current, current]]],
    ['primaryColor', 'Primary colour', 'color'], ['secondaryColor', 'Secondary colour', 'color'],
    ['brightness', 'Brightness', range(0, 255)], ['speed', 'Speed', range(1, 100)]
  ]);
  const effects = animationFields.querySelector('select');
  let solidBrightness, animatedBrightness;
  if (global) {
    typeRow.classList.add('split-grid');
    solidBrightness = element('fieldset');
    animatedBrightness = element('fieldset');
    const [effect, , , brightness, speed] = animationFields.children;
    solidBrightness.append(solidFields.lastElementChild);
    animatedBrightness.append(brightness);
    typeRow.append(solidBrightness, animatedBrightness);

    const effectRow = element('div', '', { class: 'edit-grid split-grid' });
    effectRow.append(effect, speed);
    animation.prepend(effectRow);
    animation.classList.remove('animation-fields');
  }
  let previous;
  editor.appearanceUpdates.push(() => {
    const animated = type.value === 'animated';
    solid.hidden = solid.disabled = animated;
    animation.hidden = animation.disabled = !animated;
    if (global) {
      solidBrightness.hidden = solidBrightness.disabled = animated;
      animatedBrightness.hidden = animatedBrightness.disabled = !animated;
    }
    const options = backgroundEffects();
    if (!options.length || same(options, previous)) return;
    const selected = effects.value;
    effects.replaceChildren(...options.map(effect => element('option', effect.name, { value: effect.id })));
    if (selected && !options.some(effect => effect.id === selected))
      effects.append(element('option', selected, { value: selected }));
    effects.value = selected;
    previous = options;
  });
}

function globalAppearanceFields(editor, parent) {
  for (const layer of ['foreground', 'background']) {
    const box = group(parent, 'Global ' + layer);
    const prefix = 'display.appearance.' + layer;
    fields(editor, box, prefix, [['enabled', 'Enabled', toggle]]);
    if (layer === 'background') backgroundFields(editor, box, prefix, true);
    else appearancePaintFields(editor, box, prefix, layer, true);
  }
}

function appearanceSource(master, local) {
  return { inherited: master || local, locked: master };
}

function temperatureForegroundFields(editor, parent, path) {
  const mode = fields(editor, parent, path, [
    ['foregroundMode', 'Colour mode', [['fixed', 'Fixed'], ['temperature', 'Temperature-dependent']]]
  ]).querySelector('select');
  const gradient = group(parent, 'Temperature gradient');
  gradient.dataset.conditionalEditorInputs = '';
  const unitPath = 'display.temperatureUnit';
  let unit = at(editor.base.body, unitPath);
  const fahrenheit = () => unit === 'fahrenheit';
  const displayValue = celsius => Math.round((fahrenheit() ? celsius * 1.8 + 32 : celsius) * 10) / 10;
  const canonical = value => Math.round((fahrenheit() ? (value - 32) / 1.8 : value) * 10) / 10;
  const anchorPath = path + '.temperatureGradient';
  gradient.dataset.draftPath = anchorPath;
  const active = () => mode.value === 'temperature' && !parent.disabled;
  const updateVisibility = () => { gradient.hidden = mode.value !== 'temperature'; };
  mode.addEventListener('input', updateVisibility);
  updateVisibility();
  editor.readerActivation.set(anchorPath, active);
  const rows = at(editor.base.body, anchorPath).map((anchor, index) => {
    const row = element('div', '', { class: 'edit-grid' });
    gradient.append(row);
    const input = control(row, 'Anchor ' + (index + 1) + ' temperature', displayValue(anchor.thresholdCelsius),
      range(displayValue(-100), displayValue(150), .1));
    inputDraftReaders.set(input, () => canonical(input.valueAsNumber));
    const readColor = colorControl(row, 'Anchor ' + (index + 1) + ' colour', anchor.color);
    return { input, readColor };
  });
  const unitLabel = element('p');
  gradient.prepend(unitLabel);
  const error = element('p', '', { class: 'field-error', role: 'status' });
  gradient.append(error);
  editor.groupErrors.set(anchorPath, error);
  const readAnchors = () => rows.map(({ input, readColor }) => ({
    thresholdCelsius: canonical(input.valueAsNumber), color: readColor()
  }));
  editor.readers.set(anchorPath, readAnchors);
  editor.appearanceUpdates.push(() => {
    const next = editor.readers.get(unitPath)();
    if (next !== unit) {
      const temperatures = readAnchors();
      const previous = unit;
      unit = next;
      rows.forEach(({ input }, i) => {
        presentInputValue(input, displayValue(temperatures[i].thresholdCelsius), {
          from: previous, to: next,
          update: () => {
            input.min = displayValue(-100);
            input.max = displayValue(150);
          }
        });
        document.getElementById(input.getAttribute('aria-describedby')).textContent = input.min + '–' + input.max;
      });
    }
    unitLabel.textContent = fahrenheit() ? 'Temperatures in °F' : 'Temperatures in °C';
  });
}

function individualAppearance(editor, parent, prefix, layer) {
  const box = group(parent, label(layer));
  const localPath = prefix + '.' + layer;
  const globalPath = 'display.appearance.' + layer;
  const inherit = fields(editor, box, localPath, [['global', 'Global', toggle]]).querySelector('input');
  const local = element('fieldset');
  const effective = element('div');
  const status = element('p');
  const metrics = element('dl', '', { class: 'metrics' });
  const paint = globalPath + (layer === 'background' ? '.solid' : '');
  const displayName = value => typeof value === 'string' && /^[a-z]+$/i.test(value)
    ? label(value.toLowerCase()) : value;
  const rows = [
    ...(layer === 'background' ? [['Type', globalPath + '.type', displayName]] : []),
    ['Colour', paint + '.color', displayName],
    ['Brightness', paint + '.brightness'],
    ...(layer === 'background' ? [
      ['Effect', globalPath + '.animation.effect', id => backgroundEffects().find(effect => effect.id === id)?.name ?? id],
      ['Primary colour', globalPath + '.animation.primaryColor', displayName],
      ['Secondary colour', globalPath + '.animation.secondaryColor', displayName],
      ['Brightness', globalPath + '.animation.brightness'],
      ['Speed', globalPath + '.animation.speed']
    ] : [])
  ].map(([name, path, format = value => value]) => {
    const row = element('div');
    const output = element('dd');
    row.append(element('dt', name), output);
    metrics.append(row);
    return { path, format, output, row };
  });
  effective.append(status, metrics);
  const globalSettings = button('Global Appearance settings', () => {
    editor.content.querySelector('.display-sections button[value="appearance"]').click();
    editor.content.querySelector('[data-global-appearance]').querySelector('input').focus();
  });
  box.append(local, effective, globalSettings);
  if (layer === 'background') backgroundFields(editor, local, localPath);
  else {
    appearancePaintFields(editor, local, localPath, layer);
    const viewPath = prefix.slice(0, -'.appearance'.length);
    if (at(editor.base.body, viewPath)?.temperatureGradient)
      temperatureForegroundFields(editor, local, viewPath);
  }
  editor.appearanceUpdates.push(() => {
    const read = path => editor.readers.get(path)();
    const { inherited, locked } = appearanceSource(read(globalPath + '.enabled'), inherit.checked);
    inherit.disabled = locked;
    local.disabled = local.hidden = inherited;
    effective.hidden = globalSettings.hidden = !inherited;
    if (inherited) {
      const next = locked ? 'Global override active' : 'Using global settings';
      if (status.textContent !== next) status.textContent = next;
      const animated = layer === 'background' && read(globalPath + '.type') === 'animated';
      for (const { path, format, output, row } of rows) {
        row.hidden = layer === 'background' && !path.endsWith('.type') &&
          animated !== path.includes('.animation.');
        if (row.hidden) continue;
        const value = format(read(path));
        const text = value === '' || Number.isNaN(value) ? '\u2014' : String(value);
        if (output.textContent !== text) output.textContent = text;
      }
    }
  });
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

function groupError(editor, key, container) {
  const error = element('p', '', { class: 'field-error', role: 'status' });
  container.append(error);
  editor.groupErrors.set(key, error);
}

function arrayEditor(editor, parent, curve) {
  const path = curve ? 'display.brightness.curve' : 'display.sequence';
  const box = group(parent, curve ? 'Automatic brightness curve' : 'Display sequence');
  box.dataset.draftPath = path;
  const table = element(curve ? 'table' : 'ol', '', { class: 'edit-array' });
  const body = curve ? element('tbody') : table;
  const info = element('p', '', { role: 'status' });
  const canvas = curve && element('canvas', '', {
    width: 440, height: 145, role: 'img', 'aria-label': 'Automatic brightness curve, logarithmic lux axis'
  });
  let rows = structuredClone(at(editor.base.body, path));
  const sequenceViews = curve ? [] : configuredViews(editor.base.body.schemaVersion);
  if (curve) {
    const header = element('tr');
    for (const title of ['Illumination (lx)', 'Brightness (%)', 'Actions'])
      header.append(element('th', title, { scope: 'col' }));
    const head = element('thead');
    head.append(header);
    table.append(head, body);
  }
  const limit = curve ? 16 : 34;
  const minimum = curve ? 2 : 1;
  const add = button(curve ? 'Add point' : 'Add entry', () => {
    const last = rows.at(-1);
    rows.push(curve ? { lux: Math.min(3.4028235e38, last.lux * 2 + 1), brightnessPercent: last.brightnessPercent }
      : { id: 'time', durationMs: 3000 });
    draw(rows.length - 1);
    validateEditor(editor, pagePatch(editor), true);
    renderEditors(snapshots.config?.data);
  });
  box.append(element('p', curve ? '2–16 points. Lux must increase; brightness must not decrease.'
    : '1–34 rows. Automatic views need positive duration. Zero allows manual selection.'), table, add, info);
  if (canvas) box.append(canvas);
  groupError(editor, curve ? 'curve' : 'sequence', box);
  editor.readers.set(path, () => rows);
  const update = () => {
    if (curve) {
      plotCurve(canvas, rows);
    } else {
      const total = rows.reduce((sum, row) => sum + row.durationMs, 0);
      info.textContent = Number.isFinite(total) ?
        'Total ' + total / 1000 + ' s configured.' : '';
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
        : control(cells[0], 'View', row.id, sequenceViews);
      const second = control(cells[1], curve ? '' : 'Duration (s)', curve ? row.brightnessPercent : row.durationMs,
        curve ? range(0, 100) : seconds());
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
        validateEditor(editor, pagePatch(editor), true);
        renderEditors(snapshots.config?.data);
      }, 'Remove ' + (curve ? 'point ' : 'entry ') + n);
      remove.disabled = rows.length <= minimum;
      if (!curve) for (const [name, offset] of [['Up', -1], ['Down', 1]]) {
        const next = index + offset;
        const move = button(name, () => {
          [rows[index], rows[next]] = [rows[next], rows[index]];
          draw(next);
          validateEditor(editor, pagePatch(editor), true);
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

function sections(parent, title, choices, selected, onSelect, navigation = false) {
  const panels = new Map(choices.map(([id]) => [id, element('div')]));
  const current = panels.has(selected) ? selected : choices[0][0];
  const nav = navigation && element('nav', '', { class: 'display-sections', 'aria-label': title });
  const show = value => {
    for (const [id, panel] of panels) panel.hidden = id !== value;
    for (const node of nav?.children || []) node.setAttribute('aria-pressed', node.value === value);
    onSelect(value);
  };
  if (nav) {
    for (const [id, name] of choices) {
      const node = button(name, () => show(id));
      node.value = id;
      nav.append(node);
    }
    parent.append(nav);
  } else {
    const selector = control(parent, title, current, choices);
    selector.addEventListener('change', () => show(selector.value));
  }
  parent.append(...panels.values());
  show(current);
  return panels;
}

function auxFields(editor, parent) {
  const { aux, schemaVersion } = editor.base.body;
  if (schemaVersion < 23 || !aux) return;

  const box = group(parent, 'AUX Button');
  const actionOptions = [...auxActions];
  const viewOptions = [['', 'Choose a view'], ...auxViews];
  for (const [id, title] of auxGestures) {
    const grid = element('div', '', { class: 'edit-grid split-grid' });
    box.append(grid);
    const assignment = aux[id];
    const action = control(grid, title, assignment.action, actionOptions);
    const view = control(grid, title + ' target view', assignment.viewId, viewOptions);
    view.required = true;
    const updateView = () => {
      const selectsView = action.value === 'selectView';
      view.parentElement.hidden = view.disabled = !selectsView;
      if (!selectsView) view.value = '';
    };
    action.addEventListener('input', updateView);
    updateView();
    editor.readers.set('aux.' + id, () => ({
      ...assignment, action: action.value, viewId: action.value === 'selectView' ? view.value : ''
    }));
  }
}

function displayFields(editor, parent) {
  const tabs = ['general', 'brightness', 'appearance', 'sequence', 'views', 'overlays'];
  editor.appearanceUpdates = [];
  const panels = sections(parent, 'Display section', tabs.map(id => [id, label(id)]),
    editor.tab, id => {
      if (id === editor.tab) return;
      editor.tab = id;
      if (pageId !== 'display') return;
      if (pollsDisplay(id)) {
        if (activeRequest !== 'display') urgent.add('display');
      } else {
        urgent.delete('display');
        manualRefresh.delete('display');
      }
      schedule();
    }, true);
  const appearancePanel = panels.get('appearance');
  appearancePanel.dataset.globalAppearance = '';
  globalAppearanceFields(editor, appearancePanel);
  const general = panels.get('general');
  const regional = group(general, 'Regional preferences');
  fields(editor, regional, 'display', [
    ['use24HourFormat', 'Time format', [['true', '24-hour'], ['false', '12-hour']]],
    ['dateFormat', 'Date format', [['dayMonth', 'Day / Month'], ['monthDay', 'Month / Day']]],
    ['temperatureUnit', 'Temperature unit', [['celsius', 'Celsius (°C)'], ['fahrenheit', 'Fahrenheit (°F)']]],
    ['pressureUnit', 'Pressure unit', [['hPa', 'hPa'], ['inHg', 'inHg']]]
  ]);
  const behavior = fields(editor, group(general, 'Display behavior'), 'display', [
    ['manualViewTimeoutMs', 'Manual view timeout (s)', seconds(1)]
  ]);
  const enabled = editor.displayEnabled = control(behavior, 'Display enabled', false,
    { ...toggle, 'data-runtime-control': '', disabled: '' }, 'Applies immediately');
  behavior.prepend(enabled.parentElement);
  enabled.onchange = () => {
    if (!enabled.disabled)
      void sendDisplayCommand('display/navigation', { enabled: enabled.checked });
  };
  auxFields(editor, general);
  const brightness = group(panels.get('brightness'), 'Global brightness');
  brightness.classList.add('global-brightness');
  const modePath = 'display.brightness.mode';
  const automatic = control(brightness, 'Automatic brightness', at(editor.base.body, modePath) === 'automatic', toggle);
  automatic.dataset.draftPath = modePath;
  const readMode = () => automatic.checked ? 'automatic' : 'manual';
  editor.readers.set(modePath, readMode);
  inputDraftReaders.set(automatic, readMode);
  const sliders = fields(editor, brightness, 'display.brightness', [
    ['manualPercent', 'Manual brightness (%)', slider(5, 100, 5, {
      format: value => value + '%', minLabel: '5%', maxLabel: '100%', preserveOffStep: true
    })],
    ['gammaTenths', 'Gamma correction', slider(10, 30, 1, {
      format: value => value === 10 ? 'Off (1.0)' : (value / 10).toFixed(1),
      minLabel: '1.0 (Off)', maxLabel: '3.0'
    })]
  ]);
  sliders.classList.add('brightness-sliders');
  const manual = sliders.querySelector('[data-draft-path="display.brightness.manualPercent"]');
  const updateManual = () => { manual.disabled = automatic.checked; };
  automatic.addEventListener('input', updateManual);
  updateManual();
  const correction = at(editor.base.body, 'display.brightness.automaticCorrectionPercent');
  brightness.append(element('p', 'Automatic correction: ' + correction + '% (read-only)'));
  editor.effective = element('p');
  brightness.append(editor.effective);
  arrayEditor(editor, panels.get('brightness'), true);
  arrayEditor(editor, panels.get('sequence'), false);
  const normalViews = configuredViews(editor.base.body.schemaVersion);
  const viewOptions = normalViews.filter(([id]) => id !== 'text');
  viewOptions.push(['text', viewNames.get('text')]);
  const views = sections(panels.get('views'), 'View editor', viewOptions,
    editor.view, id => { editor.view = id; });
  const specifics = {
    time: [['blinkColon', 'Blink colon', toggle]],
    date: [], humidity: [], pressure: [],
    indoor: [['showIcon', 'Show icon', toggle]],
    outdoor: [['showIcon', 'Show icon', toggle]],
    text: [['text', 'Text', line(maxViewTextBytes)]],
    copyright: editor.base.body.schemaVersion >= 24
      ? [['text', 'Text', { ...line(maxViewTextBytes), readonly: '' }]] : []
  };
  for (const [id, name] of normalViews) {
    const prefix = 'display.views.' + id;
    const view = group(views.get(id), name);
    fields(editor, view, prefix, [['mode', 'View mode', modes], ...specifics[id]]);
    const duration = group(view, 'Duration policy', true);
    fields(editor, duration, prefix, [
      ['durationPolicy', 'Policy', ['timed', 'content', 'extended']],
      ['minimumDurationMs', 'Minimum duration (s)', seconds()],
      ['maximumDurationMs', 'Maximum duration (s)', seconds(1)]
    ]);
    groupError(editor, id, duration);
    appearance(editor, view, prefix);
  }
  const overlays = sections(panels.get('overlays'), 'Overlay editor',
    [['brightness', 'Brightness'], ['settings', 'Settings']], editor.overlay, id => { editor.overlay = id; });
  for (const id of ['brightness', 'settings']) {
    const box = group(overlays.get(id), label(id) + ' overlay');
    const prefix = 'display.overlays.' + id;
    fields(editor, box, prefix, id === 'brightness'
      ? [['durationMs', 'Duration (s)', seconds(1)]]
      : [['inactivityTimeoutMs', 'Inactivity timeout (s)', seconds(1)],
        ['editingForegroundColor', 'Editing foreground color', 'color']]);
    appearance(editor, box, prefix);
  }
}

function enabledGroup(editor, parent, title, prefix) {
  const box = group(parent, title);
  const heading = element('div', '', { class: 'edit-heading' });
  heading.append(box.firstElementChild);
  fields(editor, heading, prefix, [['enabled', 'Enabled', toggle]]);
  box.append(heading);
  return box;
}

function sensorFields(editor, parent) {
  for (const [id, title] of [['ambientLight', 'Ambient light'], ['presence', 'Presence'],
    ['temperature', 'Indoor temperature']]) {
    const box = enabledGroup(editor, parent, title, 'sensors.' + id);
    if (id === 'presence') fields(editor, box, 'sensors.presence', [
      ['inactivityTimeoutMs', 'Inactivity timeout (s)', seconds(30000, 1800000)],
      ['inactiveMode', 'Inactive mode', ['dimmed', 'off']],
      ['dimBrightnessPercent', 'Dim brightness (%)', range(5, 100)]
    ]);
  }
}

const timezones = [
  ['HST10', '-10:00 Hawaii (Honolulu)'],
  ['PST8PDT,M3.2.0,M11.1.0', '-08:00 Pacific (Los Angeles, DST)'],
  ['MST7', '-07:00 Mountain (Phoenix, no DST)'],
  ['MST7MDT,M3.2.0,M11.1.0', '-07:00 Mountain (Denver, DST)'],
  ['CST6CDT,M3.2.0,M11.1.0', '-06:00 Central (Chicago, DST)'],
  ['EST5EDT,M3.2.0,M11.1.0', '-05:00 Eastern (New York, DST)'],
  ['NST3:30NDT,M3.2.0,M11.1.0', "-03:30 Newfoundland (St. John's, DST)"],
  ['BRT3', '-03:00 Brasilia (Sao Paulo)'],
  ['UTC0', '+00:00 UTC'],
  ['GMT0BST,M3.5.0/1,M10.5.0', '+00:00 United Kingdom (London, DST)'],
  ['CET-1CEST,M3.5.0,M10.5.0/3', '+01:00 Central Europe (Berlin, DST)'],
  ['SAST-2', '+02:00 South Africa (Johannesburg)'],
  ['EET-2EEST,M3.5.0/3,M10.5.0/4', '+02:00 Eastern Europe (Athens, DST)'],
  ['TRT-3', '+03:00 Turkey (Istanbul)'],
  ['GST-4', '+04:00 Gulf (Dubai)'],
  ['IST-5:30', '+05:30 India (Kolkata)'],
  ['NPT-5:45', '+05:45 Nepal (Kathmandu)'],
  ['ICT-7', '+07:00 Indochina (Bangkok)'],
  ['CST-8', '+08:00 China (Beijing)'],
  ['JST-9', '+09:00 Japan (Tokyo)'],
  ['ACST-9:30ACDT,M10.1.0,M4.1.0/3', '+09:30 Central Australia (Adelaide, DST)'],
  ['AEST-10', '+10:00 Eastern Australia (Brisbane, no DST)'],
  ['AEST-10AEDT,M10.1.0,M4.1.0/3', '+10:00 Eastern Australia (Sydney, DST)'],
  ['NZST-12NZDT,M9.5.0,M4.1.0/3', '+12:00 New Zealand (Auckland, DST)']
];

function clockFields(editor, parent) {
  const date = group(parent, 'Date and time');
  const path = 'services.dateTime.timezone';
  const tz = at(editor.base.body, path);
  let preset = timezones.some(([value]) => value === tz) ? tz : '';
  const zone = fields(editor, date, 'services.dateTime', [['syncIntervalMs', 'Sync interval (s)', seconds(15000)]]);
  zone.classList.add('split-grid');
  const choice = control(zone, 'Timezone (standard UTC offset)', preset || 'custom',
    [['custom', 'Custom POSIX timezone'], ...timezones]);
  zone.prepend(choice.parentElement);
  const custom = control(zone, 'POSIX timezone expression', tz, { ...line(127), required: '' });
  custom.dataset.draftPath = path;
  function showCustom() {
    const active = choice.value === 'custom';
    if (active && preset) presentInputValue(custom, preset, { baseline: editor.rawBaseline?.get(path)?.[0]?.raw });
    preset = active ? '' : choice.value;
    custom.parentElement.hidden = custom.disabled = !active;
  }
  choice.addEventListener('input', showCustom);
  showCustom();
  editor.readers.set(path, () => preset || custom.value);
  const ntp = 'services.dateTime.ntpServers';
  const grid = element('div', '', { class: 'edit-grid' });
  grid.dataset.draftPath = ntp;
  date.append(grid);
  const slots = at(editor.base.body, ntp);
  const servers = Array.from({ length: 3 }, (_, i) => control(grid, 'NTP server ' + (i + 1),
    slots[i], i === 0 ? { ...line(253), required: '' } : line(253)));
  editor.readers.set(ntp, () => servers.map(input => input.value));
  const location = group(parent, 'Location');
  fields(editor, location, 'device.location', [
    ['countryCode', 'Country code (uppercase ISO alpha-2)', { maxlength: 2, pattern: '[A-Z]{2}' }],
    ['searchTerm', 'City or postal code', line(63)]
  ]);
  location.append(element('p', 'City names are recommended. Postal code availability varies by country.'));
  groupError(editor, 'location', location);
  const weather = enabledGroup(editor, parent, 'Weather', 'services.weather');
  weather.id = 'clock-weather';
  weather.tabIndex = -1;
  fields(editor, weather, 'services.weather', [
    ['provider', 'Provider', [['openMeteo', 'Open-Meteo']]],
    ['updateIntervalMs', 'Update interval (s)', seconds(300000, 86400000)],
    ['retryIntervalMs', 'Retry interval (s)', seconds(30000, 86400000)],
    ['requestTimeoutMs', 'Request timeout (s)', seconds(1000, 30000)],
    ['staleTimeoutMs', 'Stale timeout (s)', seconds(300001, 172800000)]
  ]).classList.add('weather-grid');
  groupError(editor, 'weather', weather);
}

function pagePatch(editor) {
  const patch = {};
  for (const [path, read] of editor.readers) {
    if (editor.readerActivation.get(path)?.() === false) continue;
    const value = read();
    if (same(value, at(editor.base.body, path))) continue;
    const parts = path.split('.');
    const key = parts.pop();
    const object = parts.reduce((object, name) => object[name] ??= {}, patch);
    object[key] = value;
  }
  return patch;
}

function groupValidation(editor, patch) {
  const errors = {};
  const lookup = path => at(patch, path) ?? at(editor.base.body, path);
  const display = patch.display;
  if (display?.brightness?.curve && !validCurve(display.brightness.curve))
    errors.curve = 'Lux must increase and brightness must not decrease.';
  if (display?.sequence || display?.views) {
    let available = false;
    for (const [id, name] of configuredViews(editor.base.body.schemaVersion)) {
      const path = 'display.views.' + id;
      const gradientPath = path + '.temperatureGradient';
      const gradient = at(patch, gradientPath);
      if (gradient && (gradient.length !== 5 || gradient.some(({ thresholdCelsius }, index) =>
        !Number.isFinite(thresholdCelsius) || thresholdCelsius < -100 || thresholdCelsius > 150 ||
        (index > 0 && thresholdCelsius <= gradient[index - 1].thresholdCelsius))))
        errors[gradientPath] = 'Use five temperatures in strictly increasing order within the allowed range.';
      const mode = lookup(path + '.mode');
      available ||= mode !== 'off';
      if (id === 'text' && Object.hasOwn(display.views?.text ?? {}, 'text') &&
          !validViewText(display.views.text.text))
        errors[id] = 'Enter valid text using up to ' + maxViewTextBytes + ' UTF-8 bytes.';
      if (lookup(path + '.minimumDurationMs') > lookup(path + '.maximumDurationMs'))
        errors[id] = name + ': minimum duration exceeds maximum.';
      const rows = lookup('display.sequence').filter(row => row.id === id);
      if (mode === 'auto' && (display.sequence || rows.length) && !rows.some(row => row.durationMs > 0))
        errors.sequence ??= name + ': automatic mode requires a positive-duration sequence row.';
    }
    if (!available) errors.sequence = 'Keep one view available.';
  }
  if (patch.device?.location) {
    const term = lookup('device.location.searchTerm');
    if (!term.trim() || new TextEncoder().encode(term).length > 63)
      errors.location = 'Enter a city or postal code using up to 63 UTF-8 bytes.';
  }
  if (patch.services?.weather) {
    const update = lookup('services.weather.updateIntervalMs');
    if (lookup('services.weather.retryIntervalMs') > update ||
        lookup('services.weather.staleTimeoutMs') <= update)
      errors.weather = 'Retry must be at most the update interval. Stale timeout must exceed it.';
  }
  return errors;
}

let errorId = 0;
function showFieldError(input) {
  const message = input.validationMessage;
  const id = input.getAttribute('aria-errormessage');
  if (!id && !message) return;
  const error = id ? document.getElementById(id) : element('small', '', {
    id: 'field-error-' + ++errorId, class: 'field-error', role: 'status'
  });
  if (!id) {
    input.parentElement.append(error);
    input.setAttribute('aria-errormessage', error.id);
  }
  error.textContent = message;
  input.setAttribute('aria-invalid', Boolean(message));
}

function validateEditor(editor, patch, reveal = false) {
  const groups = groupValidation(editor, patch);
  for (const [key, node] of editor.groupErrors) {
    const next = reveal || node.textContent ? groups[key] || '' : '';
    if (node.textContent !== next) node.textContent = next;
  }
  return Boolean([...editor.content.querySelectorAll('input:invalid, select:invalid')].some(input =>
    !input.closest('[data-conditional-editor-inputs][hidden]')) ||
    Object.keys(groups).length);
}

function rawEditorValues(editor) {
  const values = new Map();
  for (const input of editor.content.querySelectorAll('input:not([readonly]):not([data-runtime-control]), textarea:not([readonly])')) {
    const path = input.closest('[data-draft-path]')?.dataset.draftPath;
    const disabledGroup = input.closest('fieldset[disabled]');
    // The editor fieldset is disabled temporarily during requests.
    const active = !input.disabled && (!disabledGroup || disabledGroup === editor.content) &&
      !input.closest('[data-conditional-editor-inputs][hidden]');
    if (!values.has(path)) values.set(path, []);
    values.get(path).push({
      active, raw: inputDraft(input).raw,
      value: inputDraftReaders.get(input)?.() ?? inputValue(input), valid: input.validity.valid
    });
  }
  return values;
}

function hasRawDraft(editor, baseline = editor.rawBaseline, current = rawEditorValues(editor)) {
  if (!baseline) return false;
  for (const [path, controls] of current) {
    const previous = baseline.get(path);
    if (controls.some(({ active, raw }, index) => active && (raw[2] || !same(raw, previous?.[index]?.raw))))
      return true;
  }
  return false;
}

function populate(editor, config) {
  const { content } = editor;
  const details = content.querySelectorAll('details'), y = scrollY;
  editor.base = config;
  editor.conflicts = [];
  editor.preservedDraft = false;
  editor.readers.clear();
  editor.readerActivation.clear();
  editor.groupErrors.clear();
  content.replaceChildren();
  editor.build(editor, content);
  editor.rawBaseline = rawEditorValues(editor);
  content.querySelectorAll('details').forEach((node, i) => {
    node.open = details[i]?.open ?? false;
  });
  scrollTo(0, y);
}

function dirty(editor) {
  return Boolean(editor.base && Object.keys(pagePatch(editor)).length);
}

function preserveDraftForReview(editor, config) {
  editor.base = config;
  editor.preservedDraft = true;
  editor.block = 'The form could not be refreshed without losing edits. Review the preserved draft, then discard or reload.';
}

function acknowledgeRawControls(baseline, path, controls, reference = baseline.get(path)) {
  if (!controls) return;
  const previous = baseline.get(path);
  baseline.set(path, controls.map((control, index) => {
    // Keep raw-only changes in controls whose normalized component was unchanged.
    return control.active && control.valid && !same(control.value, reference?.[index]?.value)
      ? control : previous?.[index];
  }));
}

function reconcileDraft(editor, config, submitted, submittedRaw) {
  const conflicts = [];
  const currentRaw = rawEditorValues(editor);
  const rawBaseline = new Map(editor.rawBaseline);
  let retained = false;
  let rebuild = !same(editor.base.body.schemaVersion, config.body.schemaVersion) ||
    (editor === editors.display && !same(at(editor.base.body, 'display.brightness.automaticCorrectionPercent'),
      at(config.body, 'display.brightness.automaticCorrectionPercent')));
  for (const [path, read] of editor.readers) {
    const server = at(config.body, path);
    const previous = at(editor.base.body, path);
    if (editor.readerActivation.get(path)?.() === false) {
      if (!same(previous, server)) rebuild = true;
      continue;
    }
    const sent = at(submitted, path);
    const current = read();
    const reference = sent === undefined ? previous : sent;
    const edited = !same(current, reference);
    const conflict = !same(current, server) && ((sent !== undefined || edited) && !same(reference, server) ||
      (!submitted && editor.conflicts.includes(path)));
    if (conflict) conflicts.push(path);
    if (sent !== undefined && same(sent, server))
      acknowledgeRawControls(rawBaseline, path, submittedRaw.get(path));
    if (same(current, server)) {
      if (edited) acknowledgeRawControls(rawBaseline, path, currentRaw.get(path),
        sent === undefined ? rawBaseline.get(path) : submittedRaw.get(path));
      continue;
    }
    if (edited || conflict) retained = true;
    else rebuild = true;
  }
  // Rebuilding can normalize raw input or remove readers that the draft still uses.
  if (rebuild && (retained || hasRawDraft(editor, rawBaseline, currentRaw))) {
    preserveDraftForReview(editor, config);
  } else if (rebuild) {
    if (!submitted && editor.content.contains(document.activeElement)) return;
    populate(editor, config);
  } else {
    editor.base = config;
    editor.rawBaseline = rawBaseline;
  }
  editor.conflicts = conflicts;
}

function observeConfig(config, edit, reloads = [], manual = false, sameBootRecovery = false) {
  const submitted = edit ? JSON.parse(edit.body) : null;
  if (adminRecovery) {
    const sameBoot = config.boot === adminRecovery.boot;
    if (sameBoot && (adminRecovery.resetPending || (!adminRecovery.failed && !sameBootRecovery))) return;
    if (!administration && !adminRecovery.failed)
      setOperationFeedback('system', sameBoot
        ? 'Configuration refreshed. The original operation may still execute.'
        : verifiedBootMessage(adminRecovery));
    if (!administration) setAdminStatus('');
    adminRecovery = null;
    reloads = reloads.concat(Object.values(editors).filter(editor =>
      !dirty(editor) && !hasRawDraft(editor) && !editor.preservedDraft));
  }
  for (const editor of Object.values(editors)) {
    if (olderConfig(config, editor.base) || olderConfig(config, editor.reloadFloor)) continue;
    const reload = reloads.includes(editor);
    const explicitReload = reload && editor.reload;
    const applied = edit && (edit.editor === editor || edit.editors?.includes(editor));
    const clean = !reload && !editor.block && !dirty(editor);
    if (manual && !edit && clean && editor.content?.contains(document.activeElement)) continue;
    if (!applied && !reload && editor.base?.boot === config.boot && editor.base.tag !== config.tag &&
        (!editor.block || editor.reconcileRevision)) {
      editor.block = '';
      editor.reconcileRevision = false;
      reconcileDraft(editor, config);
      continue;
    }
    if (edit && editor.block && !applied && !reload) continue;
    if (applied || reload || clean) {
      if (reload) {
        editor.reload = false;
        editor.reloadFloor = null;
        if (explicitReload) setOperationFeedback(editor.id, 'Configuration reloaded.');
      }
      editor.block = '';
      editor.reconcileRevision = false;
      if (applied && submitted) {
        reconcileDraft(editor, config, submitted, edit.rawAtSubmit.get(editor));
      } else if (reload || applied || !editor.base ||
          (editor === editors.display && editor.base.body.schemaVersion !== config.body.schemaVersion) ||
          [...editor.readers.keys(), 'display.brightness.automaticCorrectionPercent']
            .some(path => !same(at(editor.base.body, path), at(config.body, path)))) {
        if (!explicitReload && hasRawDraft(editor))
          preserveDraftForReview(editor, config);
        else populate(editor, config);
      } else {
        editor.base = config;
      }
      if (applied && !editor.conflicts.length && !editor.preservedDraft)
        setOperationFeedback(editor.id, 'Configuration accepted.');
      continue;
    }
    if (editor.base.tag !== config.tag && (!editor.block || editor.reconcileRevision)) {
      editor.reconcileRevision = false;
      editor.block = externalConfigChange;
      mutation = null;
    }
  }
}

const unknownMutation = 'The device did not confirm whether it applied the changes. Reload to check before applying again.';
const externalConfigChange = 'Configuration changed externally.';

function mutationFailed(edit, error) {
  const editor = edit.editor;
  if (error.status === 412) {
    for (const participant of edit.editors ?? [editor]) {
      participant.block = externalConfigChange;
      participant.reconcileRevision = true;
    }
    urgent.add('config');
  } else if (error.kind !== 'http' || error.detail?.code === 'outcome_unknown' ||
      (error.status >= 500 && !error.operationId && !schedulerBusy(error) &&
        !['busy', 'request_canceled', 'mutation_pending'].includes(error.detail?.code))) {
    for (const participant of edit.editors ?? [editor]) {
      participant.block = unknownMutation;
      participant.reconcileRevision = false;
    }
    urgent.add('config');
  } else if (!schedulerBusy(error))
    setOperationFeedback(editor.id, failureMessage(error, error.status === 422
      ? 'The device rejected the settings. Review your changes.'
      : 'Could not apply the configuration.'), 'error');
}

function configurationDrafts(reveal = false) {
  return Object.values(editors).map(editor => {
    const patch = editor.base ? pagePatch(editor) : {};
    return { editor, patch, changed: Object.keys(patch).length > 0,
      invalid: editor.base && validateEditor(editor, patch, reveal) };
  });
}

function configurationConflictReview(drafts, tag) {
  const fields = drafts.flatMap(({ editor, patch }) => (editor.conflicts ?? [])
    .filter(path => at(patch, path) !== undefined)
    .map(path => ({ path, draft: at(patch, path), device: at(editor.base.body, path) })));
  return { tag, fields };
}

function verifiedConfiguration(config) {
  return mode === 'connected' && !confirmingBoot && config && !errors.config &&
    !adminRecovery && (!administration || administration.action === 'password');
}

function renderEditors(config) {
  editors.display.appearanceUpdates?.forEach(update => update());
  const display = editors.display.effective;
  if (display) {
    const output = snapshots.display?.data.outputBrightness;
    const value = isCount(output) ? 'Effective output: ' + output + '/255' +
      (mode === 'connected' && !confirmingBoot && !errors.display ? '' : ' (last known)') : 'Output unavailable';
    if (display.textContent !== value) display.textContent = value;
  }
  const drafts = configurationDrafts();
  const pending = drafts.filter(draft => draft.changed);
  const block = pending.find(({ editor }) => editor.block)?.editor.block;
  const stale = config && pending.some(({ editor }) => editor.base.tag !== config.tag);
  const invalid = pending.some(draft => draft.invalid);
  const busy = Boolean(mutation || deferredReconciliation || administration || adminRecovery || wifiJob ||
    drafts.some(({ editor }) => editor.reload));
  const verified = verifiedConfiguration(config);
  const persistenceWarning = { pending: 'Accepted, awaiting persistence',
    failed: 'Device persistence failed' }[config?.persistence];
  const review = configurationConflictReview(drafts, config?.tag);
  if (!same(reviewedConflicts, review)) reviewedConflicts = null;
  const unresolved = review.fields.length > 0 && !reviewedConflicts;
  const preserved = Object.entries(editors).filter(([, editor]) => editor.preservedDraft).map(([id]) => id);
  publishStatus('config-verified', config && !verified && 'Configuration not verified', 'normal');
  publishStatus('config-saved', verified && !deferredReconciliation && config.persistence === 'saved' &&
    (config.tag === confirmedPatch?.tag ? 'Saved on device' : 'Configuration synchronized'), 'normal');
  publishStatus('config-progress', mutation ? 'Applying configuration' :
    drafts.some(({ editor }) => editor.reload) ? 'Reloading configuration' :
    deferredReconciliation ? 'Changes applied. Waiting for configuration synchronization.' :
    configRetryAt && 'Waiting for the device to finish its current operation.', 'progress');
  publishStatus('config-recovery', drafts.some(({ editor }) => editor.block === unknownMutation) && unknownMutation,
    'critical');
  publishStatus('config-preserved', preserved.length && 'Review, discard or reload preserved edits on: ' +
    preserved.join(', '), 'critical');
  publishStatus('config-connection', pending.length && mode !== 'connected' &&
    (mode === 'offline' ? 'Apply unavailable offline' : 'Apply unavailable while disconnected'), 'critical');
  publishStatus('config-restart', config?.restart && 'Restart required', 'normal');
  publishStatus('config-persistence', persistenceWarning && (verified ? persistenceWarning : persistenceWarning + ' (last known)'),
    config?.persistence === 'failed' ? 'critical' : 'pending');
  for (const { editor, changed, invalid: invalidDraft, patch } of drafts) {
    const status = (id, text, severity) => publishStatus(editor.id + ':' + id, text, severity, { page: editor.id });
    status('unsaved', changed && !deferredReconciliation && 'Unsaved browser edits', 'pending');
    status('validation', changed && invalidDraft && 'Check invalid settings', 'validation');
    const conflictFields = (editor.conflicts ?? []).filter(path => at(patch, path) !== undefined);
    status('conflicts', conflictFields.length &&
      (unresolved ? 'Review configuration conflicts: ' : 'Configuration conflicts reviewed: ') +
      conflictFields.join(', '), unresolved ? 'validation' : 'normal');
    const localBlock = editor.block !== unknownMutation && !editor.preservedDraft && editor.block;
    status('blocked', localBlock || (changed && config && editor.base.tag !== config.tag &&
      'Configuration changed. Refresh or reload before applying.'), 'critical');
    editor.content.disabled = Boolean(mutation || administration || adminRecovery || wifiJob || editor.reload);
    editor.review.hidden = !unresolved;
    editor.review.disabled = !verified || busy || invalid || Boolean(block || stale || preserved.length);
    editor.apply.disabled = !pending.length || invalid || busy || unresolved || !verified ||
      Boolean(preserved.length || block || stale);
    editor.discard.disabled = (!changed && !editor.preservedDraft && !hasRawDraft(editor) &&
      !deferredReconciliation?.editors.includes(editor)) || Boolean(mutation || adminRecovery || editor.reload);
    editor.load.disabled = Boolean(mutation || administration || adminRecovery ||
      wifiJob || editor.reload || mode === 'auth');
  }
  renderPageStatus();
  if (mutation || deferredReconciliation || pending.length || preserved.length)
    window.addEventListener('beforeunload', warnBeforeLeaving);
  else window.removeEventListener('beforeunload', warnBeforeLeaving);
}

function sizeActionBar() {
  const height = statusBar.offsetHeight;
  document.documentElement.classList.toggle('has-status-bar', height > 0);
  document.documentElement.style.setProperty('--action-height', height + 'px');
}

function warnBeforeLeaving(event) {
  event.preventDefault();
  event.returnValue = true;
}

function reloadEditor(editor, floor = null) {
  editor.reload = true;
  editor.reloadFloor = floor;
  urgent.add('config');
  render();
  schedule();
}

function addEditor(id, build) {
  const parent = document.querySelector('#' + id + ' [data-editor]');
  const editor = editors[id] = { id, build, readers: new Map(), readerActivation: new Map(),
    groupErrors: new Map(), block: '' };
  const formId = id + '-configuration-form';
  const form = element('form', '', { id: formId, novalidate: '', class: 'config-editor' });
  editor.content = element('fieldset', '', { class: 'edit-content', 'aria-label': 'Configuration fields' });
  editor.apply = element('button', 'Apply', { type: 'submit', form: formId });
  editor.review = button('Review conflicts', () => {
    if (editor.review.disabled) return;
    const review = structuredClone(configurationConflictReview(configurationDrafts(), snapshots.config?.data.tag));
    if (!review.fields.length) return;
    const values = review.fields.map(({ path, draft, device }) =>
      path + '\nDevice: ' + JSON.stringify(device) + '\nBrowser: ' + JSON.stringify(draft));
    if (!window.confirm('Keep these browser values for your next Apply?\n\n' + values.join('\n\n'))) return;
    reviewedConflicts = review;
    render();
  });
  editor.discard = button('Discard', () => {
    const appliedTag = deferredReconciliation?.editors.includes(editor) && deferredReconciliation.appliedTag;
    const floor = appliedTag ? { boot: appliedTag.slice(1, 33), tag: appliedTag } : null;
    resolveDeferredEditor(editor);
    const config = snapshots.config?.data;
    if (!verifiedConfiguration(config) || configRetryAt || editor.reconcileRevision ||
        config.boot !== editor.base?.boot ||
        olderConfig(config, editor.base) || olderConfig(config, floor) ||
        (editor.block && editor.block !== externalConfigChange && !editor.preservedDraft)) {
      reloadEditor(editor, floor);
      return;
    }
    editor.block = '';
    editor.reconcileRevision = false;
    populate(editor, config);
    setOperationFeedback(editor.id, 'Edits discarded.');
    render();
  });
  editor.load = button('Reload configuration', () => {
    if ((dirty(editor) || editor.preservedDraft) && !window.confirm('Reload and discard these edits?')) return;
    resolveDeferredEditor(editor);
    confirmedPatch = null;
    reloadEditor(editor);
  });
  editor.actions = element('div', '', { class: 'status-actions', hidden: '' });
  editor.actions.append(editor.apply, editor.review, editor.discard, editor.load);
  statusBar.append(editor.actions);
  form.append(editor.content);
  parent.append(form);
  form.addEventListener('input', event => {
    if (event.target.hasAttribute('data-runtime-control')) return;
    if (event.target.hasAttribute('aria-errormessage')) showFieldError(event.target);
    renderEditors(snapshots.config?.data);
  });
  form.addEventListener('focusout', event => {
    if (event.target.hasAttribute('data-runtime-control')) return;
    if (event.target.matches('input, select')) {
      showFieldError(event.target);
      validateEditor(editor, pagePatch(editor), true);
      renderEditors(snapshots.config?.data);
    }
  });
  form.addEventListener('submit', event => {
    event.preventDefault();
    if (wifiJob || mutation || deferredReconciliation || administration || adminRecovery || editor.apply.disabled) return;
    const drafts = configurationDrafts(true).filter(draft => draft.changed);
    const tag = snapshots.config?.data.tag;
    const review = configurationConflictReview(drafts, tag);
    if (!drafts.length || Object.values(editors).some(editor => editor.preservedDraft) ||
        (review.fields.length && !same(reviewedConflicts, review)) ||
        drafts.some(({ editor, invalid }) => invalid || editor.block || editor.base.tag !== tag)) {
      render();
      return;
    }
    // Editors own disjoint top-level configuration keys.
    const body = JSON.stringify(Object.assign({}, ...drafts.map(draft => draft.patch)));
    if (new TextEncoder().encode(body).length > 4096) {
      setOperationFeedback(editor.id, 'Too many changes to send at once. Reduce the size of the edits.', 'error');
    } else {
      setOperationFeedback(editor.id, '');
      const participants = drafts.map(draft => draft.editor);
      const rawAtSubmit = new Map(participants.map(participant => [participant, rawEditorValues(participant)]));
      mutation = { editor, editors: participants, tag, body, rawAtSubmit };
    }
    render();
    schedule();
  });
}

const colorNames = element('datalist', '', { id: 'color-names' });
for (const name of palette.keys()) colorNames.append(element('option', '', { value: name }));
document.body.append(colorNames);

addEditor('display', displayFields);
addEditor('sensors', sensorFields);
addEditor('services', clockFields);

function availableDisplay() {
  const snapshot = snapshots.display;
  const fresh = mode === 'connected' && !confirmingBoot && !errors.display && !displayNeedsStatus &&
    snapshot && Date.now() - snapshot.at <= intervals.display * 2;
  return fresh ? snapshot.data : null;
}

function publishLedTestStatus() {
  const current = availableDisplay()?.test;
  const test = current ?? snapshots.display?.data.test;
  publishStatus('led-running', test?.active &&
    (current
      ? `LED matrix test running — ${ledTestPatterns.get(test.selection)} · Current pattern: ${ledTestPatterns.get(test.pattern)}`
      : `LED matrix test last reported running — ${ledTestPatterns.get(test.selection)} · Last reported pattern: ${ledTestPatterns.get(test.pattern)}`),
    'runtime');
  publishStatus('led-command', activeRequest === 'display/test' && 'Sending LED matrix test command…',
    'progress');
  publishStatus('display-command', activeRequest === 'display/navigation' && 'Updating display...', 'progress');
}

function displayCommandBlocked() {
  return Boolean(pendingDisplayCommand || activeRequest === 'display/test' ||
    activeRequest === 'display/navigation' || administration || adminRecovery || wifiJob || mutation);
}

function renderDisplayControls() {
  const current = availableDisplay();
  const test = current?.test;
  const blocked = displayCommandBlocked();
  const startDisabled = blocked || test?.active !== false;
  const stopDisabled = blocked || test?.active !== true;
  const patternDisabled = activeRequest === 'display/test' || pendingDisplayCommand?.route === 'display/test' ||
    test?.active !== false;
  if (ledTestPattern.disabled !== patternDisabled) ledTestPattern.disabled = patternDisabled;
  if (ledTestStart.disabled !== startDisabled) ledTestStart.disabled = startDisabled;
  if (ledTestStop.disabled !== stopDisabled) ledTestStop.disabled = stopDisabled;
  const enabled = editors.display.displayEnabled;
  if (enabled) {
    const value = snapshots.display?.data.enabled;
    if (enabled.checked !== (value === true)) enabled.checked = value === true;
    if (enabled.indeterminate !== (value === undefined)) enabled.indeterminate = value === undefined;
    const disabled = blocked || !current;
    if (enabled.disabled !== disabled) enabled.disabled = disabled;
  }
}

async function sendDisplayCommand(route, payload) {
  const ledTest = route === 'display/test';
  const current = availableDisplay();
  if (displayCommandBlocked() || !current ||
      (ledTest && current.test?.active !== (payload.action === 'stop'))) {
    setOperationFeedback(ledTest ? 'system' : 'display',
      'Display command unavailable. Check the current display status.', 'error',
      ledTest ? 'led-test' : 'display-enabled');
    renderDisplayControls();
    renderPageStatus();
    return;
  }
  if (activeRequest) {
    pendingDisplayCommand = { route, payload };
    renderDisplayControls();
    return;
  }
  activeRequest = route;
  renderDisplayControls();
  renderPageStatus();
  try {
    const data = decode('display', await readRest(route, null, { body: JSON.stringify(payload) }));
    if (!data.test) throw new RestFailure('response', 'LED matrix test status missing');
    const now = Date.now();
    snapshots.display = { data, at: now };
    displayNeedsStatus = false;
    due.display = now + intervals.display;
    delete readRetryAt.display;
    delete errors.display;
    if (!ledTest)
      setOperationFeedback('display', 'Display updated.', 'info', 'display-enabled');
    else if (payload.action === 'stop')
      setOperationFeedback('system', 'LED matrix test stopped.', 'info', 'led-test');
  } catch (error) {
    handleFailure(null, error, false);
    displayNeedsStatus = true;
    const refreshStatus = error.kind === 'network' || error.kind === 'response' ||
        error.detail?.code === 'outcome_unknown' || error.status >= 500;
    const uncertain = error.kind === 'network' || error.kind === 'response' ||
      error.detail?.code === 'outcome_unknown' ||
      (error.status >= 500 && !['busy', 'request_canceled', 'mutation_pending', 'scheduler_busy'].includes(error.detail?.code));
    const action = payload.action === 'start' ? 'start' : 'stop';
    const reason = error.detail?.code === 'operation_conflict' &&
      error.detail.message === 'Runtime command unavailable in the current state'
      ? 'Check the current display status.'
      : failureMessage(error, 'Check the current display status.');
    const subject = ledTest ? 'the LED matrix test' : 'the display';
    setOperationFeedback(ledTest ? 'system' : 'display', uncertain
      ? 'Could not confirm ' + subject + ' status. Check the status before sending another command.'
      : 'Could not ' + (ledTest ? action : 'update') + ' ' + subject + '. ' + reason,
      'error', ledTest ? 'led-test' : 'display-enabled');
    if (refreshStatus) {
      delete readRetryAt.display;
      due.display = 0;
      urgent.add('display');
    }
  } finally {
    activeRequest = null;
    render();
    schedule();
  }
}

ledTestStart.onclick = () => {
  if (!ledTestStart.disabled)
    void sendDisplayCommand('display/test', { action: 'start', pattern: ledTestPattern.value });
};
ledTestStop.onclick = () => {
  if (!ledTestStop.disabled) void sendDisplayCommand('display/test', { action: 'stop' });
};

const adminButtons = document.querySelectorAll('[data-admin]');
const dialog = document.querySelector('.administration dialog');
const form = dialog.querySelector('form');
const passwordFields = form.querySelector('fieldset');
const [password, confirmation, visibility] = passwordFields.querySelectorAll('input');
const reset = 'factory-reset';
let action;

function setAdminStatus(text, severity = 'progress') {
  publishStatus('administration', text, severity);
}

for (const button of adminButtons) button.onclick = () => {
  if (wifiJob || administration || adminRecovery) return;
  action = button.dataset.admin;
  const admissionMessage = mutation || deferredReconciliation ? 'Wait for configuration synchronization to finish.' :
    Object.values(editors).some(dirty)
      ? (action === reset ? 'Discard' : 'Apply or discard') + ' unsaved edits on all pages first.'
      : mode === 'auth' ? 'Reload and sign in first.' : '';
  if (admissionMessage) {
    setOperationFeedback('system', admissionMessage, 'error');
    renderPageStatus();
    return;
  }
  passwordFields.hidden = action !== 'password';
  dialog.classList.toggle('danger', action === reset);
  const heading = button.parentElement.querySelector('h3');
  form.querySelector('h2 use').setAttribute('href', heading.querySelector('use').getAttribute('href'));
  form.querySelector('h2 span').textContent = form.querySelector('[type=submit]').textContent = button.textContent;
  form.querySelector('p').textContent = button.previousElementSibling.textContent;
  dialog.showModal();
};

visibility.onchange = () => {
  password.type = confirmation.type = visibility.checked ? 'text' : 'password';
};
dialog.onclose = () => { form.reset(); visibility.onchange(); };
for (const cancel of form.querySelectorAll('[type=button]')) cancel.onclick = () => dialog.close();
form.onsubmit = event => {
  event.preventDefault();
  if (!dialog.open || wifiJob || mutation || deferredReconciliation || administration || adminRecovery) return;
  if (action === 'password') {
    const invalid = !/^[ -~]{1,64}$/.test(password.value);
    if (invalid || password.value !== confirmation.value) {
      const field = invalid ? password : confirmation;
      field.setCustomValidity(invalid ? 'Use 1-64 printable ASCII characters.' : 'Passwords must match.');
      field.focus();
      field.reportValidity();
      field.setCustomValidity('');
      return;
    }
  }
  administration = { action, body: JSON.stringify(action === 'password'
    ? { newPassword: password.value } : { confirm: action }) };
  form.reset();
  dialog.close();
  setOperationFeedback('system', '');
  setAdminStatus('Sending request…');
  render();
  schedule();
};

function verifiedBootMessage(op) {
  const defaults = op.action === reset ? ' Verify factory defaults.' : '';
  if (!op.admitted) return 'The device restarted, but the original request could not be confirmed.' + defaults;
  return defaults ? 'New boot verified.' + defaults : 'Restart complete.';
}

async function runAdministration() {
  const op = administration;
  const changingPassword = op.action === 'password';
  const resetting = op.action === reset;
  const name = resetting ? 'Factory reset' : 'Restart';
  const reconnect = 'Find the current address of the clock and reopen System' +
    (resetting ? ' with default administrator credentials.' : '.');
  const recovery = 'Factory reset incomplete. Power-cycle the clock for recovery. ' + reconnect;
  activeRequest = 'administration';
  try {
    if (op.until) {
      if (performance.now() >= op.until || document.hidden || mode === 'auth') return;
      if (op.operationId) {
        try {
          const { status } = await readOperation(op.operationId, op.action, op.until);
          retryAt = failures = 0;
          if (status !== 'rebooting') {
            setAdminStatus(name + (status === 'queued' ? ' queued.' : ' in progress.'));
            return;
          }
          setAdminStatus('Waiting for the device to restart.');
        } catch (error) {
          if (error.operationId) {
            op.resetPending = resetting && error.detail.code === 'reset_pending';
            if (op.resetPending) setAdminStatus(recovery, 'critical');
            else {
              setAdminStatus('');
              setOperationFeedback('system', failureMessage(error, name + ' failed.'), 'error');
              if (!resetting) {
                adminRecovery = null;
                op.until = 0;
                return;
              }
              op.failed = true;
            }
          } else {
            if (error.status === 401 || error.status === 429 || error.status >= 500) throw error;
            setAdminStatus(name + ' could not be confirmed. Waiting for the device to restart.' +
              (resetting ? ' ' + reconnect : ''), resetting ? 'critical' : 'progress');
            if (error.kind === 'network') handleFailure('config', error, false, true);
          }
        }
        delete op.operationId;
        return;
      }
      const data = decode('config', await readRest('config', null, null, null, op.until));
      if (!op.failed && data.boot === op.boot) return;
      if (olderConfig(data, snapshots.config?.data)) return;
      invalidateRuntime();
      snapshots.config = { data, at: Date.now() };
      observeConfig(data);
      confirmingBoot = false;
      mode = 'connected';
      retryAt = failures = 0;
      delete errors.config;
      setAdminStatus('');
      if (!op.failed) setOperationFeedback('system', verifiedBootMessage(op));
      op.until = 0;
      refresh();
      return;
    }
    if (!changingPassword) op.boot = decode('config', await readRest('config')).boot;
    let accepted = false;
    try {
      const request = readRest('system/' + op.action, null, op, changingPassword ? undefined : op.action);
      delete op.body;
      const response = await request;
      if (!changingPassword) {
        op.operationId = response.body.operationId;
        const boot = op.operationId.slice(0, 32);
        if (boot !== op.boot) {
          delete snapshots.config;
          invalidateRuntime();
        }
        op.boot = boot;
        op.admitted = true;
      }
      accepted = true;
    } catch (error) {
      const code = error.detail?.code;
      if (error.status === 401 || (code && code !== 'outcome_unknown')) throw error;
    }
    if (changingPassword) {
      setAdminStatus(accepted ? 'Password changed. Sign in with the new password. Try a private window if needed.'
        : 'The password change could not be confirmed. Reload and try the new password, then the previous one if needed.',
        'critical');
      if (accepted) {
        renderPageStatus();
        await new Promise(resolve => setTimeout(resolve, 2000));
        location.reload();
      }
    } else {
      setAdminStatus(accepted ? name + ' queued.' : name + ' could not be confirmed. ' +
        (resetting ? reconnect : 'Waiting for the device to restart.'), !accepted && resetting ? 'critical' : 'progress');
      adminRecovery = op;
      if (resetting) {
        delete snapshots.config;
        invalidateRuntime();
      }
      op.until = performance.now() + 45000;
    }
  } catch (error) {
    if (error.status === 401) {
      mode = 'auth';
      setAdminStatus(op.resetPending ? recovery : 'Sign in again to continue. ' + reconnect +
        (adminRecovery && !op.failed ? ' Use Refresh to check recovery.' : ''), 'critical');
      manualRefresh.clear();
    } else if (!op.until) {
      setAdminStatus('');
      setOperationFeedback('system', failureMessage(error, name + ' could not be completed.'), 'error');
    } else if (!changingPassword && !schedulerBusy(error)) handleFailure('config', error, false, true);
  } finally {
    if (!op.until || performance.now() >= op.until) {
      if (op.until && !op.resetPending && !op.failed)
        setAdminStatus(name + ' could not be confirmed. ' + reconnect + ' Use Refresh to check recovery.', 'critical');
      administration = null;
      if (adminRecovery) manualRefresh.clear();
    }
    activeRequest = null;
    render();
    schedule();
  }
}

const wifi = id => document.getElementById('wifi-' + id);
const wifiDialog = wifi('dialog');
const wifiForm = wifiDialog.querySelector('form');
const configureWifi = document.getElementById('configure-wifi');
function wifiMessage(text, kind = '') {
  if (kind === 'problem' || kind === 'success') {
    publishStatus('wifi', '', 'progress');
    setOperationFeedback('system', text, kind === 'problem' ? 'error' : 'info', 'wifi');
  } else {
    publishStatus('wifi', text, kind === 'recovery' ? 'critical' : 'progress');
  }
  renderPageStatus();
}

function wifiDialogMessage(text) {
  wifi('dialog-status').textContent = text;
  wifi('dialog-status').hidden = !text;
}
const stationResult = {
  connected: 'Wi-Fi change verified and saved.',
  failed: 'Could not connect to the requested network. Previous credentials retained.',
  save_failed: 'Could not save the new credentials. Previous network restored.'
};
let listedNetworks = '';

function wifiBlocked() {
  return Boolean(wifiJob || administration || mutation || deferredReconciliation || adminRecovery ||
    Object.values(editors).some(editor => editor.block === unknownMutation));
}

function renderWifi(data) {
  const blocked = wifiBlocked();
  configureWifi.disabled = blocked || mode !== 'connected' ||
    !snapshots.system?.data.wifi.connected;
  wifi('rescan').disabled = blocked;
  for (const submit of wifiForm.querySelectorAll('[type=submit]')) submit.disabled = blocked;
  if (!data) return;
  if (!wifiDialog.open) return;
  const key = JSON.stringify([data.ssid, data.networks]);
  const select = wifi('networks');
  if (key !== listedNetworks) {
    const selected = select.value;
    select.replaceChildren(new Option('Select a network', ''));
    if (data.ssid && !data.networks.some(network => network.ssid === data.ssid))
      select.add(new Option(data.ssid + ' · Current', data.ssid));
    for (const network of data.networks) {
      const tag = network.ssid === data.ssid ? ' · Current' : '';
      select.add(new Option(network.ssid + ' · ' + network.rssi + ' dBm · ' +
        (network.secured ? 'Secured' : 'Open') + tag, network.ssid));
    }
    select.value = selected || data.ssid || '';
    if (select.selectedIndex < 0) select.selectedIndex = 0;
    listedNetworks = key;
  }
  if (data.scan === 'running') wifiDialogMessage('Scanning…');
  else if (data.scan === 'failed') wifiDialogMessage('Scan unavailable. Enter an SSID or rescan.');
  else if (wifi('dialog-status').textContent === 'Scanning…') wifiDialogMessage('');
}

function scanWifi() {
  if (wifiBlocked()) return;
  wifiDialogMessage('Scanning…');
  wifiJob = { action: 'scan' };
  render();
  schedule();
}

configureWifi.onclick = () => {
  if (configureWifi.disabled || wifiBlocked()) return;
  if (Object.values(editors).some(dirty)) {
    wifiMessage('Apply or discard unsaved edits first.', 'problem');
    return;
  }
  listedNetworks = '';
  wifi('networks').value = '';
  wifiDialog.showModal();
  renderWifi(snapshots['system/network']?.data);
};
wifi('rescan').onclick = scanWifi;
wifi('cancel').onclick = () => wifiDialog.close();
wifi('dismiss').onclick = () => {
  if (statusMessages.get('feedback:wifi:system')?.severity === 'error')
    setOperationFeedback('system', '', 'error', 'wifi');
  if (!wifiJob) publishStatus('wifi', '', 'critical');
  renderPageStatus();
};
wifi('manual').onchange = () => {
  const manual = wifi('manual').checked;
  wifi('ssid-field').hidden = !manual;
  wifi('ssid').disabled = !manual;
  wifi('networks').disabled = manual;
};
wifi('show').onchange = () => { wifi('password').type = wifi('show').checked ? 'text' : 'password'; };
wifiDialog.onclose = () => {
  wifiForm.reset();
  wifi('manual').onchange();
  wifi('show').onchange();
  wifiDialogMessage('');
};
wifiForm.onsubmit = event => {
  event.preventDefault();
  if (wifiBlocked() || Object.values(editors).some(dirty)) return;
  const encoder = new TextEncoder();
  const name = encoder.encode(wifi('manual').checked ? wifi('ssid').value : wifi('networks').value);
  const secret = encoder.encode(wifi('password').value);
  if (!name.length || name.length > 32 || secret.length > 64 || name.includes(0) || secret.includes(0)) {
    secret.fill(0);
    wifiDialogMessage('Select a network or enter an SSID of 1–32 bytes. Password limit is 64 bytes.');
    return;
  }
  const id = crypto.getRandomValues(new Uint32Array(1))[0] || 1;
  const body = new Uint8Array(5 + name.length + secret.length);
  new DataView(body.buffer).setUint32(0, id);
  body[4] = name.length;
  body.set(name, 5);
  body.set(secret, 5 + name.length);
  secret.fill(0);
  wifiJob = { action: 'connect', id, body, type: 'application/octet-stream' };
  wifiDialog.close();
  setOperationFeedback('system', '', 'info', 'wifi');
  wifiMessage('Submitting Wi-Fi change…');
  render();
  schedule();
};

async function runWifiJob() {
  const job = wifiJob;
  activeRequest = 'wifi';
  const hostname = snapshots['system/network']?.data.hostname;
  const reconnect = ' Reopen ' + (hostname ? hostname + ' or ' : '') + 'the IP address shown on the matrix.';
  try {
    if (!job.wait) {
      try {
        await readRest('system/network/' + job.action, null, job);
      } finally {
        job.body?.fill(0);
        delete job.body;
      }
      if (!job.id) {
        wifiJob = null;
        urgent.add('system/network');
      } else {
        job.wait = Date.now() + 60000;
        wifiMessage('Request accepted. Waiting for verified connection or rollback.' + reconnect);
      }
    } else {
      const now = Date.now();
      if (now >= job.wait || now < (job.retryAt ?? 0)) return;
      delete job.retryAt;
      const until = performance.now() + job.wait - now;
      const data = decode('system/network', await readRest('system/network', null, null, null, until));
      snapshots['system/network'] = { data, at: Date.now() };
      if (data.id === job.id && stationResult[data.state]) {
        wifiMessage(stationResult[data.state], data.state === 'connected' ? 'success' : 'problem');
        wifiJob = null;
      }
    }
  } catch (error) {
    if (job.wait && schedulerBusy(error)) {
      job.retryAt = schedulerRetryDeadline(error);
    } else if (job.id && error.kind === 'network') {
      job.wait ||= Date.now() + 60000;
      wifiMessage('Connection interrupted. Waiting for the device to report the outcome.' + reconnect);
    } else {
      if (error.status === 401) mode = 'auth';
      const message = failureMessage(error, job.id ? 'Could not change the Wi-Fi network.' :
        'Could not scan for Wi-Fi networks.');
      if (!job.id) wifiDialogMessage(message);
      else if (job.wait || error.kind === 'response' || error.detail?.code === 'outcome_unknown' ||
          (error.status >= 500 && !['busy', 'request_canceled', 'mutation_pending', 'scheduler_busy'].includes(error.detail?.code)))
        wifiMessage('Could not confirm the Wi-Fi change.' + reconnect, 'recovery');
      else wifiMessage(message, 'problem');
      wifiJob = null;
    }
  } finally {
    if (job.wait && Date.now() >= job.wait && wifiJob) {
      wifiMessage('Could not confirm the Wi-Fi change.' + reconnect, 'recovery');
      wifiJob = null;
    }
    if (!wifiJob && job.id) {
      urgent.add('system');
      urgent.add('config');
    }
    activeRequest = null;
    render();
    schedule();
  }
}

new ResizeObserver(sizeActionBar).observe(statusBar);
showPage(false);
