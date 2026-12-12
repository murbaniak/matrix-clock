'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const { chromium } = require('playwright');

async function check(browser) {
  const config = JSON.parse(fs.readFileSync('data_wokwi/config.json', 'utf8').replace(/^\uFEFF/, ''));
  const page = await browser.newPage();
  page.setDefaultTimeout(10000);
  const posts = [], errors = [];
  let boot = 'a', uptimeMs = 1000, navigations = 0, reply, recover, holdRead, held = false;
  page.on('pageerror', error => errors.push(error.message));
  await page.route('http://clock.test/**', async route => {
    const request = route.request();
    const path = new URL(request.url()).pathname;
    if (path === '/') {
      navigations++;
      return route.fulfill({ path: 'data_wokwi/web/index.html' });
    }
    if (path.startsWith('/web/')) return route.fulfill({ path: 'data_wokwi' + path });
    if (request.method() === 'POST') {
      assert.equal(held, false, 'POST overlapped a held polling request');
      assert.equal(request.headers()['content-type'], 'application/json');
      posts.push([path.split('/').at(-1), request.postDataJSON()]);
      return reply(route);
    }
    if (path.endsWith('/system')) return route.fulfill({ json: {
      deviceName: 'Clock', uptimeMs, wifi: { connected: true, ipv4: '10.0.0.1' }
    } });
    if (path.endsWith('/config')) {
      if (recover) return recover(route);
      if (holdRead) {
        held = true;
        await holdRead;
        held = false;
      }
      return route.fulfill({ json: config, headers: {
        ETag: '"' + boot.repeat(32) + '-1"',
        'X-Config-Persistence': 'pending', 'X-Config-Restart-Required': 'false'
      } });
    }
    return route.fulfill({ json: {} });
  });

  try {
    await page.clock.install();
    await page.goto('http://clock.test/#system-administration');
    const uptime = text => page.locator('[data-value=uptime]').filter({ hasText: text }).waitFor();
    await uptime(/^1s$/);
    uptimeMs = 110000;
    await page.clock.fastForward(10100);
    await uptime(/^1m 50s$/);
    uptimeMs = 93784000;
    await page.getByRole('button', { name: 'Refresh status' }).click();
    await uptime(/^1d 2h 03m 04s$/);

    const card = name => page.locator('.administration .dashboard').getByRole('button', { name, exact: true });
    const dialog = page.getByRole('dialog');
    const status = text => page.locator('#admin-status').filter({ hasText: text }).waitFor();
    const confirm = name => dialog.getByRole('button', { name, exact: true });
    const send = async name => {
      await card(name).click();
      await confirm(name).click();
    };
    const password = dialog.getByLabel('New password', { exact: true });
    const match = dialog.getByLabel('Confirm password', { exact: true });
    const changeCard = card('Change password');
    const restartCard = card('Restart device');
    assert.equal((await changeCard.boundingBox()).y, (await restartCard.boundingBox()).y);
    await page.setViewportSize({ width: 320, height: 640 });
    await changeCard.focus();
    await page.keyboard.press('Enter');
    assert.equal(await confirm('Cancel').evaluate(node => node === document.activeElement), true);
    const bounds = await dialog.boundingBox();
    assert.ok(bounds.x >= 16 && bounds.x + bounds.width <= 304);
    const firstField = await password.boundingBox(), secondField = await match.boundingBox();
    assert.equal(firstField.x, secondField.x);
    assert.equal(firstField.width, secondField.width);
    assert.ok(firstField.y < secondField.y);
    assert.equal(firstField.height, 40);
    assert.equal(secondField.height, 40);
    assert.ok(bounds.height < 380, 'password dialog stays compact at 320px');
    const gaps = await dialog.evaluate(node => {
      const [first, second, visibility] = node.querySelectorAll('fieldset label');
      const labelText = label => {
        const range = document.createRange();
        range.selectNodeContents(label.firstChild);
        return range.getBoundingClientRect();
      };
      const input = label => label.querySelector('input').getBoundingClientRect();
      return [
        [input(first).top - labelText(first).bottom, 4, 6],
        [input(second).top - labelText(second).bottom, 4, 6],
        [labelText(second).top - input(first).bottom, 12, 16],
        [input(visibility).top - input(second).bottom, 12, 16],
        [node.querySelector('.dialog-actions').getBoundingClientRect().top - input(visibility).bottom, 16, 20]
      ];
    });
    for (const [gap, min, max] of gaps)
      assert.ok(gap >= min && gap <= max, `Rendered gap ${gap}px outside ${min}–${max}px`);
    for (const [first, second, expectedFocus] of [
      ['', '', password], ['é', 'é', password], ['A'.repeat(65), 'A'.repeat(65), password],
      ['A', '', match], ['A', 'B', match]
    ]) {
      await password.fill(first);
      await match.fill(second);
      await confirm('Change password').click();
      assert.equal(await dialog.isVisible(), true);
      assert.equal(await expectedFocus.evaluate(node => node === document.activeElement), true);
    }
    await dialog.getByLabel('Show passwords').check();
    assert.equal(await password.getAttribute('type'), 'text');
    assert.equal(await match.getAttribute('type'), 'text');
    await confirm('Cancel').click();
    await card('Change password').click();
    assert.equal(await password.inputValue(), '');
    assert.equal(await password.getAttribute('type'), 'password');
    await page.keyboard.press('Escape');
    assert.equal(await changeCard.evaluate(node => node === document.activeElement), true);
    for (const action of ['Restart device', 'Factory reset']) {
      await card(action).click();
      const cancel = confirm('Cancel');
      assert.equal(await cancel.evaluate(node => node === document.activeElement), true);
      assert.ok((await cancel.boundingBox()).x < (await confirm(action).boundingBox()).x);
      assert.equal(await dialog.evaluate(node => getComputedStyle(node).borderTopColor), 'rgb(54, 68, 82)');
      assert.equal(await confirm(action).evaluate(node => getComputedStyle(node).color),
        action === 'Factory reset' ? 'rgb(255, 173, 171)' : 'rgb(136, 226, 207)');
      assert.equal(await cancel.evaluate(node => getComputedStyle(node).color), 'rgb(238, 244, 248)');
      if (action === 'Factory reset') await page.keyboard.press('Enter');
      else await confirm('Close').click();
      await dialog.waitFor({ state: 'hidden' });
    }
    assert.deepEqual(posts, []);
    await page.setViewportSize({ width: 1280, height: 720 });

    await page.getByRole('link', { name: 'Display', exact: true }).click();
    const timeout = page.getByLabel('Manual view timeout (s)', { exact: true });
    await timeout.fill('9');
    await page.getByRole('link', { name: 'System', exact: true }).click();
    for (const action of ['Change password', 'Restart device', 'Factory reset']) {
      await card(action).click();
      await status(action === 'Factory reset' ? /^Discard unsaved/ : /^Apply or discard unsaved/);
      assert.equal(await dialog.isVisible(), false);
    }
    await page.getByRole('link', { name: 'Display', exact: true }).click();
    await page.getByRole('button', { name: 'Discard', exact: true }).click();
    await page.getByRole('link', { name: 'System', exact: true }).click();

    const change = async () => {
      await card('Change password').click();
      await password.fill(' A:! ');
      await match.fill(' A:! ');
      await confirm('Change password').click();
    };
    reply = route => route.fulfill({ status: 500, json: {
      error: { code: 'persistence_failed', message: 'Password could not be saved' }
    } });
    let releaseRead;
    holdRead = new Promise(resolve => { releaseRead = resolve; });
    await page.getByRole('button', { name: /refresh/i }).click();
    await page.waitForFunction(() => activeRequest === 'config');
    await change();
    assert.equal(await card('Change password').isDisabled(), true);
    assert.deepEqual(posts, []);
    holdRead = null;
    releaseRead();
    await status('Password could not be saved');
    assert.deepEqual(posts.at(-1), ['password', { newPassword: ' A:! ' }]);

    reply = route => route.abort();
    await change();
    await status('Request outcome unknown');
    assert.equal(navigations, 1);
    assert.equal(posts.length, 2);
    reply = route => route.fulfill({ status: 204 });
    await change();
    await status('Password changed');
    await page.waitForNavigation();
    assert.equal(navigations, 2, 'The browser reloaded the protected document');

    const accepted = route => route.fulfill({ status: 202, json: { status: 'accepted', operationId: 1 } });
    reply = accepted;
    await send('Restart device');
    await status('Restarting');
    assert.deepEqual(posts.at(-1), ['restart', { confirm: 'restart' }]);
    await page.waitForResponse(response => response.url().endsWith('/config'));
    assert.equal(await card('Restart device').isDisabled(), true, 'Same boot is insufficient');
    boot = 'b';
    uptimeMs = 1000;
    await status('Restart complete');
    await uptime(/^1s$/);
    assert.equal(await card('Restart device').isEnabled(), true);

    reply = route => route.fulfill({ status: 409, json: { error: {
      code: 'operation_conflict', message: 'System command in progress'
    } } });
    await send('Restart device');
    await status('System command in progress');
    assert.equal(await card('Restart device').isEnabled(), true);

    reply = route => route.fulfill({ status: 503, json: { error: { code: 'outcome_unknown' } } });
    await send('Restart device');
    await status('Request outcome unknown');
    const restartCount = posts.length;
    await page.clock.fastForward(46000);
    await status('New boot not verified');
    assert.equal(posts.length, restartCount);
    assert.equal(await card('Restart device').isEnabled(), true);

    reply = route => { recover = request => request.fulfill({ status: 401 }); return accepted(route); };
    await send('Factory reset');
    await status(/^Factory reset accepted\. Find the current address of the clock and reopen System with default administrator credentials\.$/);
    await status(/Authentication required.*default administrator credentials/);
    assert.deepEqual(posts.at(-1), ['factory-reset', { confirm: 'factory-reset' }]);
    recover = null;
    await page.getByRole('button', { name: /refresh/i }).click();
    reply = route => { recover = request => request.abort(); return accepted(route); };
    await send('Factory reset');
    await status('Factory reset accepted');
    await page.waitForEvent('requestfailed', request => request.url().endsWith('/config'));
    assert.equal(await card('Factory reset').isDisabled(), true);
    await page.clock.fastForward(46000);
    await status(/New boot not verified.*default administrator credentials/);
    assert.equal(await card('Factory reset').isEnabled(), true);
    assert.deepEqual(errors, []);
  } finally {
    await page.close();
  }
}

(async () => {
  const browser = await chromium.launch({ executablePath: process.env.MATRIX_CLOCK_BROWSER || undefined });
  try {
    await check(browser);
    console.log('Web administration browser checks passed (mocked HTTP responses and authentication).');
  } finally {
    await browser.close();
  }
})().catch(error => { console.error(error); process.exitCode = 1; });
