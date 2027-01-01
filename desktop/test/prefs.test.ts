import { mkdtempSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { afterEach, beforeEach, expect, test } from 'vitest';
import { camerasFrom, loadPrefs, savePrefs } from '../src/main/prefs';

let folder: string;
beforeEach(() => void (folder = mkdtempSync(join(tmpdir(), 'zoneguard-prefs-'))));
afterEach(() => rmSync(folder, { recursive: true }));

test('a file from before there were several cameras has one', () => {
  const path = join(folder, 'window.json');
  writeFileSync(path, '{"theme":"dark"}');
  const prefs = loadPrefs(path);
  expect(prefs).toMatchObject({ theme: 'dark', showPose: true, cameras: [{ id: 1, name: 'Camera 1' }], nextCameraId: 2 });
  prefs.cameras.push({ id: 4, name: 'Hallway' });
  prefs.nextCameraId = 9;
  prefs.showPose = false;
  savePrefs(path, prefs);
  expect(loadPrefs(path)).toEqual(prefs);
  expect(loadPrefs(join(folder, 'missing.json')).cameras).toHaveLength(1);
});

test('damaged entries never become a camera, or a path of a file', () => {
  expect(
    camerasFrom([null, { id: '../x', name: 'a' }, { id: 0 }, { id: 2, name: '  Back  door ' }, { id: 2 }, { id: 3, name: 5 }]),
  ).toEqual([
    { id: 2, name: 'Back door' },
    { id: 3, name: 'Camera 3' },
  ]);
  expect(camerasFrom('x')).toHaveLength(1);
});
