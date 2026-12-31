import { chmodSync, mkdtempSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { afterEach, beforeEach, expect, test, vi } from 'vitest';
import { Engine, type EngineEvents } from '../src/main/engine';

let folder: string;
let engine: Engine;
beforeEach(() => (folder = mkdtempSync(join(tmpdir(), 'zoneguard-'))));
afterEach(async () => {
  await engine.quit();
  rmSync(folder, { recursive: true });
});

/** Starts a small script in place of the C++ program. */
function start(script: string) {
  const program = join(folder, 'engine');
  writeFileSync(
    program,
    `#!${process.execPath}
     const say = (json) => { const b = Buffer.from(JSON.stringify(json)), h = Buffer.alloc(5);
       h.write('J'); h.writeUInt32LE(b.length, 1); process.stdout.write(Buffer.concat([h, b])); };
     process.stdin.on('end', () => process.exit(0));
     ${script}`,
  );
  chmodSync(program, 0o755);
  const messages: string[] = [];
  const events: EngineEvents = {
    message: (message) => messages.push(message.type),
    frame: () => {},
    down: vi.fn(),
  };
  engine = new Engine(program, events, undefined, {
    readyMs: 5000,
    silentMs: 300,
    firstRestartMs: 20,
    maxRestartMs: 50,
    quitMs: 300,
  });
  engine.start();
  return { messages, down: vi.mocked(events.down) };
}

const until = (check: () => void) => vi.waitFor(check, { timeout: 8000 });

test('sends commands and ends the program when quitting', async () => {
  const { messages, down } = start(
    `say({type:'ready'}); setInterval(() => say({type:'alive'}), 50);
     process.stdin.on('data', (d) => say({type: JSON.parse(d).type}));`,
  );
  await until(() => expect(messages).toContain('ready'));
  engine.send({ type: 'stop' });
  await until(() => expect(messages).toContain('stop'));
  await engine.quit();
  expect(down).not.toHaveBeenCalled();
});

test('starts it again after a crash', async () => {
  const { messages, down } = start(`say({type:'ready'}); setTimeout(() => process.exit(3), 50);`);
  await until(() => expect(messages.length).toBeGreaterThanOrEqual(3));
  expect(down).toHaveBeenCalledWith(false);
});

test('starts it again when it hangs or sends nonsense', async () => {
  const hangs = start(`say({type:'ready'}); process.stdin.resume();`);
  await until(() => expect(hangs.messages.length).toBeGreaterThanOrEqual(2));
  await engine.quit();
  const nonsense = start(`process.stdin.resume(); console.log('Hello, this is a log line');`);
  await until(() => expect(nonsense.down).toHaveBeenCalledWith(true));
});

test('says so when the program is missing', async () => {
  const down = vi.fn();
  engine = new Engine(join(folder, 'missing'), { message: () => {}, frame: () => {}, down });
  engine.start();
  await until(() => expect(down).toHaveBeenCalledWith(true));
});

test('does not wait for a program that ignores quitting', async () => {
  const { messages } = start(
    `process.stdin.removeAllListeners('end'); say({type:'ready'}); setInterval(() => say({type:'alive'}), 50);`,
  );
  await until(() => expect(messages).toContain('ready'));
  await engine.quit();
});
