import { existsSync, mkdtempSync, readdirSync, rmSync, statSync, utimesSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { afterEach, beforeEach, expect, test, vi } from 'vitest';
import { History, toCsv } from '../src/main/history';
import { historyFrom } from '../src/main/prefs';
import type { Alert } from '../src/shared/types';

let folder: string;
beforeEach(() => {
  folder = mkdtempSync(join(tmpdir(), 'history-'));
  vi.spyOn(console, 'error').mockImplementation(() => {});
});
afterEach(() => {
  rmSync(folder, { recursive: true, force: true });
  vi.restoreAllMocks();
});

const alert = (id: number, more: Partial<Alert> = {}): Alert => ({
  id,
  kind: 'fall',
  title: 'Fall detected',
  detail: 'Kitchen, Person 1',
  time: Date.now(),
  status: 'acknowledged',
  ...more,
});
const JPEG = new Uint8Array([0xff, 0xd8, 1, 2]);

test('alerts and pictures survive a restart, and go together', () => {
  const first = new History(folder);
  expect(first.load()).toEqual([]);
  const alerts = [alert(2, { picture: true }), alert(1, { picture: true })];
  expect(first.savePicture(1, JPEG) && first.savePicture(2, JPEG)).toBe(true);
  first.save(alerts);

  const second = new History(folder);
  expect(second.load()).toEqual(alerts);
  expect([...second.readPicture(1)!]).toEqual([...JPEG]);
  second.save([alerts[0]!]);
  expect(second.readPicture(1)).toBeNull();
  expect(second.readPicture(2)).not.toBeNull();
  expect(second.problem).toBe('');
});

test.skipIf(process.platform === 'win32')('other users cannot read them', () => {
  const history = new History(folder);
  history.savePicture(1, JPEG);
  history.save([alert(1)]);
  expect(statSync(join(folder, 'alerts.json')).mode & 0o077).toBe(0);
  expect(statSync(join(folder, 'pictures/1.jpg')).mode & 0o077).toBe(0);
});

test('a damaged file is kept and reported', () => {
  writeFileSync(join(folder, 'alerts.json'), '[{"id":1,');
  const history = new History(folder);
  expect(history.load()).toEqual([]);
  expect(history.problem).toContain('could not be read');
  expect(existsSync(join(folder, 'alerts.json.damaged'))).toBe(true);
});

test('unusable entries are left out', () => {
  writeFileSync(join(folder, 'alerts.json'), JSON.stringify([alert(1), null, { id: 'x' }, { ...alert(2), kind: 'party' }]));
  expect(new History(folder).load().map(({ id }) => id)).toEqual([1]);
});

test('a folder that cannot be written is reported', () => {
  writeFileSync(join(folder, 'file'), '');
  const history = new History(join(folder, 'file'));
  history.save([alert(1)]);
  expect(history.problem).toContain('cannot be saved');
  expect(history.savePicture(1, JPEG)).toBe(false);
});

test('only old pictures without an alert are cleaned up', () => {
  const history = new History(folder);
  for (const id of [1, 2, 3]) history.savePicture(id, JPEG);
  history.save([alert(1)]);
  writeFileSync(join(folder, 'pictures/holiday.jpg'), '');
  for (const name of ['1.jpg', '2.jpg', 'holiday.jpg']) utimesSync(join(folder, 'pictures', name), 1000, 1000);
  history.deleteLeftovers(Date.now() - 1000 * 3600);
  expect(readdirSync(join(folder, 'pictures')).sort()).toEqual(['1.jpg', '3.jpg', 'holiday.jpg']);
});

test('the exported table', () => {
  const time = new Date(2026, 0, 2, 3, 4, 5).getTime();
  const csv = toCsv([
    alert(1, { time, detail: '=1+1, "x"', source: 'Camera 0', falseAlarm: true }),
    alert(2, { time, detail: 'Hallway, Person 1', source: 'hall.avi', cameraName: 'Hallway' }),
  ]);
  const lines = csv.split('\r\n');
  expect(lines[1]).toBe(
    `"2026-01-02 03:04:05","Fall detected","","'=1+1, ""x""","Camera 0","False alarm"`,
  );
  expect(lines[2]).toContain(`"Fall detected","Hallway","Hallway, Person 1","hall.avi"`);
});

test('pictures are off until somebody chooses them', () => {
  expect(historyFrom(undefined)).toEqual({ savePictures: false, keepDays: 30 });
  expect(historyFrom({ savePictures: 'yes', keepDays: 0 })).toEqual({ savePictures: false, keepDays: 1 });
  expect(historyFrom({ savePictures: true, keepDays: 9999 })).toEqual({ savePictures: true, keepDays: 365 });
});
