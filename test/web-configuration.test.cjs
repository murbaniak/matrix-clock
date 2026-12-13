'use strict';

const assert = require('node:assert/strict');
const { readFileSync } = require('node:fs');
const { test } = require('node:test');
const vm = require('node:vm');

const source = readFileSync('web/app.js', 'utf8').split('const colorNames =')[0];
const defaults = readFileSync('data_wokwi/config.json', 'utf8').replace(/^\uFEFF/, '');

function fixture() {
  const node = { addEventListener() {} };
  const context = vm.createContext({
    document: { querySelectorAll: () => [], getElementById: () => node, addEventListener() {} },
    window: node, Headers, structuredClone, setTimeout, clearTimeout, defaults
  });
  vm.runInContext(source, context);
  return script => vm.runInContext(script, context);
}

test('Dashboard status glyphs represent reported state rather than value truthiness', () => {
  const run = fixture();
  for (const [glyph, states] of Object.entries({
    success: ['valid', 'synchronized', 'saved', 'connected'],
    warning: ['pending', 'stale', 'overdue', 'waiting', 'connecting', 'retrying', 'throttled'],
    error: ['invalid', 'unavailable', 'disconnected', 'offline', 'auth', 'failed'],
    unavailable: ['disabled', 'simulated', null]
  }))
    for (const state of states) assert.equal(run(`statusGlyph(${JSON.stringify(state)})`), glyph);
  assert.equal(run("reading({ status: 'valid', lux: 0 }, sample => sample.lux)"), 0);
  assert.equal(run("reading({ status: 'valid', moving: false, stationary: false }, () => 'No presence')"),
    'No presence');
});

test('Dashboard Refresh coalesces clicks and uses the serialized poller', async () => {
  const run = fixture();
  run(`
    const requested = [];
    let resolveRead;
    render = () => {};
    schedule = () => {};
    decode = (_route, response) => response;
    observeConfig = () => {};
    readRest = (route, edit) => {
      if (edit) throw new Error('Unexpected write');
      requested.push(route);
      return new Promise(resolve => { resolveRead = resolve; });
    };
    let pending;
    mode = 'connected';
    refresh(true);
    pending = runNext();
  `);
  assert.equal(run("activeRequest === 'system' && manualRefresh.size === 5"), true);
  await run('refresh(true); runNext()');
  assert.equal(run('requested.join()'), 'system');
  await run("resolveRead({ wifi: { connected: true } }); pending");
  for (const route of ['config', 'display', 'sensors', 'diagnostics']) {
    run('pending = runNext()');
    assert.equal(run('activeRequest'), route);
    await run('resolveRead({}); pending');
  }
  assert.equal(run('requested.join()'), 'system,config,display,sensors,diagnostics');
  assert.equal(run('manualRefresh.size'), 0);
  assert.equal(run('Object.values(snapshots).every(entry => entry.at > 0)'), true);
  await run(`
    const previous = snapshots.system;
    readRest = () => { throw new RestFailure('network', 'Connection failed'); };
    refresh(true);
    runNext()
  `);
  assert.equal(run("mode === 'offline' && manualRefresh.size === 0 && snapshots.system === previous"), true);
});

test('System uptime uses whole seconds and keeps subordinate units across boundaries', () => {
  const run = fixture();
  const cases = [
    [0, '0s'], [999, '0s'], [1000, '1s'], [21000, '21s'], [59999, '59s'],
    [60000, '1m 00s'], [110000, '1m 50s'], [200000, '3m 20s'],
    [3599999, '59m 59s'], [3600000, '1h 00m 00s'], [5400000, '1h 30m 00s'],
    [86399999, '23h 59m 59s'], [86400000, '1d 0h 00m 00s'], [93784999, '1d 2h 03m 04s']
  ];
  for (const [ms, expected] of cases) assert.equal(run(`formatUptime(${ms})`), expected);
  assert.equal(run('formatUptime(undefined)'), '—');
});

test('minimal page-scoped changes, complete arrays and no-op suppression', () => {
  const run = fixture();
  assert.equal(run(`
    const config = JSON.parse(defaults);
    config.display.future = { unknown: true };
    const sequence = structuredClone(config.display.sequence);
    const editor = { base: { body: config }, readers: new Map([
      ['display.sequence', () => sequence],
      ['display.views.time.blinkColon', () => false],
      ['display.manualViewTimeoutMs', () => config.display.manualViewTimeoutMs]
    ]) };
    sequence.unshift(sequence.pop());
    sequence.push({ id: 'time', durationMs: 0 });
    const patch = pagePatch(editor);
    patch.display.sequence.length === config.display.sequence.length + 1 &&
      patch.display.sequence[0].id === 'scrolling' &&
      patch.display.sequence.filter(row => row.id === 'time').length === 2 &&
      patch.display.sequence.at(-1).durationMs === 0 &&
      patch.display.views.time.blinkColon === false && !('future' in patch.display) &&
      !('services' in patch) && !('manualViewTimeoutMs' in patch.display)
  `), true);
  assert.equal(run(`
    editor.readers = new Map([['display.sequence', () => structuredClone(config.display.sequence)]]);
    !dirty(editor)
  `), true);
});

test('curve validation, RGBW encoding and numeric zero', () => {
  const run = fixture();
  assert.equal(run(`validCurve([{ lux: 0, brightnessPercent: 0 }, { lux: 500, brightnessPercent: 40 }])`), true);
  assert.equal(run(`validCurve([{ lux: 500, brightnessPercent: 1 }, { lux: 500, brightnessPercent: 40 }])`), false);
  assert.equal(run(`validCurve([{ lux: 0, brightnessPercent: 41 }, { lux: 500, brightnessPercent: 40 }])`), false);
  assert.equal(run(`colorHex('#12345678') + ' ' + colorHex('WHITE') + ' ' + colorHex('rgbwhite')`),
    '12345678 000000FF FFFFFF00');
  assert.equal(run(`inputValue({ type: 'number', validity: { valid: true }, valueAsNumber: 0 })`), 0);
  assert.ok(Number.isNaN(run(`inputValue({ type: 'number', validity: { valid: false } })`)));
});

test('authoritative ETag, stale conflict, validation and unknown outcomes preserve drafts', () => {
  const run = fixture();
  assert.equal(run(`
    const body = JSON.parse(defaults);
    const headers = new Headers({
      ETag: '"12345678901234567890123456789012-5"',
      'X-Config-Persistence': 'pending', 'X-Config-Restart-Required': 'true'
    });
    const original = decode('config', { body, headers });
    const editor = editors.display = { base: original, readers: new Map([
      ['display.temperatureUnit', () => 'fahrenheit']
    ]), block: '', notice: '' };
    populate = (target, data) => { target.base = data; target.readers.clear(); };
    const accepted = { ...original, tag: '"12345678901234567890123456789012-6"' };
    original.tag === headers.get('ETag') && original.persistence === 'pending' && original.restart
  `), true);
  assert.equal(run(`
    mutationFailed({ editor }, { kind: 'http', status: 422, message: 'HTTP 422' });
    editor.notice.includes('Validation failed') && dirty(editor) && editor.base === original
  `), true);
  assert.equal(run(`
    mutationFailed({ editor }, { kind: 'http', status: 412 });
    observeConfig(accepted);
    editor.block.includes('externally') && editor.base === original && dirty(editor)
  `), true);
  assert.equal(run(`
    mutationFailed({ editor }, { kind: 'network' });
    observeConfig({ ...accepted, boot: 'different' });
    editor.block.includes('outcome unknown') && editor.base === original && dirty(editor) && urgent.has('config')
  `), true);
  assert.equal(run(`
    editor.reload = true;
    observeConfig(accepted);
    if (!dirty(editor) || editor.base !== original) throw Error("In-flight GET discarded the draft");
    observeConfig(accepted, null, [editor]);
    editor.base === accepted && !editor.block && !dirty(editor)
  `), true);
  assert.equal(run(`
    const successful = { ...accepted, persistence: 'saved', restart: false };
    observeConfig(successful, { editor });
    editor.base === successful && editor.notice === 'Configuration accepted.'
  `), true);
});

test('request scheduler serializes polling and PATCH and preserves the original If-Match', async () => {
  const run = fixture();
  assert.equal(await run(`
    (async () => {
      const calls = [];
      const body = JSON.parse(defaults);
      const response = {
        ok: true, json: async () => body,
        headers: new Headers({
          'Content-Type': 'application/json',
          ETag: '"12345678901234567890123456789012-5"',
          'X-Config-Persistence': 'saved', 'X-Config-Restart-Required': 'false'
        })
      };
      let release;
      globalThis.AbortController = class { abort() {} };
      globalThis.fetch = (path, options) => {
        calls.push({ path, options });
        return new Promise(resolve => { release = () => resolve(response); });
      };
      render = () => {};
      schedule = () => {};
      urgent.clear();
      urgent.add('config');
      const read = runNext();
      const editor = { readers: new Map() };
      mutation = { editor, tag: '"12345678901234567890123456789012-4"', body: '{}' };
      await runNext();
      if (calls.length !== 1 || calls[0].options.method) return false;
      release();
      await read;
      const write = runNext();
      await runNext();
      const request = calls[1].options;
      if (calls.length !== 2 || request.method !== 'PATCH' ||
          request.headers['If-Match'] !== mutation.tag ||
          request.headers['Content-Type'] !== 'application/merge-patch+json') return false;
      release();
      await write;
      return mutation === null && activeRequest === null && snapshots.config.data.persistence === 'saved';
    })()
  `), true);
});

test('decimal seconds preserve every sampled millisecond value and reject excess precision', () => {
  const run = fixture();
  assert.equal(run(`
    [0, 1, 500, 4000, 45000, 900000, 4294967295].every(ms =>
      milliseconds(String(ms / 1000)) === ms)
  `), true);
  assert.equal(run(`milliseconds('.5') === 500 && milliseconds('4.000') === 4000`), true);
  assert.equal(run(`
    ['', '.', '-1', '1e3', '4.0001'].every(value => Number.isNaN(milliseconds(value)))
  `), true);
  assert.equal(run(`
    const editor = { base: { body: JSON.parse(defaults) }, readers: new Map([
      ['display.manualViewTimeoutMs', () => milliseconds('4.000')]
    ]) };
    !dirty(editor)
  `), true);
});

test('timezone presets are ordered by standard offset and preserve fractional and DST rules', () => {
  const run = fixture();
  assert.equal(run(`
    const standardOffsets = timezones.map(([posix, title]) => {
      const [, sign, hours, minutes = '0'] = /^[A-Z]+([+-]?)(\\d+)(?::(\\d+))?/.exec(posix);
      const offset = (sign === '-' ? 1 : -1) * (Number(hours) * 60 + Number(minutes));
      const shown = (title[0] === '-' ? -1 : 1) * (Number(title.slice(1, 3)) * 60 + Number(title.slice(4, 6)));
      if (offset !== shown) throw Error(title);
      return offset;
    });
    standardOffsets.every((offset, i) => !i || standardOffsets[i - 1] <= offset) &&
      timezones.some(([tz]) => tz === JSON.parse(defaults).services.dateTime.timezone) &&
      timezones.some(([tz]) => tz === 'NPT-5:45') &&
      timezones.some(([tz]) => tz === 'AEST-10AEDT,M10.1.0,M4.1.0/3') &&
      timezones.some(([tz]) => tz === 'AEST-10')
  `), true);
});

test('group constraints span display sections and weather intervals', () => {
  const run = fixture();
  assert.equal(run(`
    const editor = { base: { body: JSON.parse(defaults) } };
    const found = groupValidation(editor, {
      display: {
        sequence: [{ id: 'time', durationMs: 0 }],
        views: { time: { minimumDurationMs: 5, maximumDurationMs: 1 } },
        brightness: { curve: [{ lux: 1, brightnessPercent: 1 }, { lux: 1, brightnessPercent: 2 }] }
      },
      services: { weather: { retryIntervalMs: 600000, updateIntervalMs: 300000 } }
    });
    Boolean(found.sequence && found.time && found.curve && found.weather)
  `), true);
});

test('recurring POSIX daylight transitions match representative IANA regions in 2026', () => {
  const run = fixture();
  const regions = {
    PST: 'America/Los_Angeles', MST: 'America/Denver', CST: 'America/Chicago',
    EST: 'America/New_York', NST: 'America/St_Johns', GMT: 'Europe/London',
    CET: 'Europe/Berlin', EET: 'Europe/Athens', ACST: 'Australia/Adelaide',
    AEST: 'Australia/Sydney', NZST: 'Pacific/Auckland'
  };
  const rules = JSON.parse(run(`JSON.stringify(timezones.filter(([rule]) => rule.includes(',')))`));
  for (const [rule] of rules) {
    const [, abbreviation, sign, h, m = '0', start, end] =
      /^([A-Z]+)([+-]?)(\d+)(?::(\d+))?[A-Z]+,([^,]+),([^,]+)$/.exec(rule);
    const standard = (sign === '-' ? 1 : -1) * (Number(h) * 60 + Number(m)) || 0;
    const zone = new Intl.DateTimeFormat('en', { timeZone: regions[abbreviation], timeZoneName: 'longOffset' });
    const offset = date => {
      const name = zone.formatToParts(date).find(part => part.type === 'timeZoneName').value;
      if (name === 'GMT') return 0;
      const [, sign, h, m] = /^GMT([+-])(\d\d):(\d\d)$/.exec(name);
      return (sign === '+' ? 1 : -1) * (Number(h) * 60 + Number(m));
    };
    for (const [transition, before, after] of [[start, standard, standard + 60], [end, standard + 60, standard]]) {
      const [, month, week, hour = '2'] = /^M(\d+)\.(\d)\.0(?:\/(\d+))?$/.exec(transition);
      const first = new Date(Date.UTC(2026, month - 1, 1));
      let day = 1 + (7 - first.getUTCDay()) % 7 + 7 * (week - 1);
      if (day > new Date(Date.UTC(2026, month, 0)).getUTCDate()) day -= 7;
      const at = Date.UTC(2026, month - 1, day, hour) - before * 60000;
      assert.equal(offset(at - 1), before, rule);
      assert.equal(offset(at), after, rule);
    }
  }
});

test('Display section buttons keep the same panels and expose the active state', () => {
  const run = fixture();
  assert.equal(run(`
    element = () => ({
      children: [], attributes: {},
      append(...nodes) { this.children.push(...nodes); },
      setAttribute(key, value) { this.attributes[key] = value; }
    });
    button = (name, click) => Object.assign(element(), { name, click });
    const parent = element();
    let selected;
    const panels = sections(parent, 'Display section', [['general', 'General'], ['views', 'Views']],
      'general', id => { selected = id; }, true);
    panels.get('general').draft = 'invalid input';
    const [general, views] = parent.children[0].children;
    views.click();
    if (selected !== 'views' || !views.attributes['aria-pressed'] || !panels.get('general').hidden) {
      throw Error('Views were not selected');
    }
    general.click();
    selected === 'general' && !panels.get('general').hidden && panels.get('general').draft === 'invalid input'
  `), true);
});

test('Custom POSIX starts from the current preset and preserves unmatched values', () => {
  const run = fixture();
  assert.equal(run(`
    const inputs = new Map();
    element = group = () => ({ append() {} });
    fields = () => ({ prepend() {}, classList: { add() {} } });
    groupError = () => {};
    control = (parent, title, value, options) => {
      const input = { value: value || '', checked: Boolean(value), options, parentElement: {},
        addEventListener(name, listener) { this[name] = listener; } };
      inputs.set(title, input);
      return input;
    };
    const body = JSON.parse(defaults);
    const editor = { base: { body }, readers: new Map() };
    clockFields(editor, element());
    const choice = inputs.get('Timezone (standard UTC offset)');
    const expression = inputs.get('POSIX timezone expression');
    const read = editor.readers.get('services.dateTime.timezone');
    choice.value = 'NPT-5:45';
    choice.input();
    choice.value = 'custom';
    choice.input();
    if (expression.disabled || expression.value !== 'NPT-5:45') throw Error('Preset was lost');
    expression.value = 'TST-3:30';
    if (read() !== 'TST-3:30') throw Error('Custom value was not read');
    body.services.dateTime.timezone = read();
    clockFields(editor, element());
    inputs.get('Timezone (standard UTC offset)').value === 'custom' &&
      inputs.get('POSIX timezone expression').value === 'TST-3:30' && !dirty(editor)
  `), true);
});

test('authoritative editor repopulation preserves disclosure state and scroll', () => {
  const run = fixture();
  assert.equal(run(`
    globalThis.scrollY = 410;
    globalThis.scrollTo = (x, y) => { globalThis.scrollY = y; };
    const content = {
      details: [{open: true}, {open: false}, {open: true}],
      querySelectorAll() { return this.details; },
      replaceChildren() { this.details = []; globalThis.scrollY = 0; }
    };
    const editor = { content, readers: new Map([['old', true]]), groupErrors: new Map(),
      view: 'date', overlay: 'brightness',
      build() { content.details = [{open: false}, {open: false}, {open: false}]; }
    };
    const accepted = { tag: 'new' };
    populate(editor, accepted);
    editor.base === accepted && editor.view === 'date' && editor.overlay === 'brightness' &&
      editor.readers.size === 0 && content.details.map(node => node.open).join() === 'true,false,true' &&
      scrollY === 410
  `), true);
});
