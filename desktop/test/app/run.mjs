// Drives the real app with the real engine and stand-in models. They see somebody
// standing in the bright picture of the room and lying in the dim one. Needs ../build:
//   npm run test:app            (without a screen: xvfb-run -a npm run test:app)
// With ZONEGUARD_APP=/opt/ZoneGuard/zoneguard it tests the installed app instead:
//   ZONEGUARD_APP=... node test/app/run.mjs
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { createServer } from 'node:http';
import { cpSync, existsSync, mkdirSync, mkdtempSync, readdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';
import { _electron } from 'playwright-core';
import { makeAvi } from './avi.mjs';

const here = import.meta.dirname;
const root = resolve(here, '../..');
const output = join(here, 'output');
const folder = mkdtempSync(join(tmpdir(), 'zoneguard-app-'));
const installed = process.env.ZONEGUARD_APP;
const engine = resolve(process.env.ZONEGUARD_ENGINE ?? join(root, '../build/zoneguard-engine'));
assert(installed || existsSync(engine), `Build the engine first, it is not at ${engine}`);
mkdirSync(output, { recursive: true });

const standing = readFileSync(join(here, 'room.jpg'));
const lying = readFileSync(join(here, 'room-dim.jpg'));
/** Somebody who falls after a while, or never. */
const video = (name, seconds, fallsAfter = 1) => {
  const path = join(folder, name);
  writeFileSync(path, makeAvi((number) => (number < fallsAfter * 25 ? standing : lying), { width: 756, height: 568, fps: 25, frames: seconds * 25 }));
  return path;
};
const long = video('living-room.avi', 300);
const calm = video('pool.avi', 60, Infinity);
const kitchen = video('kitchen.avi', 60, Infinity);
const short = video('short.avi', 3);

// Chromium's sandbox does not work as root. On GitHub's computers it only works
// after the installer has set it up.
const noSandbox = process.getuid?.() === 0 || (!!process.env.CI && !installed);

let app;
let page;
const errors = [];

async function open(models = 'clean') {
  const { ZONEGUARD_ENGINE, ZONEGUARD_MODELS_DIR, ...env } = process.env;
  app = await _electron.launch({
    args: [...(noSandbox ? ['--no-sandbox'] : []), ...(installed ? [] : [root])],
    ...(installed && { executablePath: installed }),
    colorScheme: null, // otherwise the theme is always light here
    env: {
      ...env,
      ...(!installed && { ZONEGUARD_ENGINE: engine }),
      ...(models && { ZONEGUARD_MODELS_DIR: resolve(root, '../tests/data', models) }),
      XDG_DATA_HOME: join(folder, 'data'),
      ZONEGUARD_SETTINGS: join(folder, 'settings.json'),
      ZONEGUARD_USER_DATA: join(folder, 'user'),
    },
  });
  page = await app.firstWindow();
  watch(page);
  await page.locator('.title-bar').waitFor();
}
function watch(window) {
  window.setDefaultTimeout(10_000);
  window.on('pageerror', (error) => errors.push(String(error)));
  window.on('console', (message) => message.type() === 'error' && errors.push(message.text()));
}

const button = (name, where = page) => where.getByRole('button', { name, exact: true });
const mode = (value, where = page) => where.locator(`.title-bar[data-mode="${value}"]`).waitFor();
const text = (value, where = page) => where.getByText(value).first().waitFor();
const shot = (name, where = page) =>
  where.screenshot({ path: join(output, `${name}.png`), animations: 'disabled' });
const saved = () => JSON.parse(readFileSync(join(folder, 'settings.json'), 'utf8'));
const pictures = () => {
  const path = join(folder, 'user/history/pictures');
  return existsSync(path) ? readdirSync(path) : [];
};
const background = () =>
  page.locator('.window').evaluate((element) => getComputedStyle(element).backgroundColor);
async function start(path) {
  await page.getByRole('radio', { name: 'Video file' }).click();
  await page.getByLabel('Path of the video').fill(path);
  await button('Start').click();
}
/** Clicks on the picture, in parts of its width and height. */
async function click(x, y, options) {
  const box = await page.getByTestId('picture').boundingBox();
  await page.mouse.click(box.x + x * box.width, box.y + y * box.height, options);
}
async function eventually(check, what) {
  for (let i = 0; i < 100; i++) {
    if (await check()) return;
    await new Promise((done) => setTimeout(done, 100));
  }
  assert.fail(`Never happened: ${what}`);
}
async function step(name, action) {
  try {
    await action();
    console.log(`ok   ${name}`);
  } catch (error) {
    await shot('failed').catch(() => {});
    console.error(`FAIL ${name}`);
    throw error;
  }
}

try {
  if (installed) {
    await step('the installed app has its own models folder', async () => {
      await open(null);
      await text(join(folder, 'data/ZoneGuard-AI/models/detector.onnx'));
      const models = join(folder, 'data/ZoneGuard-AI/models');
      await app.evaluate(({ shell }) => {
        shell.openPath = async (path) => void (globalThis.openedPath = path);
      });
      await button('Open folder').click();
      await eventually(() => app.evaluate(() => globalThis.openedPath).then((path) => path === models), 'opened');
      assert(existsSync(models));
      await app.close();
    });
  }

  await step('missing models are explained and Start is off', async () => {
    await open('nothing');
    await mode('lost');
    await text('Fall detection needs its models');
    assert(await button('Start').isDisabled());
    await text('The file is missing');
    await shot('missing-models');
    await app.close();
  });

  await step('somebody who only stands there raises no alert', async () => {
    await open();
    await start(calm);
    await mode('monitoring');
    await page.locator('.person').waitFor();
    await page.waitForTimeout(6000);
    await mode('monitoring');
    await app.close();
  });

  await step('a model that does not fit is explained', async () => {
    const models = join(folder, 'swapped');
    cpSync(resolve(root, '../tests/data/clean'), models, { recursive: true });
    cpSync(join(models, 'pose.onnx'), join(models, 'detector.onnx'));
    await open(models);
    await mode('lost');
    await text('detector.manifest.json says 1 x 3 x 512 x 512');
    assert(await button('Start').isDisabled());
    await shot('wrong-model');
    await app.close();
  });

  await step('a file that does not exist', async () => {
    await open();
    await mode('stopped');
    await start(join(folder, 'missing.avi'));
    await text('Cannot open source');
    await mode('stopped');
  });

  await step('a video that ends', async () => {
    await start(short);
    await mode('alarm');
    await button('Acknowledge').click();
    await text('The video has ended.');
  });

  await step('pictures are only saved after they are switched on', async () => {
    assert.deepEqual(pictures(), []);
    await button('Settings').click();
    await page.getByRole('switch', { name: 'Save a picture of falls' }).click();
    await text('Only use this if the people you film agree.');
    await button('Close settings').click();
  });

  await step('a fall turns the bar red', async () => {
    await start(long);
    await mode('alarm');
    await text(/^Full picture, Person \d+, \d\d:\d\d:\d\d/);
    await page.locator('.person.alarm').waitFor();
    await shot('alarm');
  });

  await step('the pose is drawn on the body, and can be switched off', async () => {
    await page.locator('.pose.alarm .bone').last().waitFor({ state: 'attached' });
    assert((await page.locator('.pose').first().locator('.joint').count()) >= 10);
    await shot('pose');
    await button('Settings').click();
    const pose = page.getByRole('switch', { name: 'Show the body pose' });
    await pose.click();
    await eventually(async () => (await page.locator('.pose').count()) === 0, 'no pose');
    await pose.click();
    await page.locator('.pose').first().waitFor({ state: 'attached' });
    await button('Close settings').click();
  });

  await step('the picture is really drawn', async () => {
    const [red, green, blue] = await page.locator('canvas').evaluate((canvas) => {
      const { data } = canvas.getContext('2d').getImageData(40, 40, 1, 1);
      return [...data];
    });
    assert(red > 100 && green > 100 && blue > 80, `Not the test picture: ${red} ${green} ${blue}`);
  });

  await step('the saved picture of the fall', async () => {
    await eventually(() => pictures().length > 0, 'a picture was saved');
    await button('Picture').first().click();
    const picture = page.locator('.saved-picture canvas');
    await eventually(() => picture.evaluate((canvas) => canvas.width === 756), 'the picture is shown');
    const red = await picture.evaluate((canvas) => canvas.getContext('2d').getImageData(40, 40, 1, 1).data[0]);
    assert(red > 100, `Not the test picture: ${red}`);
    await shot('saved-picture');
    await button('Close picture').click();
    await picture.waitFor({ state: 'detached' });
  });

  await step('acknowledging in the mini window', async () => {
    await button('Mini window').click();
    let mini;
    await eventually(() => (mini = app.windows().find((window) => window !== page)), 'mini window');
    watch(mini);
    await mode('alarm', mini);
    await mini.locator('canvas').waitFor();
    await shot('mini', mini);
    const visible = () =>
      app.evaluate(({ BrowserWindow }) =>
        BrowserWindow.getAllWindows().filter((window) => window.isVisible()).length,
      );
    await eventually(async () => (await visible()) === 1, 'only the mini window is visible');
    await button('Acknowledge', mini).click();
    await mini.getByRole('status').waitFor();
    await button('Back to full window', mini).click();
    await eventually(() => app.windows().length === 1, 'the mini window is gone');
  });

  await step('drawing a zone in a corner ends the alerts', async () => {
    await page.getByRole('radio', { name: 'Zones' }).click();
    await button('Add zone').click();
    for (const [x, y] of [[0.05, 0.1], [0.3, 0.1], [0.3, 0.4]]) await click(x, y);
    await click(0.05, 0.4);
    assert.equal(await page.locator('.handle').count(), 4);
    await page.keyboard.press('Control+z');
    assert.equal(await page.locator('.handle').count(), 3);
    await click(0.05, 0.4);
    await page.getByLabel('Name').fill('Window');
    await shot('draw');
    await button('Finish').click();
    await text('Zone saved');
    if (await button('Acknowledge').isVisible()) await button('Acknowledge').click();
    await mode('monitoring');
    await text('living-room.avi, 1 zone on');
    await page.waitForTimeout(6000); // longer than the repeat time
    await mode('monitoring');
  });

  await step('changing the shape, with crossing lines refused', async () => {
    await page.getByRole('button', { name: /^Window/ }).click();
    await button('Edit shape').click();
    const picture = await page.getByTestId('picture').boundingBox();
    const drag = async (index, x, y) => {
      const handle = await page.locator('.handle').nth(index).boundingBox();
      await page.mouse.move(handle.x + 14, handle.y + 14);
      await page.mouse.down();
      await page.mouse.move(picture.x + x * picture.width, picture.y + y * picture.height, { steps: 5 });
      await page.mouse.up();
    };
    await drag(0, 0.5, 0.25);
    await text('Lines can’t cross');
    assert(await button('Finish').isDisabled());
    await shot('crossing');
    await button('Undo').click();
    await drag(1, 0.95, 0.1);
    await drag(2, 0.95, 0.995);
    await drag(3, 0.05, 0.995); // now the person is inside
    await click(0.3, 0.1);
    assert.equal(await page.locator('.handle').count(), 5);
    await page.locator('.handle').nth(1).click({ button: 'right' });
    assert.equal(await page.locator('.handle').count(), 4);
    await button('Finish').click();
    await mode('alarm');
    await text(/^Window, Person \d+, /);
    await shot('zone-alarm');
  });

  await step('type, switch, delete and undo', async () => {
    await page.getByRole('radio', { name: 'Ignore' }).click();
    await eventually(() => page.getByRole('radio', { name: 'Ignore' }).isChecked(), 'ignored');
    await button('Acknowledge').click();
    await mode('monitoring');
    await text('living-room.avi, full picture except ignored areas');
    await page.getByRole('radio', { name: 'Monitor' }).click();
    await page.getByRole('switch', { name: 'Window zone' }).click();
    if (await button('Acknowledge').isVisible()) await button('Acknowledge').click();
    await mode('zonesOff');
    await button('Delete').click();
    await text('No zones yet');
    await button('Undo').click();
    await page.getByRole('switch', { name: 'Window zone' }).waitFor();
  });

  await step('settings', async () => {
    if (await button('Acknowledge').isVisible()) await button('Acknowledge').click();
    await button('Settings').click();
    await button('Send test alert').click();
    const lying = page.getByLabel('Alert after lying for');
    await lying.fill('99999');
    await lying.press('Enter');
    assert.equal(await lying.inputValue(), '3600');
    await page.getByRole('switch', { name: 'Alarm sound' }).click();
    for (const [name, color] of [['Dark', 'rgb(22, 23, 21)'], ['Light', 'rgb(241, 243, 240)']]) {
      await page.getByRole('radio', { name }).click();
      await eventually(async () => (await background()) === color, `${name} theme`);
      await shot(`settings-${name.toLowerCase()}`);
    }
    await button('Close settings').click();
    await page.getByRole('radio', { name: 'Alerts' }).click();
    await text('Test alert');
    await button('False alarm').first().click();
    await button('It was real').waitFor();
    await shot('alerts-light');
  });

  await step('a test alert reaches the phone server, at the second attempt', async () => {
    const received = [];
    const server = createServer(async (request, response) => {
      let body = '';
      for await (const part of request) body += part;
      received.push(JSON.parse(body));
      response.writeHead(received.length === 1 ? 503 : 200).end();
    });
    await new Promise((done) => server.listen(0, '127.0.0.1', done));
    try {
      await button('Settings').click();
      await page.getByRole('switch', { name: 'Send alerts to a phone' }).click();
      const address = page.getByLabel('Server');
      await address.fill('not an address');
      await address.press('Enter');
      await eventually(async () => (await address.inputValue()) === 'https://ntfy.sh', 'refused');
      const local = `http://127.0.0.1:${server.address().port}`;
      await address.fill(`${local}/`);
      await address.press('Enter');
      await eventually(async () => (await address.inputValue()) === local, 'accepted');
      await button('Send test alert').click();
      await text('The server refused it (503). Trying again…');
      await text(/^Sent at/);
      const topic = await page.locator('.phone code').textContent();
      assert.match(topic, /^zoneguard-[a-z2-9]{20}$/);
      assert.equal(received.length, 2);
      assert.deepEqual(received[0], received[1]);
      assert.deepEqual(Object.keys(received[1]).sort(), ['message', 'priority', 'title', 'topic']);
      assert.equal(received[1].topic, topic);
      assert.match(received[1].message, /^Phone alerts work, \d\d:\d\d$/);
      await page.getByText('Send alerts to a phone').scrollIntoViewIfNeeded();
      await shot('phone');
      await page.getByRole('switch', { name: 'Send alerts to a phone' }).click();
      await button('Send test alert').click();
      await page.waitForTimeout(500);
      assert.equal(received.length, 2);
      await button('Close settings').click();
    } finally {
      server.close();
    }
  });

  await step('monitoring goes on after the engine crashed', async () => {
    const pid = () => execFileSync('pgrep', ['-P', String(app.process().pid), '-f', 'zoneguard-engine']);
    const before = String(pid());
    process.kill(Number(before), 'SIGKILL');
    await mode('lost');
    await shot('restarting');
    await mode('zonesOff');
    assert.notEqual(String(pid()), before);
    await page.locator('canvas:not(.faded)').waitFor();
  });

  await step('closing asks while monitoring', async () => {
    const answer = (response) =>
      app.evaluate(({ dialog }, value) => {
        dialog.showMessageBox = async () => ({ response: value, checkboxChecked: false });
      }, response);
    const visible = () =>
      app.evaluate(({ BrowserWindow }) => BrowserWindow.getAllWindows()[0].isVisible());
    await answer(2);
    await button('Close').click();
    await page.waitForTimeout(300);
    assert(await visible());
    await answer(0);
    await button('Close').click();
    await eventually(async () => !(await visible()), 'the window is hidden');
    await app.evaluate(({ app: self }) => self.emit('second-instance'));
    await eventually(visible, 'the window is back');
  });

  await step('zones can be drawn on the last picture after Stop', async () => {
    await button('Stop').click();
    await mode('stopped');
    await page.getByRole('radio', { name: 'Zones' }).click();
    await button('Add zone').click();
    await page.locator('canvas').waitFor();
    await button('Cancel').click();
    await text('Choose what to monitor');
  });

  await step('closing while stopped ends everything, and all is saved', async () => {
    const child = app.process();
    const ended = new Promise((done) => child.once('exit', done));
    await button('Close').click();
    await ended;
    const settings = saved();
    const [zone] = Object.values(settings.zones).flat();
    assert.equal(zone.name, 'Window');
    assert.equal(zone.enabled, false);
    assert.equal(settings.fall.lyingAlertMs, 3_600_000);
    assert.equal(settings.alerts.sound, false);
    await open();
    await mode('stopped');
    const path = page.getByLabel('Path of the video');
    await eventually(async () => (await path.inputValue()) === long, 'the last video is filled in');
    assert.equal(await background(), 'rgb(241, 243, 240)');
    await text('Today');
    await button('It was real').waitFor();
    await shot('start-light');
  });

  await step('exporting and deleting the history', async () => {
    const table = join(folder, 'alerts.csv');
    await app.evaluate(({ dialog }, filePath) => {
      dialog.showSaveDialog = async () => ({ canceled: false, filePath });
      dialog.showMessageBox = async () => ({ response: 1, checkboxChecked: false });
    }, table);
    await button('Export').click();
    await eventually(() => existsSync(table), 'the table was written');
    const rows = readFileSync(table, 'utf8').trim().split('\r\n');
    assert(rows.length > 3);
    assert(rows.some((row) => /"Fall detected","","Window, Person \d+","living-room.avi"/.test(row)), rows.join('\n'));
    await button('Delete all').click(); // answered with Cancel
    await page.waitForTimeout(300);
    assert(pictures().length > 0);
    await app.evaluate(({ dialog }) => {
      dialog.showMessageBox = async () => ({ response: 0, checkboxChecked: false });
    });
    await button('Delete all').click();
    await text('No alerts yet');
    await eventually(() => pictures().length === 0, 'the pictures are gone');
    await app.close();
  });

  await step('no-entry zones with times, time limits and absence', async () => {
    const minute = 60_000;
    const at = (offset) => new Date(Date.now() + offset).toTimeString().slice(0, 5);
    await open();
    await start(calm);
    await mode('monitoring');
    await page.getByRole('radio', { name: 'Zones' }).click();
    await page.locator('.person').waitFor(); // else there is no picture to draw on
    await button('Add zone').click();
    for (const [x, y] of [[0.2, 0.6], [0.8, 0.6], [0.8, 1], [0.2, 1]]) await click(x, Math.min(y, 0.995));
    await page.getByLabel('Name').fill('Pool');
    await page.getByRole('radio', { name: 'No entry' }).click();
    // First at a time that is not now: nothing happens.
    await page.getByRole('switch', { name: 'Only at certain times' }).click();
    await page.getByLabel('From').fill(at(120 * minute));
    await page.getByLabel('Until').fill(at(180 * minute));
    await shot('no-entry-form');
    await button('Finish').click();
    await mode('monitoring');
    await page.waitForTimeout(2500);
    await mode('monitoring');
    await page.getByRole('button', { name: /^Pool/ }).click();
    await page.getByLabel('Until').fill(at(60 * minute)); // from in 2 hours until in 1 hour: now
    await mode('alarm');
    await text(/^Pool, Person \d+, /);
    await page.waitForTimeout(500);
    await shot('no-entry');
    await button('Acknowledge').click();
    await page.waitForTimeout(6500); // longer than the repeat time: the visit counts once
    await mode('monitoring');

    // The same zone with a time limit instead.
    await page.getByRole('radio', { name: 'Time limit' }).click();
    const limit = page.getByLabel('Longest stay in minutes');
    await limit.fill('0');
    await text('A whole number from 1 to 1440');
    await limit.fill('15');
    await limit.press('Enter');
    await text('Time limit, 15 min');
    await shot('time-limit');
    await page.waitForTimeout(1500);
    await mode('monitoring');
    // A minute is the least one can choose; the test does not wait that long.
    await page.evaluate(async () => {
      const { zones } = (await window.zoneguard.getState()).cameras[0];
      window.zoneguard.send('setZones', 1, zones.map((zone) => ({ ...zone, maxStaySeconds: 3 })));
    });
    await mode('alarm');
    await text('Stayed too long');
    await button('Acknowledge').click();

    // And the other way round: nobody in the upper corner.
    await page.getByRole('radio', { name: 'Nobody seen' }).click();
    const hours = page.getByLabel('Alert after how many hours');
    await hours.fill('1.5');
    await hours.press('Enter');
    const times = page.getByRole('switch', { name: 'Only at certain times' });
    await times.click(); // they were still on
    await text('Nobody seen, 1.5 h');
    await times.click();
    await text('Nobody seen, 1.5 h, 08:00–22:00');
    await shot('absence');
    await times.click();
    await page.evaluate(async () => {
      const { zones } = (await window.zoneguard.getState()).cameras[0];
      window.zoneguard.send('setZones', 1, zones.map((zone) => ({ ...zone, maxAbsenceSeconds: 3 })));
    });
    await page.waitForTimeout(4500);
    await mode('monitoring'); // the person is there
    await page.evaluate(async () => {
      const { zones } = (await window.zoneguard.getState()).cameras[0];
      const points = [[0, 0], [0.2, 0], [0.2, 0.2], [0, 0.2]];
      window.zoneguard.send('setZones', 1, zones.map((zone) => ({ ...zone, points })));
    });
    await mode('alarm');
    await text('Nobody seen');
    await app.evaluate(({ app: electron }) => electron.exit());
  });

  await step('several cameras with their own zones, and alerts that name them', async () => {
    const tile = (name, where = page) => where.locator('.camera').filter({ hasText: name });
    const engines = () => execFileSync('pgrep', ['-P', String(app.process().pid), '-f', 'zoneguard-engine']).toString().trim().split('\n');
    const secondFile = join(folder, 'user/cameras/2.json');
    await open();
    if (await button('Acknowledge').isVisible()) await button('Acknowledge').click();
    await mode('stopped');
    assert.equal(await page.locator('.camera').count(), 0); // one camera looks as before
    await button('Settings').click();
    const name = page.getByLabel('Name of the camera');
    await name.fill('Living room');
    await name.press('Enter');
    await button('Add camera').click();
    await page.getByRole('heading', { name: 'Camera 2' }).waitFor();
    await tile('Living room').click();
    await start(kitchen);
    await mode('monitoring');
    await tile('Camera 2').click();
    await start(long); // somebody falls after a second
    await mode('alarm');
    await text(/^Camera 2, Person \d+, /);
    assert.equal(engines().length, 2);

    // The rest zones of one camera are not those of the other.
    await button('Acknowledge').click();
    await page.getByRole('radio', { name: 'Zones' }).click();
    await page.locator('.person').waitFor();
    await button('Add zone').click();
    for (const [x, y] of [[0.05, 0.1], [0.3, 0.1], [0.3, 0.4], [0.05, 0.4]]) await click(x, y);
    await page.getByLabel('Name').fill('Corner');
    await button('Finish').click();
    await text('Zone saved');
    await text('Corner');
    await button('Settings').click();
    const second = page.getByLabel('Name of camera 2');
    await second.fill('Hallway');
    await second.press('Enter');
    await tile('Hallway').waitFor();
    await shot('camera-settings');
    await button('Close settings').click();
    if (await button('Acknowledge').isVisible()) await button('Acknowledge').click();
    await mode('monitoring');
    await shot('cameras-one');
    await tile('Living room').click();
    await page.getByText('Zones of Living room').waitFor();
    assert.equal(await page.getByText('Corner').count(), 0);

    await button('All cameras').click();
    await page.locator('.camera-grid').waitFor();
    await eventually(async () => (await page.locator('.camera canvas').count()) === 2, 'both pictures');
    await tile('Living room').getByText('1 person').waitFor();
    await shot('cameras-all');

    // A crash of one leaves the other alone.
    process.kill(Number(engines()[1]), 'SIGKILL');
    await mode('partly');
    await text('Monitoring 1 of 2 cameras');
    await shot('cameras-lost');
    await mode('monitoring');

    // Both come back after a restart of the app, each with its own file.
    await eventually(() => existsSync(secondFile) && readFileSync(secondFile, 'utf8').includes('Corner'), 'saved');
    assert(!JSON.stringify(saved()).includes('Corner'));
    await button('Stop all').click();
    await mode('stopped');
    await button('Close').click();
    await app.waitForEvent('close');
    await open();
    await button('Start all').click();
    await mode('monitoring');
    await eventually(async () => (await page.locator('.camera canvas').count()) === 2, 'both pictures again');

    // The mini window follows the camera with the alert.
    await tile('Living room').click();
    await button('Mini window').click();
    let mini;
    await eventually(() => (mini = app.windows().find((window) => window !== page)), 'mini window');
    watch(mini);
    await mini.locator('.camera-tag').getByText('Living room').waitFor();
    await page.evaluate(async () => {
      const [zone] = (await window.zoneguard.getState()).cameras[1].zones;
      const points = [[0, 0], [1, 0], [1, 1], [0, 1]];
      window.zoneguard.send('setZones', 2, [{ ...zone, type: 'noEntry', points }]);
    });
    await mode('alarm', mini);
    await mini.locator('.camera-tag').getByText('Hallway').waitFor();
    await text('Hallway: Corner', mini);
    await shot('mini-cameras', mini);
    await button('Acknowledge', mini).click();
    await button('Back to full window', mini).click();
    await eventually(() => app.windows().length === 1, 'the mini window is gone');

    await button('Settings').click();
    await app.evaluate(({ dialog }) => {
      dialog.showMessageBox = async () => ({ response: 0, checkboxChecked: false });
    });
    await button('Remove Hallway').click();
    await eventually(() => !existsSync(secondFile) && engines().length === 1, 'removed');
    assert.equal(await page.locator('.camera').count(), 0);
    await mode('monitoring');
    await app.evaluate(({ app: electron }) => electron.exit());
  });

  assert.deepEqual(errors, []);
  console.log('All steps passed');
} finally {
  await app?.close().catch(() => {});
  rmSync(folder, { recursive: true, force: true });
}
