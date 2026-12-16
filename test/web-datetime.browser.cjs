'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const { chromium } = require('playwright');

const config = JSON.parse(fs.readFileSync('data_wokwi/config.json', 'utf8').replace(/^\uFEFF/, ''));
const timestamp = Date.UTC(2026, 11, 10, 18, 4, 5);
const headers = {
  ETag: '"' + 'a'.repeat(32) + '-1"',
  'X-Config-Persistence': 'saved',
  'X-Config-Restart-Required': 'false'
};

async function check(browser, locale, hour) {
  const page = await browser.newPage({ locale, timezoneId: 'Europe/Berlin' });
  const errors = [];
  config.display.pressureUnit = locale === 'en-US' ? 'inHg' : 'hPa';
  page.on('pageerror', error => errors.push(error.message));
  const ntp = {
    status: 'waiting', hasSynchronized: false, successfulSyncCount: 0,
    lastSuccessfulSyncUtc: null, syncAgeMs: null, activeSyncIntervalMs: 15000
  };
  config.device.location = { ...config.device.location, name: 'Zurich', latitude: 47.37, longitude: 8.55 };
  const sensors = {
    weather: { status: 'valid', celsius: 10, humidityPercent: 0, pressureHpa: 1018, pressureTrend: 'stable', ageMs: 2000 },
    indoorTemperature: { status: 'valid', celsius: 24, ageMs: 1000 },
    ambientLight: { status: 'disabled', lux: null, ageMs: null },
    presence: { status: 'unavailable', moving: null, stationary: null, ageMs: null }
  };
  const diagnostics = {
    freeHeapBytes: 99000, minimumFreeHeapBytes: 3000, largestFreeBlockBytes: 50000,
    littleFs: { usedBytes: 102400, totalBytes: 131072 },
    taskStackHeadroomBytes: { http: 3000, display: 1500, weather: 3300 }, ntp
  };
  let holdSystem;
  await page.clock.install({ time: timestamp });
  await page.route('http://clock.test/**', async route => {
    const { pathname } = new URL(route.request().url());
    const json = (body, headers) => route.fulfill({ json: body, headers });
    switch (pathname) {
      case '/': return route.fulfill({ path: 'web/index.html' });
      case '/api/v1/config': return json(config, headers);
      case '/api/v1/system':
        if (holdSystem) await holdSystem;
        return json({ deviceName: 'Clock', wifi: { connected: true, ipv4: '10.0.0.1' } });
      case '/api/v1/display': return json({ viewId: 'time', mode: 'manual', brightnessMode: 'manual', outputBrightness: 128 });
      case '/api/v1/sensors': return json(sensors);
      case '/api/v1/diagnostics': return json(diagnostics);
      default: return pathname.startsWith('/web/') ? route.fulfill({ path: pathname.slice(1) }) : route.abort();
    }
  });
  try {
    await page.goto('http://clock.test/#dashboard');
    const dashboard = page.locator('#dashboard');
    const cards = dashboard.locator('.panel');
    assert.deepEqual(await cards.locator('h2').allTextContents().then(labels => labels.map(label => label.trim())),
      ['Display', 'Sensors', 'Date & Time', 'Weather', 'Network', 'Configuration']);
    assert.deepEqual(await cards.locator('h2 a').evaluateAll(links => links.map(link => link.hash)),
      ['#display', '#sensors', '#services', '#clock-weather', '#system-network', '#system']);
    assert.deepEqual(await dashboard.locator('.panel').nth(3).locator('dt').allTextContents()
      .then(labels => labels.map(label => label.trim())),
    ['Weather status', 'Outdoor temperature', 'Outdoor humidity', 'Atmospheric pressure',
      'Pressure trend (3 h)', 'Resolved location', 'Sample age']);
    const columns = () => cards.evaluateAll(nodes => nodes.map(node => node.getBoundingClientRect().left));
    await page.setViewportSize({ width: 1280, height: 900 });
    let positions = await columns();
    assert.equal(positions[0], positions[2]);
    assert.ok(positions[1] > positions[0]);
    await page.setViewportSize({ width: 360, height: 760 });
    positions = await columns();
    assert.ok(positions.every(left => left === positions[0]));
    assert.equal(await dashboard.locator('svg:not([aria-hidden="true"])').count(), 0);
    assert.equal(await dashboard.getByRole('img').count(), 0);
    assert.ok(await dashboard.locator('use[href="#icon-clock"]').evaluate(use => use.getBBox().width > 0));
    const value = name => page.locator('[data-value="' + name + '"]').first();
    const expect = (name, text) => value(name).getByText(text, { exact: true }).waitFor();
    await expect('ntp', 'Waiting');
    assert.equal(await value('ntp-time').textContent(), '\u2014');
    assert.equal(await value('ntp-age').textContent(), '\u2014');
    await expect('weather-location', 'Zurich');
    await expect('weather', 'Valid');
    await expect('humidity', '0%');
    await expect('pressure', locale === 'en-US' ? '30.1 inHg' : '1018 hPa');
    await expect('trend', 'Stable');
    await expect('outdoor-age', '2 s');
    await expect('light', 'Disabled');
    await expect('presence', 'Unavailable');
    for (const [name, icon] of [['indoor', 'success'], ['light', 'unavailable'], ['presence', 'error']]) {
      assert.equal(await dashboard.locator(`[data-status-icon="${name}"]`).getAttribute('href'), '#icon-' + icon);
      assert.ok(await value(name).locator('..').getAttribute('title'));
    }
    assert.equal(await page.locator('[data-status-icon="connection"]').getAttribute('href'), '#icon-success');
    assert.match(await value('outdoor').textContent(), /10.*C/);
    assert.equal(await dashboard.locator('[data-value="ntp-count"]').count(), 0);

    Object.assign(ntp, { status: 'synchronized', hasSynchronized: true, successfulSyncCount: 2,
      lastSuccessfulSyncUtc: timestamp / 1000, syncAgeMs: 7000 });
    await page.clock.runFor(11000);
    await expect('ntp', 'Synchronized');
    await expect('ntp-age', '7 s');
    assert.match(await value('ntp-time').textContent(), hour);
    assert.match(await value('diagnostics-time').textContent(), hour);
    assert.equal(await value('ntp-time').textContent(),
      await page.evaluate(ms => new Date(ms).toLocaleString(), timestamp));
    const effective = await page.evaluate(() => new Intl.DateTimeFormat(undefined, { timeStyle: 'medium' }).resolvedOptions());
    assert.equal(effective.locale, locale);
    assert.equal(effective.timeZone, 'Europe/Berlin');
    assert.equal(effective.hour12, locale === 'en-US');
    console.log(locale + ' effective hour cycle: ' + effective.hourCycle);
    assert.equal(await dashboard.locator('[data-status-icon="ntp"]').getAttribute('href'), '#icon-success');
    Object.assign(sensors.weather, { status: 'stale', celsius: null, humidityPercent: null,
      pressureHpa: null, pressureTrend: 'unknown', ageMs: 7200000 });

    Object.assign(ntp, { status: 'overdue', syncAgeMs: 31000 });
    await page.clock.runFor(11000);
    await expect('ntp', 'Overdue');
    await expect('ntp-age', '31 s');
    await expect('weather', 'Stale');
    for (const key of ['humidity', 'pressure', 'trend']) await expect(key, '\u2014');
    assert.equal(await value('outdoor').textContent(), '\u2014');
    assert.equal(await dashboard.locator('[data-status-icon="weather"]').getAttribute('href'), '#icon-warning');
    for (const state of ['invalid', 'unavailable', 'disabled']) {
      sensors.weather.status = state;
      sensors.weather.ageMs = null;
      await page.clock.runFor(6000);
      await expect('weather', state[0].toUpperCase() + state.slice(1));
      assert.equal(await value('outdoor-age').textContent(), '\u2014');
    }
    const servicesLink = page.getByRole('link', { name: 'Services', exact: true });
    await servicesLink.click();
    const services = page.locator('#services');
    await services.getByRole('heading', { name: 'Services', exact: true }).waitFor();
    assert.equal(await servicesLink.getAttribute('aria-current'), 'page');
    await services.getByLabel('Timezone (standard UTC offset)').waitFor();
    await services.getByLabel('Country code', { exact: false }).waitFor();
    assert.equal(await services.getByText('Weather', { exact: true }).count(), 1);
    const term = services.getByLabel('City or postal code', { exact: true });
    await term.waitFor();
    assert.equal(await term.getAttribute('maxlength'), '63');
    assert.equal(await services.getByText('City names are recommended. Postal code availability varies by country.', { exact: true }).count(), 1);
    assert.ok(await term.evaluate(input => input.getBoundingClientRect().right <= innerWidth));
    assert.doesNotMatch(await services.textContent(), /Resolved location|Location unresolved|Zurich/);
    await page.evaluate(() => { location.hash = '#clock-weather'; });
    await services.getByRole('heading', { name: 'Services', exact: true }).waitFor();
    assert.equal(await servicesLink.getAttribute('aria-current'), 'page');
    await page.locator('.navigation a[href="#system"]').click();
    const system = page.locator('#system');
    await system.getByText('LittleFS used', { exact: true }).waitFor();
    assert.doesNotMatch(await system.textContent(), /Date and time synchronization|Successful syncs|Active sync interval/);
    assert.equal(await system.locator('[data-value="ntp"]').count(), 0);
    await page.locator('.navigation a[href="#dashboard"]').click();

    Object.assign(ntp, { status: 'simulated', hasSynchronized: false, successfulSyncCount: 0,
      lastSuccessfulSyncUtc: null, syncAgeMs: null, activeSyncIntervalMs: null });
    await page.clock.runFor(11000);
    await expect('ntp', 'Simulated');
    assert.equal(await value('ntp-time').textContent(), '\u2014');
    if (locale === 'en-US') {
      let releaseSystem;
      holdSystem = new Promise(resolve => { releaseSystem = resolve; });
      try {
        await page.getByRole('button', { name: 'Refresh', exact: true }).click();
        const refreshing = page.getByRole('button', { name: 'Refreshing…', exact: true });
        await refreshing.waitFor();
        assert.equal(await refreshing.getAttribute('aria-busy'), 'true');
        await refreshing.evaluate(button => { button.click(); button.click(); });
      } finally {
        releaseSystem();
        holdSystem = null;
      }
      await page.getByRole('button', { name: 'Refresh', exact: true }).waitFor();
      // Keep a Services draft while the device accepts new locations.
      await servicesLink.click();
      const postal = services.getByLabel('City or postal code', { exact: true });
      await postal.fill('4000');
      const refreshButton = page.getByRole('button', { name: 'Refresh', exact: true });
      await refreshButton.click();
      await refreshButton.waitFor();
      assert.equal(await postal.inputValue(), '4000');
      await page.locator('.navigation a[href="#dashboard"]').click();
      await dashboard.getByRole('heading', { name: 'Dashboard', exact: true }).waitFor();
      await expect('weather-location', 'Zurich');
      let revision = 1;
      const acceptedLocation = (searchTerm, name) => {
        Object.assign(config.device.location, {
          searchTerm, name, latitude: name ? 46.95 : null, longitude: name ? 7.45 : null
        });
        headers.ETag = '"' + 'a'.repeat(32) + '-' + ++revision + '"';
      };
      acceptedLocation('9999', '');
      sensors.weather.status = 'unavailable';
      await page.clock.runFor(6500);
      await expect('weather-location', '\u2014');
      await expect('weather', 'Unavailable');
      acceptedLocation('3000', '');
      config.services.weather.enabled = false;
      sensors.weather.status = 'disabled';
      await page.clock.runFor(6500);
      await expect('weather', 'Disabled');
      await expect('weather-location', '\u2014');
      config.services.weather.enabled = true;
      acceptedLocation('3000', 'Bern');
      Object.assign(sensors.weather, { status: 'valid', celsius: 8, ageMs: 500 });
      await page.clock.runFor(6500);
      await expect('weather-location', 'Bern');
      acceptedLocation('1003', '');
      await page.clock.runFor(6500);
      await expect('weather-location', '\u2014');
      acceptedLocation('1003', 'Lausanne');
      await page.clock.runFor(6500);
      await expect('weather-location', 'Lausanne');
      assert.equal(new URL(page.url()).hash, '#dashboard');
      await servicesLink.click();
      assert.equal(await postal.inputValue(), '4000');
      await services.locator('.edit-actions [role=status]').filter({ hasText: 'Configuration changed externally.' }).waitFor();
      assert.equal(await services.getByRole('button', { name: 'Apply', exact: true }).isDisabled(), true);
      console.log('PASS Dashboard location refresh and external ETag draft protection');
    }
    assert.deepEqual(errors, []);
    console.log('PASS diagnostics polling and browser-local timestamps in ' + locale);
  } finally {
    await page.close();
  }
}

(async () => {
  const browser = await chromium.launch({
    executablePath: process.env.MATRIX_CLOCK_BROWSER || undefined,
    headless: true, args: ['--no-first-run', '--disable-background-networking']
  });
  try {
    await check(browser, 'en-US', /7:04:\d\d\s*PM/);
    await check(browser, 'en-GB', /19:04:\d\d/);
    await check(browser, 'de-CH', /19:04:\d\d/);
  } finally {
    await browser.close();
  }
})().catch(error => { console.error(error); process.exitCode = 1; });
