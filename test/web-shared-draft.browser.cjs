'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const { chromium } = require('playwright');

function merge(target, patch) {
  for (const [key, value] of Object.entries(patch)) {
    if (value && typeof value === 'object' && !Array.isArray(value)) merge(target[key], value);
    else target[key] = value;
  }
}

async function check(browser) {
  const config = JSON.parse(fs.readFileSync('data_wokwi/config.json', 'utf8').replace(/^\uFEFF/, ''));
  const timeIndex = config.display.sequence.findIndex(row => row.id === 'time');
  config.display.sequence[timeIndex].durationMs = 15000;
  config.services.dateTime.syncIntervalMs = 60000;
  config.services.weather.updateIntervalMs = 600000;
  let revision = 1, persistence = 'saved';
  const tag = () => '"' + 'a'.repeat(32) + '-' + revision + '"';
  const patches = [], errors = [];
  let heldRead;
  const page = await browser.newPage();
  page.setDefaultTimeout(8000);
  page.on('pageerror', error => errors.push(error.message));
  page.on('dialog', dialog => dialog.accept());
  await page.route('http://clock.test/**', async route => {
    const request = route.request();
    const { pathname } = new URL(request.url());
    if (pathname === '/') return route.fulfill({ path: 'web/index.html' });
    if (pathname.startsWith('/web/')) return route.fulfill({ path: pathname.slice(1) });
    if (pathname.endsWith('/config')) {
      if (request.method() === 'PATCH') {
        const patch = request.postDataJSON(), match = request.headers()['if-match'];
        patches.push({ patch, match });
        if (match !== tag()) return route.fulfill({ status: 412, json: {} });
        merge(config, patch);
        revision++;
        persistence = 'pending';
      }
      if (request.method() === 'GET' && heldRead) {
        const held = heldRead;
        heldRead = null;
        held.started();
        await held.release;
      }
      return route.fulfill({ json: config, headers: {
        ETag: tag(), 'X-Config-Persistence': persistence, 'X-Config-Restart-Required': 'false'
      } });
    }
    if (pathname.endsWith('/system')) return route.fulfill({ json: {
      deviceName: 'Clock', wifi: { connected: true, ipv4: '10.0.0.1' },
      backgroundEffects: [{ id: 'checkerboard', name: 'Checkerboard' }, { id: 'waves', name: 'Waves' }]
    } });
    return route.abort();
  });
  try {
    await page.goto('http://clock.test/#services');
    const editorBorders = await page.locator('.config-editor > fieldset.edit-content').evaluateAll(groups =>
      groups.map(group => getComputedStyle(group).borderTopWidth));
    assert.ok(editorBorders.length > 1);
    assert.ok(editorBorders.every(width => width === '0px'));
    const section = async name => {
      await page.getByRole('navigation', { name: 'Clock settings' }).getByRole('link', { name, exact: true }).click();
      await page.getByRole('heading', { name, level: 1, exact: true }).waitFor();
    };
    const tab = name => page.getByRole('navigation', { name: 'Display section' }).getByRole('button', { name, exact: true }).click();
    const button = name => page.getByRole('button', { name, exact: true });
    const timezone = page.getByLabel('Timezone (standard UTC offset)', { exact: true });
    const duration = () => page.getByLabel('Duration (s)', { exact: true }).nth(timeIndex);
    const status = text => page.locator('section:not([hidden]) .edit-actions [role=status]').filter({ hasText: text }).waitFor();
    const editDuration = async seconds => {
      await section('Display');
      await tab('Sequence');
      await duration().fill(String(seconds));
    };
    const apply = async (releaseRead = () => {}) => {
      const expected = tag();
      assert.deepEqual(errors, []);
      const accepted = page.waitForResponse(response =>
        response.url().endsWith('/config') && response.request().method() === 'PATCH');
      await button('Apply').click();
      releaseRead();
      const response = await accepted;
      assert.equal(response.status(), 200);
      assert.equal(response.headers().etag, tag());
      assert.deepEqual(await response.json(), config);
      await status('Configuration accepted.');
      assert.equal(patches.at(-1).match, expected);
      assert.equal(await button('Apply').isDisabled(), true);
    };

    const unrelated = structuredClone(config.device);
    await timezone.selectOption('UTC0');
    await editDuration(20);
    await section('Services');
    await apply();
    assert.equal(patches[0].patch.services.dateTime.timezone, 'UTC0');
    assert.equal(patches[0].patch.display?.sequence[timeIndex].durationMs, 20000, 'Services Apply must send the Display sequence');
    assert.equal(config.display.sequence[timeIndex].durationMs, 20000);
    await section('Display');
    assert.equal(await duration().inputValue(), '20');
    assert.doesNotMatch(await page.locator('#display .edit-actions').textContent(), /externally|Unsaved/);

    await tab('Views');
    for (const id of ['humidity', 'pressure']) {
      await page.getByLabel('View editor', { exact: true }).selectOption(id);
      const mode = page.getByLabel('View mode', { exact: true }).filter({ visible: true });
      assert.equal(await mode.inputValue(), 'manual');
      await mode.selectOption('off');
    }
    await page.getByLabel('View editor', { exact: true }).selectOption({ label: 'Text' });
    await page.getByText('Appearance and scrolling', { exact: true }).filter({ visible: true }).click();
    const layer = name => page.locator('#display details[open] section').filter({
      has: page.getByRole('heading', { name, exact: true })
    }).filter({ visible: true });
    const foreground = layer('Foreground');
    const background = layer('Background');
    const inherits = box => box.getByRole('checkbox', { name: 'Global', exact: true });
    const localBrightness = foreground.getByLabel('Foreground brightness', { exact: true });
    const checkFieldsetBorders = async box => {
      for (const width of [1280, 390]) {
        await page.setViewportSize({ width, height: 800 });
        const borders = await box.locator('fieldset').filter({ visible: true }).evaluateAll(groups =>
          groups.map(group => {
            const style = getComputedStyle(group);
            return [group.classList.contains('rgbw'), style.borderTopStyle, style.borderTopWidth];
          }));
        assert.ok(borders.some(([rgbw]) => rgbw));
        for (const [rgbw, style, width] of borders)
          assert.deepEqual([style, width], rgbw ? ['solid', '1px'] : ['none', '0px']);
      }
      await page.setViewportSize({ width: 1280, height: 800 });
    };
    await checkFieldsetBorders(foreground);
    await localBrightness.fill('73');
    await inherits(foreground).check();
    assert.equal(await localBrightness.isVisible(), false);
    assert.equal(await localBrightness.isDisabled(), true);
    assert.equal(await foreground.getByText('Using global settings', { exact: true }).isVisible(), true);
    const metrics = box => box.locator('dl.metrics > div:not([hidden])').evaluateAll(rows => rows.map(row =>
      [row.querySelector('dt').textContent, row.querySelector('dd').textContent]));
    await inherits(background).check();
    assert.deepEqual(await metrics(background), [['Type', 'Solid'], ['Colour', 'Black'], ['Brightness', '0']]);
    await background.getByRole('button', { name: 'Global Appearance settings' }).click();
    const backdrop = page.locator('#display [data-global-appearance] section').filter({
      has: page.getByRole('heading', { name: 'Global background', exact: true })
    });
    const checkAnimationLayout = async box => {
      const group = box.locator('.animation-fields');
      const controls = group.locator('.edit-grid > :is(label, fieldset)').filter({ visible: true });
      const positions = () => controls.evaluateAll(items => items.map(item => {
        const { x, y, width } = item.getBoundingClientRect();
        return { x, y, width };
      }));
      await page.setViewportSize({ width: 1280, height: 800 });
      const [selector, primary, secondary, brightness, speed] = await positions();
      assert.equal(primary.y, secondary.y);
      assert.equal(brightness.y, speed.y);
      assert.ok(selector.y < primary.y && primary.y < brightness.y);
      assert.equal(primary.x, selector.x);
      assert.equal(primary.x, brightness.x);
      assert.equal(secondary.x, speed.x);
      assert.ok(primary.x < secondary.x);
      assert.ok([secondary, brightness, speed].every(field => Math.abs(field.width - primary.width) < 1));
      assert.ok(Math.abs(selector.width - (secondary.x + secondary.width - primary.x)) < 1);
      assert.equal(await group.evaluate(item => getComputedStyle(item).borderTopWidth), '0px');
      await page.setViewportSize({ width: 390, height: 800 });
      const stacked = await positions();
      assert.ok(stacked.every((field, index) => field.x === stacked[0].x &&
        field.width === stacked[0].width && (!index || field.y > stacked[index - 1].y)));
      await page.setViewportSize({ width: 1280, height: 800 });
    };
    const type = backdrop.getByLabel('Background type', { exact: true });
    await checkFieldsetBorders(backdrop);
    await type.selectOption('animated');
    await checkFieldsetBorders(backdrop);
    await checkAnimationLayout(backdrop);
    const effect = backdrop.getByLabel('Effect', { exact: true });
    await effect.selectOption({ label: 'Waves' });
    await backdrop.getByLabel('Speed', { exact: true }).fill('100');
    await tab('Views');
    assert.deepEqual(await metrics(background), [['Type', 'Animated'], ['Effect', 'Waves'],
      ['Primary colour', 'Blue'], ['Secondary colour', 'Black'], ['Brightness', '30'], ['Speed', '100']]);
    await tab('Appearance');
    await type.selectOption('solid');
    assert.equal(await effect.isVisible(), false);
    await type.selectOption('animated');
    assert.equal(await effect.inputValue(), 'waves');
    await effect.selectOption('checkerboard');
    await backdrop.getByLabel('Speed', { exact: true }).fill('40');
    await type.selectOption('solid');
    await tab('Views');
    await inherits(background).uncheck();
    const localType = background.getByLabel('Background type', { exact: true });
    await checkFieldsetBorders(background);
    await localType.selectOption('animated');
    await checkFieldsetBorders(background);
    await checkAnimationLayout(background);
    const animationColour = name => background.getByRole('group', { name, exact: true })
      .getByLabel('Name or #RRGGBBWW', { exact: true });
    await animationColour('Primary colour').fill('#12AB34CD');
    await animationColour('Secondary colour').fill('#12345678');
    await background.getByLabel('Brightness', { exact: true }).fill('71');
    await background.getByLabel('Speed', { exact: true }).fill('62');
    await tab('Appearance');
    const backgroundMaster = backdrop.getByRole('checkbox', { name: 'Enabled', exact: true });
    await backgroundMaster.check();
    await tab('Views');
    assert.equal(await localType.isVisible(), false);
    assert.equal(await localType.isDisabled(), true);
    assert.equal(await background.getByText('Global override active', { exact: true }).isVisible(), true);
    await tab('Appearance');
    await backgroundMaster.uncheck();
    await tab('Views');
    assert.equal(await animationColour('Primary colour').inputValue(), '#12AB34CD');
    assert.equal(await animationColour('Secondary colour').inputValue(), '#12345678');
    await foreground.getByRole('button', { name: 'Global Appearance settings' }).click();
    const master = page.locator('#display [data-global-appearance] section').filter({
      has: page.getByRole('heading', { name: 'Global foreground', exact: true })
    });
    await master.getByLabel('Foreground brightness', { exact: true }).fill('92');
    const globalColor = master.getByLabel('Name or #RRGGBBWW', { exact: true });
    await globalColor.fill('#12AB34CD');
    await master.getByRole('checkbox', { name: 'Enabled', exact: true }).check();
    await tab('Views');
    assert.equal(await inherits(foreground).isDisabled(), true);
    assert.equal(await inherits(foreground).isChecked(), true);
    assert.equal(await inherits(background).isEnabled(), true);
    assert.equal(await foreground.getByText('Global override active', { exact: true }).isVisible(), true);
    assert.deepEqual(await metrics(foreground), [['Colour', '#12AB34CD'], ['Brightness', '92']]);
    await tab('Appearance');
    await master.getByRole('checkbox', { name: 'Enabled', exact: true }).uncheck();
    await globalColor.fill(config.display.appearance.foreground.color);
    await tab('Views');
    assert.equal(await inherits(foreground).isEnabled(), true);
    await inherits(foreground).uncheck();
    assert.equal(await localBrightness.inputValue(), '73');
    await page.getByLabel('Text', { exact: true }).fill('SCHEMA TWENTY');
    await editDuration(21);
    await tab('General');
    await page.getByLabel('Manual view timeout (s)', { exact: true }).fill('9');
    await page.getByLabel('Pressure unit', { exact: true }).selectOption('inHg');
    await page.getByLabel('Time format', { exact: true }).selectOption('false');
    await page.getByLabel('Date format', { exact: true }).selectOption('monthDay');
    await section('Services');
    await timezone.selectOption('CET-1CEST,M3.5.0,M10.5.0/3');
    await page.getByLabel('Update interval (s)', { exact: true }).fill('601');
    await page.getByLabel('City or postal code', { exact: true }).fill('Z\u00fcrich Stadt');
    await section('Sensors');
    await apply();
    assert.equal(patches[1].patch.display.sequence[timeIndex].durationMs, 21000);
    assert.equal(patches[1].patch.display.manualViewTimeoutMs, 9000);
    assert.equal(patches[1].patch.services.dateTime.timezone, 'CET-1CEST,M3.5.0,M10.5.0/3');
    assert.equal(patches[1].patch.services.weather.updateIntervalMs, 601000);
    assert.doesNotMatch(await page.locator('#sensors .edit-actions').textContent(), /Restart required/);
    assert.equal(patches[1].patch.display.use24HourFormat, false);
    assert.equal(patches[1].patch.display.dateFormat, 'monthDay');
    assert.equal(patches[1].patch.display.views.text.text, 'SCHEMA TWENTY');
    assert.deepEqual(patches[1].patch.display.views.text.appearance.foreground, { brightness: 73 });
    assert.deepEqual(patches[1].patch.display.views.text.appearance.background, {
      type: 'animated', animation: { primaryColor: '#12AB34CD', secondaryColor: '#12345678', brightness: 71, speed: 62 }
    });
    assert.deepEqual(patches[1].patch.display.appearance.foreground, { brightness: 92 });
    assert.ok(!('scrolling' in config.display.views));
    assert.equal(patches[1].patch.device.location.searchTerm, 'Z\u00fcrich Stadt');
    assert.equal(config.schemaVersion, 22);
    assert.equal(patches[1].patch.display.pressureUnit, 'inHg');
    for (const id of ['humidity', 'pressure'])
      assert.deepEqual(patches[1].patch.display.views[id], { mode: 'off' });
    assert.deepEqual(config.device, { ...unrelated, location: { ...unrelated.location, searchTerm: 'Z\u00fcrich Stadt' } });

    await section('Display');
    await tab('Views');
    await background.getByLabel('Speed', { exact: true }).fill('83');
    await button('Discard').click();
    assert.equal(await background.getByLabel('Speed', { exact: true }).inputValue(), '62');
    assert.equal(patches.length, 2);

    await section('Services');
    await timezone.selectOption('UTC0');
    let releaseRead;
    const started = new Promise(resolve => {
      heldRead = { started: resolve, release: new Promise(release => { releaseRead = release; }) };
    });
    await button('Refresh').click();
    await started;
    await apply(() => {
      assert.equal(patches.length, 2, 'PATCH must wait for the outstanding GET');
      releaseRead();
    });
    persistence = 'saved';
    await status('Saved on device');

    await editDuration(22);
    await section('Services');
    revision++;
    config.display.sequence[timeIndex].durationMs = 23000;
    await button('Refresh').click();
    await status('Configuration changed externally.');
    assert.equal(await button('Apply').isDisabled(), true);
    await section('Display');
    assert.equal(await duration().inputValue(), '22');
    await button('Discard').click();
    await button('Reload configuration').click();
    await status('Saved on device');
    await page.waitForFunction(index => document.querySelectorAll('#display ol.edit-array input')[index]?.value === '23', timeIndex);
    assert.equal(patches.length, 3);
    assert.equal(await button('Apply').isDisabled(), true);

    await tab('Views');
    await page.getByLabel('View editor', { exact: true }).selectOption('indoor');
    const appearancePanel = page.getByText('Appearance and scrolling', { exact: true }).filter({ visible: true });
    if (!await appearancePanel.evaluate(summary => summary.parentElement.open))
      await appearancePanel.click();
    const mode = page.getByLabel('Colour mode', { exact: true }).filter({ visible: true });
    const anchor = page.getByLabel('Anchor 1 temperature', { exact: true }).filter({ visible: true });
    await mode.selectOption('temperature');
    assert.equal(await anchor.inputValue(), '10');
    await anchor.fill('17');
    assert.equal(await button('Apply').isDisabled(), true);
    await anchor.fill('11.2');
    await tab('General');
    await page.getByLabel('Temperature unit', { exact: true }).selectOption('fahrenheit');
    await tab('Views');
    assert.equal(await anchor.inputValue(), '52.2');
    assert.equal(await anchor.evaluate(input =>
      document.getElementById(input.getAttribute('aria-describedby')).textContent), '-148–302');
    await apply();
    assert.equal(patches.at(-1).patch.display.views.indoor.foregroundMode, 'temperature');
    assert.equal(patches.at(-1).patch.display.views.indoor.temperatureGradient[0].thresholdCelsius, 11.2);
    assert.equal(config.display.views.outdoor.foregroundMode, 'fixed');
    await anchor.fill('54');
    await button('Discard').click();
    assert.equal(await anchor.inputValue(), '52.2');
    assert.deepEqual(errors, []);
  } finally {
    await page.close();
  }
}

(async () => {
  const browser = await chromium.launch({ executablePath: process.env.MATRIX_CLOCK_BROWSER || undefined, headless: true });
  try {
    await check(browser);
    console.log('PASS cross-page PATCH, persistence, external conflict, Discard and Reload');
  } finally {
    await browser.close();
  }
})().catch(error => { console.error(error); process.exitCode = 1; });
