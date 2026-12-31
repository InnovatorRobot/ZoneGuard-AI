import { type ChildProcess, spawn } from 'node:child_process';
import type { EngineCommand, EngineMessage, FrameDetails } from '../shared/types';
import { Decoder } from './decoder';

export interface EngineTiming {
  /** Loading the models can take a while. */
  readyMs: number;
  /** The engine reports every second that it still works. */
  silentMs: number;
  firstRestartMs: number;
  maxRestartMs: number;
  quitMs: number;
}

const TIMING: EngineTiming = {
  readyMs: 90_000,
  silentMs: 10_000,
  firstRestartMs: 500,
  maxRestartMs: 15_000,
  quitMs: 4_000,
};

export interface EngineEvents {
  message(message: EngineMessage): void;
  frame(details: FrameDetails, jpeg: Buffer): void;
  /** It ended or hangs, and is started again. `failed` when it never started. */
  down(failed: boolean): void;
}

/**
 * Runs the C++ detection program and keeps it running: if it crashes or stops
 * answering, it is started again and `down` tells the app that nobody is watched
 * until then.
 */
export class Engine {
  private child: ChildProcess | null = null;
  private watchdog: NodeJS.Timeout | undefined;
  private restart: NodeJS.Timeout | undefined;
  private restartDelay: number;
  private quitting = false;

  constructor(
    private readonly program: string,
    private readonly events: EngineEvents,
    /** Where this one keeps its settings and zones; the engine knows the usual place. */
    private readonly settingsPath: string | undefined = undefined,
    private readonly timing: EngineTiming = TIMING,
  ) {
    this.restartDelay = timing.firstRestartMs;
  }

  start(): void {
    const child = spawn(this.program, [], {
      // Its log can hold details about the camera, so it is only shown on request.
      ...(this.settingsPath && {
        env: { ...process.env, ZONEGUARD_SETTINGS: this.settingsPath },
      }),
      stdio: ['pipe', 'pipe', process.env['ZONEGUARD_LOG'] ? 'inherit' : 'ignore'],
    });
    this.child = child;
    let working = false;
    const alive = (limit: number) => {
      clearTimeout(this.watchdog);
      this.watchdog = setTimeout(() => child.kill('SIGKILL'), limit);
    };
    alive(this.timing.readyMs);

    const decoder = new Decoder(
      (message) => {
        if (message.type === 'ready') working = true;
        if (working) alive(this.timing.silentMs);
        this.events.message(message);
      },
      (details, jpeg) => this.events.frame(details, jpeg),
    );
    child.stdout!.on('data', (data: Buffer) => {
      if (this.child !== child) return;
      try {
        decoder.push(data);
      } catch {
        child.kill('SIGKILL');
      }
    });
    child.stdin!.on('error', () => {}); // the exit is handled below

    let ended = false;
    const onEnd = () => {
      if (ended) return;
      ended = true;
      clearTimeout(this.watchdog);
      if (this.child === child) this.child = null;
      if (this.quitting) return;
      this.events.down(!working);
      if (working) this.restartDelay = this.timing.firstRestartMs;
      this.restart = setTimeout(() => this.start(), this.restartDelay);
      this.restartDelay = Math.min(this.restartDelay * 2, this.timing.maxRestartMs);
    };
    child.on('error', onEnd); // for example, the program does not exist
    child.on('close', onEnd);
  }

  send(command: EngineCommand): void {
    this.child?.stdin?.write(`${JSON.stringify(command)}\n`);
  }

  /** Lets it save its settings, but does not wait for a camera that hangs. */
  async quit(): Promise<void> {
    this.quitting = true;
    clearTimeout(this.restart);
    clearTimeout(this.watchdog);
    const child = this.child;
    if (!child || child.exitCode !== null) return;
    await new Promise<void>((resolve) => {
      const force = setTimeout(() => child.kill('SIGKILL'), this.timing.quitMs);
      child.on('close', () => {
        clearTimeout(force);
        resolve();
      });
      child.stdin?.end();
    });
  }
}
