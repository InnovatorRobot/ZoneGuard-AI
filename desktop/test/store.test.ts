import { afterEach, beforeEach, expect, test, vi } from 'vitest';
import { Store } from '../src/main/store';
import { coverageOf, describeSource, MAX_CAMERAS, modeOf, overview } from '../src/shared/status';
import type { Alert, EngineCommand, EngineMessage, ModelProblem, Phase, Zone } from '../src/shared/types';

let commands: EngineCommand[];
/** The camera of each command. */
let targets: number[];
let alarms: [Alert, boolean][];
let store: Store;
let pictures: boolean;

beforeEach(() => {
  vi.useFakeTimers();
  commands = [];
  targets = [];
  alarms = [];
  pictures = false;
  store = make([]);
});
const PHONE = { on: false, server: 'https://ntfy.sh', topic: 'x' };
const ONE = [{ id: 1, name: 'Camera 1' }];
const TWO = [...ONE, { id: 2, name: 'Hallway' }];
const make = (alerts: Alert[], cameras = ONE) =>
  new Store('auto', true, { savePictures: false, keepDays: 30 }, alerts, PHONE, cameras, true, {
    changed: () => {},
    command: (camera, command) => {
      commands.push(command);
      targets.push(camera);
    },
    alerted: (alert, repeated) => alarms.push([alert, repeated]),
    takePicture: () => pictures,
  });
afterEach(() => void vi.useRealTimers());

const CAMERA = 'rtsp://user:secret@cam/1';
const SHOWN = 'rtsp://***@cam/1';

const send = (message: EngineMessage, camera = 1) => store.onEngineMessage(camera, message);
const ready = (modelProblems: ModelProblem[] = [], camera = 1) =>
  send({ type: 'ready', protocol: 8, modelProblems }, camera);
const phase = (
  value: Phase,
  more: { error?: string; ended?: boolean; zones?: Zone[]; source?: string } = {},
  camera = 1,
) =>
  send({
    type: 'state',
    phase: value,
    source: SHOWN,
    sourceKey: 'cam',
    zones: [],
    error: '',
    ended: false,
    ...more,
  }, camera);
const problems = (cameraLost: boolean, camera = 1) =>
  send({ type: 'problems', model: '', cameraLost, stalled: false, slowFps: 0, settings: '', save: '' }, camera);
const fall = (person = 1, camera = 1) =>
  send({ type: 'alert', kind: 'fall', person, zoneId: 2, zone: 'Kitchen' }, camera);
const run = () => {
  ready();
  phase('stopped');
  store.start(1, CAMERA);
  phase('stopped'); // the engine ends the previous source first
  phase('connecting');
  phase('running');
};
const zone = (type: Zone['type'], enabled: boolean): Zone => ({
  id: 1,
  name: 'Zone',
  type,
  enabled,
  points: [],
  alertFrom: 0,
  alertTo: 0,
  maxStaySeconds: 600,
  maxAbsenceSeconds: 14400,
});

test('a fall stays in the title bar until it is acknowledged', () => {
  run();
  expect(modeOf(store.state)).toBe('monitoring');
  fall();
  expect(modeOf(store.state)).toBe('alarm');
  problems(true); // a lost camera must not hide it
  expect(modeOf(store.state)).toBe('alarm');
  store.deleteAlerts();
  expect(store.state.alerts).toHaveLength(1);
  store.acknowledge();
  expect(modeOf(store.state)).toBe('lost');
  problems(false);
  expect(modeOf(store.state)).toBe('monitoring');
  store.deleteAlerts();
  expect(store.state.alerts).toHaveLength(0);
});

test('a repeated alert sounds again but is listed once', () => {
  run();
  fall();
  fall();
  fall(2);
  expect(store.state.alerts.map((alert) => alert.detail)).toEqual([
    'Kitchen, Person 2',
    'Kitchen, Person 1',
  ]);
  expect(alarms.map(([, repeated]) => repeated)).toEqual([false, true, false]);
  store.acknowledge();
  fall(); // still on the ground after somebody looked
  expect(store.state.alerts).toHaveLength(3);
  expect(modeOf(store.state)).toBe('alarm');
});

test('open alerts are never dropped from a long list', () => {
  run();
  fall();
  for (let i = 0; i < 1200; i++) store.testAlert();
  expect(store.state.alerts.length).toBeLessThanOrEqual(1001);
  expect(store.state.alerts.at(-1)).toMatchObject({ kind: 'fall', status: 'open' });
});

test('monitoring continues by itself after the engine crashed', () => {
  run();
  commands = [];
  store.onEngineDown(1, false);
  expect(modeOf(store.state)).toBe('lost');
  expect(store.monitoring).toBe(true);
  ready();
  phase('stopped'); // a new engine always begins like this
  expect(commands).toEqual([{ type: 'start', source: CAMERA }]);
  phase('connecting');
  phase('running');
  expect(modeOf(store.state)).toBe('monitoring');
  vi.advanceTimersByTime(60_000);
  expect(alarms).toEqual([]);
});

test('an engine that keeps crashing raises an alert', () => {
  run();
  for (let second = 0; second < 32; second += 4) {
    store.onEngineDown(1, false);
    ready();
    phase('running');
    vi.advanceTimersByTime(4000);
  }
  expect(alarms.map(([alert]) => alert.detail)).toEqual(['The detection stopped working']);
});

test('nothing starts again after Stop, a finished video or an error', () => {
  run();
  store.stop();
  phase('stopped');
  store.onEngineDown(1, false);
  commands = [];
  ready();
  expect(commands).toEqual([]);

  for (const end of [{ ended: true }, { error: 'Cannot open source' }]) {
    run();
    phase('stopped', end);
    expect(store.monitoring).toBe(false);
    expect(modeOf(store.state)).toBe('stopped');
  }
  expect(store.state.cameras[0]!.startError).toBe('Cannot open source');
});

test('windows never see the password, but Start still uses it', () => {
  run();
  expect(JSON.stringify(store.state)).not.toContain('secret');
  store.stop();
  phase('stopped');
  store.start(1, SHOWN);
  expect(commands.at(-1)).toEqual({ type: 'start', source: CAMERA });
});

test('a new zone never gets the number of an old one', () => {
  ready();
  phase('stopped', { zones: [{ ...zone('monitor', true), id: 7 }] });
  store.setZones(1, [{ ...zone('monitor', true), id: 0 }]);
  store.setZones(1, [{ ...zone('rest', true), id: 0 }]);
  expect(commands.map((command) => command.type === 'setZones' && command.zones[0]!.id)).toEqual([8, 9]);
});

test('missing models say that nobody is monitored', () => {
  ready([{ path: 'pose.onnx', reason: '' }]);
  phase('stopped');
  expect(modeOf(store.state)).toBe('lost');
});

test('zones with a rule of their own raise alerts', () => {
  ready();
  phase('running', { zones: [zone('noEntry', true)] });
  expect(modeOf(store.state)).toBe('monitoring');
  send({ type: 'alert', kind: 'entry', person: 2, zoneId: 1, zone: 'Pool' });
  expect(modeOf(store.state)).toBe('alarm');
  expect(store.state.alerts[0]).toMatchObject({ title: 'No-entry zone entered', detail: 'Pool, Person 2', status: 'open' });
  store.acknowledge();
  phase('running', { zones: [zone('timeLimit', true)] });
  expect(modeOf(store.state)).toBe('monitoring');
  send({ type: 'alert', kind: 'stay', person: 2, zoneId: 1, zone: 'Bath' });
  expect(store.state.alerts[0]).toMatchObject({ title: 'Stayed too long', detail: 'Bath, Person 2', status: 'open' });
  store.acknowledge();
  phase('running', { zones: [zone('absence', true)] });
  expect(modeOf(store.state)).toBe('monitoring');
  send({ type: 'alert', kind: 'absence', zoneId: 1, zone: 'Kitchen' });
  expect(store.state.alerts[0]).toMatchObject({ title: 'Nobody seen', detail: 'Kitchen', status: 'open' });
});

test('what is watched follows the rules of the engine', () => {
  expect(coverageOf([])).toBe('full');
  expect(coverageOf([zone('rest', false), zone('ignore', true)])).toBe('full');
  expect(coverageOf([zone('monitor', true)])).toBe('zones');
  expect(coverageOf([zone('monitor', false), zone('rest', true)])).toBe('zones');
  expect(coverageOf([zone('monitor', false), zone('ignore', true)])).toBe('nothing');
});

test('names of sources', () => {
  expect(describeSource('0')).toBe('Camera 0');
  expect(describeSource('/home/me/clip.mp4')).toBe('clip.mp4');
  expect(describeSource('C:\\Videos\\clip.mp4')).toBe('clip.mp4');
  expect(describeSource(SHOWN)).toBe(SHOWN);
});

test('alerts from before a restart stay, but do not swallow new ones', () => {
  run();
  fall();
  const before = store.state.alerts;
  store = make(before);
  alarms = [];
  run();
  expect(modeOf(store.state)).toBe('alarm'); // nobody has looked yet
  fall(); // another Person 1 in the kitchen
  expect(alarms.map(([, repeated]) => repeated)).toEqual([false]);
  expect(store.state.alerts).toHaveLength(2);
  expect(store.state.alerts[0]!.id).toBeGreaterThan(before[0]!.id);
});

test('a false alarm counts as seen and can be taken back', () => {
  run();
  store.testAlert();
  fall();
  const { id } = store.state.alerts[0]!;
  store.markFalseAlarm(id, true);
  expect(store.state.alerts[0]).toMatchObject({ status: 'acknowledged', falseAlarm: true });
  expect(modeOf(store.state)).toBe('monitoring');
  store.markFalseAlarm(id, false);
  expect(store.state.alerts[0]).toMatchObject({ status: 'acknowledged', falseAlarm: false });
  store.markFalseAlarm(store.state.alerts[1]!.id, true); // a test alert
  expect(store.state.alerts[1]!.falseAlarm).toBeUndefined();
});

test('old alerts are deleted, except those nobody has seen', () => {
  run();
  fall(1);
  store.acknowledge();
  fall(2);
  vi.advanceTimersByTime(29 * 24 * 3600 * 1000);
  store.deleteOldAlerts();
  expect(store.state.alerts).toHaveLength(2);
  vi.advanceTimersByTime(2 * 24 * 3600 * 1000);
  store.deleteOldAlerts();
  expect(store.state.alerts.map(({ detail }) => detail)).toEqual(['Kitchen, Person 2']);
});

test('only falls and people on the ground get a picture', () => {
  run();
  pictures = true;
  store.testAlert();
  fall();
  expect(store.state.alerts.map(({ picture }) => picture)).toEqual([true, undefined]);
  expect(store.state.alerts[0]).toMatchObject({ source: SHOWN });
});

// --- Several cameras ---

/** Both cameras are watched. */
const runTwo = () => {
  store = make([], TWO);
  for (const camera of [1, 2]) {
    ready([], camera);
    phase('stopped', {}, camera);
    store.start(camera, `rtsp://cam/${camera}`);
    phase('running', { source: `rtsp://cam/${camera}` }, camera);
  }
  commands = [];
  targets = [];
};
const SETTINGS = { cooldownSeconds: 5, sound: true, desktop: true, confirmMs: 200, lyingAlertMs: 10_000 };

test('each camera has its own source and zones', () => {
  runTwo();
  phase('running', { zones: [{ ...zone('monitor', true), id: 7 }] }, 2);
  expect(store.camera(1)!.zones).toEqual([]);
  store.setZones(1, [{ ...zone('rest', true), id: 0 }]);
  store.setZones(2, [{ ...zone('rest', true), id: 0 }]);
  expect(targets).toEqual([1, 2]);
  expect(commands.map((command) => command.type === 'setZones' && command.zones[0]!.id)).toEqual([1, 8]);
  store.stop(2);
  expect(targets.at(-1)).toBe(2);
  expect(store.monitoring).toBe(true);
  store.stop();
  expect(targets.slice(-2)).toEqual([1, 2]);
  expect(store.monitoring).toBe(false);
});

test('an alert names its camera and brings it to the front', () => {
  runTwo();
  expect(store.state.shown).toBeNull();
  send({ type: 'alert', kind: 'fall', person: 1, zoneId: 0, zone: '' }, 2);
  expect(store.state.alerts[0]).toMatchObject({ detail: 'Hallway, Person 1', cameraId: 2, cameraName: 'Hallway' });
  expect(store.state.shown).toBe(2);
  fall(1, 1); // the first one still needs help, so it stays in front
  expect(store.state.alerts[0]).toMatchObject({ detail: 'Camera 1: Kitchen, Person 1', cameraId: 1 });
  expect(store.state.shown).toBe(2);
  store.acknowledge();
  fall(1, 1);
  expect(store.state.shown).toBe(1);
});

test('the same alert of two cameras is listed twice', () => {
  runTwo();
  store.renameCamera(2, 'Camera 1');
  fall(1, 1);
  fall(1, 2);
  expect(store.state.alerts).toHaveLength(2);
  expect(alarms.map(([, repeated]) => repeated)).toEqual([false, false]);
});

test('one lost camera does not look like all is well, or like nobody is watched', () => {
  runTwo();
  expect(modeOf(store.state)).toBe('monitoring');
  problems(true, 2);
  expect(modeOf(store.state)).toBe('partly');
  expect(overview(store.state).camera!.id).toBe(2);
  send({ type: 'alert', kind: 'offline' }, 2);
  expect(store.state.alerts[0]).toMatchObject({ detail: 'Hallway', status: 'info' });
  problems(true, 1);
  expect(modeOf(store.state)).toBe('lost');
  problems(false, 1);
  problems(false, 2);
  phase('stopped', { error: 'Cannot open source' }, 2);
  expect(modeOf(store.state)).toBe('partly');
  store.stop(1);
  phase('stopped', {}, 1);
  expect(modeOf(store.state)).toBe('stopped');
});

test('a camera stopped on purpose is no problem', () => {
  runTwo();
  store.stop(2);
  phase('stopped', {}, 2);
  expect(modeOf(store.state)).toBe('monitoring');
});

test('a crash only concerns its own camera', () => {
  runTwo();
  store.onEngineDown(2, false);
  expect(modeOf(store.state)).toBe('partly');
  ready([], 2);
  expect(targets).toEqual([2]);
  expect(commands).toEqual([{ type: 'start', source: 'rtsp://cam/2' }]);
  store.onEngineDown(2, false);
  vi.advanceTimersByTime(31_000);
  expect(alarms.map(([alert]) => alert.detail)).toEqual(['Hallway: The detection stopped working']);
});

test('all cameras follow the settings of the first', () => {
  store = make([], TWO);
  send({ type: 'settings', settings: { ...SETTINGS, confirmMs: 900 } }, 2);
  expect(commands).toEqual([]); // the first one has not answered yet
  send({ type: 'settings', settings: SETTINGS }, 1);
  expect(targets).toEqual([2]);
  expect(commands).toEqual([{ type: 'setSettings', settings: SETTINGS }]);
  send({ type: 'settings', settings: SETTINGS }, 2);
  expect(commands).toHaveLength(1);
  store.setSettings({ sound: false });
  expect(targets).toEqual([2, 1]);
  expect(store.state.settings).toEqual(SETTINGS);
});

test('two cameras cannot use the same webcam', () => {
  store = make([], TWO);
  for (const camera of [1, 2]) {
    ready([], camera);
    phase('stopped', { source: '0' }, camera);
  }
  store.startAll();
  expect(targets).toEqual([1]);
  expect(store.camera(2)!.startError).toBe('Camera 1 already uses this camera.');
  store.start(2, '1');
  expect(targets).toEqual([1, 2]);
  expect(store.camera(2)!.startError).toBe('');
});

test('adding and removing cameras', () => {
  run();
  store.addCamera(5);
  expect(store.state.cameras.map(({ id, name }) => [id, name])).toEqual([[1, 'Camera 1'], [5, 'Camera 2']]);
  expect(store.state.shown).toBe(5);
  store.renameCamera(5, '');
  expect(store.camera(5)!.name).toBe('Camera 2');
  store.look(99);
  expect(store.state.shown).toBe(5);
  store.look(null);
  expect(store.state.shown).toBeNull();
  expect(store.removeCamera(5)).toBe(true);
  expect(store.state.shown).toBe(1);
  expect(store.removeCamera(1)).toBe(false); // the last one stays
  fall(1, 5); // a late message of the removed one
  expect(store.state.alerts).toEqual([]);
  for (let id = 6; id < 20; id++) store.addCamera(id);
  expect(store.state.cameras).toHaveLength(MAX_CAMERAS);
});
