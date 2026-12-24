import { afterEach, beforeEach, expect, test, vi } from 'vitest';
import { Store } from '../src/main/store';
import { coverageOf, describeSource, modeOf } from '../src/shared/status';
import type { Alert, EngineCommand, EngineMessage, Phase, Zone } from '../src/shared/types';

let commands: EngineCommand[];
let alarms: [Alert, boolean][];
let store: Store;

beforeEach(() => {
  vi.useFakeTimers();
  commands = [];
  alarms = [];
  store = new Store('auto', true, {
    changed: () => {},
    command: (command) => commands.push(command),
    alerted: (alert, repeated) => alarms.push([alert, repeated]),
  });
});
afterEach(() => void vi.useRealTimers());

const CAMERA = 'rtsp://user:secret@cam/1';
const SHOWN = 'rtsp://***@cam/1';

const send = (message: EngineMessage) => store.onEngineMessage(message);
const ready = (missingModels: string[] = []) => send({ type: 'ready', protocol: 1, missingModels });
const phase = (value: Phase, more: { error?: string; ended?: boolean; zones?: Zone[] } = {}) =>
  send({
    type: 'state',
    phase: value,
    source: SHOWN,
    sourceKey: 'cam',
    zones: [],
    error: '',
    ended: false,
    ...more,
  });
const problems = (cameraLost: boolean) =>
  send({ type: 'problems', model: '', cameraLost, stalled: false, slowFps: 0, settings: '', save: '' });
const fall = (person = 1) =>
  send({ type: 'alert', kind: 'fall', person, zoneId: 2, zone: 'Kitchen' });
const run = () => {
  ready();
  phase('stopped');
  store.start(CAMERA);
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
});

test('a fall stays in the title bar until it is acknowledged', () => {
  run();
  expect(modeOf(store.state)).toBe('monitoring');
  fall();
  expect(modeOf(store.state)).toBe('alarm');
  problems(true); // a lost camera must not hide it
  expect(modeOf(store.state)).toBe('alarm');
  store.clearAlerts();
  expect(store.state.alerts).toHaveLength(1);
  store.acknowledge();
  expect(modeOf(store.state)).toBe('lost');
  problems(false);
  expect(modeOf(store.state)).toBe('monitoring');
  store.clearAlerts();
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
  for (let i = 0; i < 300; i++) store.testAlert();
  expect(store.state.alerts.length).toBeLessThanOrEqual(201);
  expect(store.state.alerts.at(-1)).toMatchObject({ kind: 'fall', status: 'open' });
});

test('monitoring continues by itself after the engine crashed', () => {
  run();
  commands = [];
  store.onEngineDown(false);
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
    store.onEngineDown(false);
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
  store.onEngineDown(false);
  commands = [];
  ready();
  expect(commands).toEqual([]);

  for (const end of [{ ended: true }, { error: 'Cannot open source' }]) {
    run();
    phase('stopped', end);
    expect(store.monitoring).toBe(false);
    expect(modeOf(store.state)).toBe('stopped');
  }
  expect(store.state.startError).toBe('Cannot open source');
});

test('windows never see the password, but Start still uses it', () => {
  run();
  expect(JSON.stringify(store.state)).not.toContain('secret');
  store.stop();
  phase('stopped');
  store.start(SHOWN);
  expect(commands.at(-1)).toEqual({ type: 'start', source: CAMERA });
});

test('a new zone never gets the number of an old one', () => {
  ready();
  phase('stopped', { zones: [{ ...zone('monitor', true), id: 7 }] });
  store.setZones([{ ...zone('monitor', true), id: 0 }]);
  store.setZones([{ ...zone('rest', true), id: 0 }]);
  expect(commands.map((command) => command.type === 'setZones' && command.zones[0]!.id)).toEqual([8, 9]);
});

test('missing models say that nobody is monitored', () => {
  ready(['pose.onnx']);
  phase('stopped');
  expect(modeOf(store.state)).toBe('lost');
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
