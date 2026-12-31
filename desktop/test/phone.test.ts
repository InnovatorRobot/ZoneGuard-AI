import { afterEach, beforeEach, expect, test, vi } from 'vitest';
import { messageFor, newTopic, PhoneAlerts, phoneFrom, serverFrom } from '../src/main/phone';
import type { Alert, PhoneChoice, PhoneStatus } from '../src/shared/types';

const CHOICE: PhoneChoice = { on: true, server: 'https://ntfy.example', topic: 'secret-topic' };
const MINUTE = 60_000;

let sent: { url: string; body: Record<string, unknown> }[];
let answers: (number | 'offline')[]; // the last one is repeated
let status: PhoneStatus;
let phone: PhoneAlerts;
beforeEach(() => {
  vi.useFakeTimers({ now: new Date(2026, 0, 2, 14, 5) });
  sent = [];
  answers = [200];
  phone = new PhoneAlerts(
    CHOICE,
    async (url, options) => {
      sent.push({ url, body: JSON.parse(String(options.body)) });
      const answer = answers.length > 1 ? answers.shift()! : answers[0]!;
      if (answer === 'offline') throw new TypeError('Failed to fetch');
      return new Response(null, { status: answer });
    },
    (value) => (status = value),
  );
});
afterEach(() => void vi.useRealTimers());

const alert = (more: Partial<Alert> = {}): Alert => ({
  id: 1,
  kind: 'fall',
  title: 'Fall detected',
  detail: 'Kitchen, Person 3',
  time: Date.now(),
  status: 'open',
  source: 'rtsp://***@192.168.1.20/1',
  picture: true,
  ...more,
});
const wait = (ms: number) => vi.advanceTimersByTimeAsync(ms);

test('only the type, zone and time leave the computer', async () => {
  phone.send(alert(), false);
  await wait(0);
  expect(sent).toEqual([
    {
      url: 'https://ntfy.example',
      body: { topic: 'secret-topic', title: 'Fall detected', message: 'Kitchen, 14:05', priority: 5 },
    },
  ]);
  expect(status).toEqual({ problem: '', sentAt: Date.now() });
  const offline = alert({ kind: 'offline', title: 'Camera offline', detail: 'rtsp://***@192.168.1.20/1' });
  expect(messageFor(offline, false).message).toBe('Nobody is being monitored, 14:05');
  expect(messageFor({ ...offline, cameraName: 'Hallway' }, false).message).toBe('Hallway is not monitored, 14:05');
});

test('nothing is sent while it is switched off', async () => {
  phone.setChoice({ ...CHOICE, on: false });
  phone.send(alert(), false);
  await wait(MINUTE);
  expect(sent).toEqual([]);
});

test('it tries again until the server can be reached', async () => {
  answers = ['offline', 503, 429, 200];
  phone.send(alert(), false);
  await wait(0);
  expect(status.problem).toBe('No connection to the server. Trying again…');
  await wait(5000);
  expect(status.problem).toContain('503');
  await wait(15_000);
  expect(status.problem).toContain('limit');
  await wait(30_000);
  expect(status.problem).toBe('');
  expect(sent).toHaveLength(4);
  expect(new Set(sent.map(({ body }) => body['message']))).toEqual(new Set(['Kitchen, 14:05']));
  await wait(60 * MINUTE);
  expect(sent).toHaveLength(4);
});

test('it gives up after an hour, or at once when the server refuses', async () => {
  answers = ['offline'];
  phone.send(alert(), false);
  await wait(61 * MINUTE);
  expect(status.problem).toBe('No connection to the server. An alert was not sent.');
  const attempts = sent.length;
  expect(attempts).toBeLessThan(70);
  await wait(60 * MINUTE);
  expect(sent).toHaveLength(attempts);

  answers = [403];
  phone.send(alert({ id: 2 }), false);
  await wait(MINUTE);
  expect(sent).toHaveLength(attempts + 1);
  expect(status.problem).toBe('The server refused it (403). An alert was not sent.');
});

test('one alert that is stuck does not hold up the next', async () => {
  answers = ['offline', 200];
  phone.send(alert(), false);
  phone.send(alert({ id: 2, detail: 'Hall, Person 4' }), false);
  await wait(0);
  expect(sent.map(({ body }) => body['message'])).toEqual(['Kitchen, 14:05', 'Hall, 14:05']);
});

test('switching off or a new topic drops what is waiting', async () => {
  answers = ['offline'];
  phone.send(alert(), false);
  await wait(0);
  phone.setChoice({ ...CHOICE, topic: 'another' });
  expect(status.problem).toBe('');
  await wait(60 * MINUTE);
  expect(sent).toHaveLength(1);
});

test('the phone is reminded every ten minutes, not every few seconds', async () => {
  const fall = alert();
  phone.send(fall, false);
  for (let i = 0; i < 25 * 12; i++) {
    await wait(5000);
    phone.send(fall, true);
  }
  expect(sent.map(({ body }) => body['title'])).toEqual([
    'Fall detected',
    'Still not acknowledged: Fall detected',
    'Still not acknowledged: Fall detected',
  ]);
});

test('saved choices', () => {
  const first = phoneFrom(undefined);
  expect(first).toMatchObject({ on: false, server: 'https://ntfy.sh' });
  expect(first.topic).toMatch(/^zoneguard-[a-z2-9]{20}$/);
  expect(newTopic()).not.toBe(first.topic);
  expect(phoneFrom(CHOICE)).toEqual(CHOICE);
  expect(phoneFrom({ on: true, server: 'file:///etc', topic: 'a/../b' })).toMatchObject({ server: 'https://ntfy.sh' });
});

test('addresses of servers', () => {
  expect(serverFrom(' ntfy.example ')).toBe('https://ntfy.example');
  expect(serverFrom('http://192.168.1.5:8080/')).toBe('http://192.168.1.5:8080');
  for (const bad of ['', 'ftp://a', 'https://me:pw@a.example', 'https://a.example/topic', 5]) {
    expect(serverFrom(bad)).toBeNull();
  }
});
