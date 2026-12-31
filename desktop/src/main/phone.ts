import { randomInt } from 'node:crypto';
import type { Alert, PhoneChoice, PhoneStatus } from '../shared/types';

export const NTFY = 'https://ntfy.sh';
const TIMEOUT_MS = 10_000;
/** Waiting times between attempts; the last one is repeated. */
const RETRY_MS = [5000, 15_000, 30_000, 60_000];
/** An alert that could not be sent for this long is given up. */
const GIVE_UP_MS = 60 * 60 * 1000;
/** While somebody stays on the ground and nobody reacts, the phone rings again. */
const REMIND_MS = 10 * 60 * 1000;
const MAX_WAITING = 50;

/** Whoever knows the topic can read the alerts, so it must be impossible to guess. */
export function newTopic(): string {
  const letters = 'abcdefghijkmnpqrstuvwxyz23456789'; // without letters that look alike
  return `zoneguard-${Array.from({ length: 20 }, () => letters[randomInt(letters.length)]).join('')}`;
}

/** The address of an ntfy server, or null when it is not usable. */
export function serverFrom(value: unknown): string | null {
  if (typeof value !== 'string') return null;
  const text = value.trim();
  try {
    const url = new URL(text.includes('://') ? text : `https://${text}`);
    const usable = /^https?:$/.test(url.protocol) && !url.username && !url.password;
    return usable && url.pathname === '/' && !url.search && !url.hash ? url.origin : null;
  } catch {
    return null;
  }
}

export function phoneFrom(value: unknown): PhoneChoice {
  const saved = value as Partial<PhoneChoice> | undefined;
  const topic = saved?.topic;
  return {
    on: saved?.on === true,
    server: serverFrom(saved?.server) ?? NTFY,
    topic: typeof topic === 'string' && /^[\w-]{1,64}$/.test(topic) ? topic : newTopic(),
  };
}

/** Only what is needed to react: no camera address, person or picture. */
export function messageFor(alert: Alert, reminder: boolean): { title: string; message: string } {
  const time = new Date(alert.time).toLocaleTimeString('en-GB', { hour: '2-digit', minute: '2-digit' });
  const place = {
    fall: alert.detail.split(', Person')[0]!,
    ground: alert.detail.split(', Person')[0]!,
    entry: alert.detail.split(', Person')[0]!,
    stay: alert.detail.split(', Person')[0]!,
    absence: alert.detail,
    offline: alert.cameraName ? `${alert.cameraName} is not monitored` : 'Nobody is being monitored',
    test: 'Phone alerts work',
  }[alert.kind];
  return {
    title: reminder ? `Still not acknowledged: ${alert.title}` : alert.title,
    message: `${place}, ${time}`,
  };
}

interface Waiting {
  body: string;
  since: number;
  attempts: number;
  timer?: NodeJS.Timeout;
}

/** Sends alerts to phones through an ntfy server, and tries again when that fails. */
export class PhoneAlerts {
  private waiting = new Set<Waiting>();
  private lastSent = new Map<number, number>();
  private status: PhoneStatus = { problem: '', sentAt: 0 };

  constructor(
    private choice: PhoneChoice,
    private readonly fetch: (url: string, options: RequestInit) => Promise<Response>,
    private readonly onStatus: (status: PhoneStatus) => void,
  ) {}

  setChoice(choice: PhoneChoice): void {
    this.choice = choice;
    // What is waiting was meant for the old topic, or is no longer wanted.
    for (const item of this.waiting) clearTimeout(item.timer);
    this.waiting.clear();
    this.report({ problem: '', sentAt: 0 });
  }

  /** Never waits and never throws, so it cannot hold up the alarm here. */
  send(alert: Alert, repeated: boolean): void {
    if (!this.choice.on) return;
    const now = Date.now();
    if (repeated && now - (this.lastSent.get(alert.id) ?? 0) < REMIND_MS) return;
    this.lastSent.set(alert.id, now);
    for (const [id, time] of this.lastSent) if (now - time > REMIND_MS) this.lastSent.delete(id);

    if (this.waiting.size >= MAX_WAITING) this.drop([...this.waiting][0]!);
    const body = JSON.stringify({
      topic: this.choice.topic,
      ...messageFor(alert, repeated),
      priority: 5, // rings again and again, also for a test, to hear what a fall sounds like
    });
    const item: Waiting = { body, since: now, attempts: 0 };
    this.waiting.add(item);
    void this.attempt(item);
  }

  private async attempt(item: Waiting): Promise<void> {
    let problem = 'No connection to the server.';
    let final = false;
    try {
      const { ok, status } = await this.fetch(this.choice.server, {
        method: 'POST',
        body: item.body,
        headers: { 'Content-Type': 'application/json' },
        credentials: 'omit',
        signal: AbortSignal.timeout(TIMEOUT_MS),
      });
      if (!this.waiting.has(item)) return; // switched off meanwhile
      if (ok) {
        this.drop(item);
        this.report({ problem: '', sentAt: Date.now() });
        return;
      }
      problem = status === 429 ? 'The limit of the server is reached.' : `The server refused it (${status}).`;
      // Trying again helps when the server is busy, not when it does not accept this.
      final = status < 500 && status !== 429 && status !== 408;
    } catch {
      if (!this.waiting.has(item)) return;
    }

    if (final || Date.now() - item.since >= GIVE_UP_MS) {
      this.drop(item);
      this.report({ ...this.status, problem: `${problem} An alert was not sent.` });
      return;
    }
    this.report({ ...this.status, problem: `${problem} Trying again…` });
    const wait = RETRY_MS[Math.min(item.attempts++, RETRY_MS.length - 1)];
    item.timer = setTimeout(() => void this.attempt(item), wait);
  }

  private drop(item: Waiting): void {
    clearTimeout(item.timer);
    this.waiting.delete(item);
  }

  private report(status: PhoneStatus): void {
    this.status = status;
    this.onStatus(status);
  }
}
