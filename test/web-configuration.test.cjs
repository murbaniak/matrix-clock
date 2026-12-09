'use strict';

const assert = require('node:assert/strict');
const { readFileSync } = require('node:fs');
const { test } = require('node:test');
const vm = require('node:vm');

const source = readFileSync('data_wokwi/web/app.js', 'utf8').split('const colorNames =')[0];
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
