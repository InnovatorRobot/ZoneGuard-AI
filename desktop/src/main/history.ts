import { mkdirSync, readdirSync, readFileSync, renameSync, rmSync, statSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import type { Alert } from '../shared/types';

const KINDS = ['fall', 'ground', 'entry', 'stay', 'absence', 'offline', 'test'];
const STATUSES = ['open', 'acknowledged', 'info'];

function isAlert(value: unknown): value is Alert {
  const alert = value as Alert | null;
  return (
    Number.isSafeInteger(alert?.id) &&
    Number.isFinite(alert?.time) &&
    KINDS.includes(alert!.kind) &&
    STATUSES.includes(alert!.status) &&
    typeof alert!.title === 'string' &&
    typeof alert!.detail === 'string'
  );
}

/** Keeps the alerts and their pictures in a folder only this user can read. */
export class History {
  /** Why alerts are not kept, or ''. */
  problem = '';
  private readonly file: string;
  private readonly pictures: string;
  private known = new Set<number>();

  constructor(folder: string) {
    this.file = join(folder, 'alerts.json');
    this.pictures = join(folder, 'pictures');
  }

  load(): Alert[] {
    try {
      const saved: unknown = JSON.parse(readFileSync(this.file, 'utf8'));
      if (!Array.isArray(saved)) throw new Error('Not a list of alerts');
      const alerts = saved.filter(isAlert);
      this.known = new Set(alerts.map(({ id }) => id));
      return alerts;
    } catch (error) {
      if ((error as NodeJS.ErrnoException).code === 'ENOENT') return []; // the first start
      console.error(error);
      this.problem = 'The alert history could not be read. A new one was started.';
      try {
        renameSync(this.file, `${this.file}.damaged`);
      } catch (moveError) {
        console.error(moveError);
      }
      return [];
    }
  }

  /** Writes the list and deletes the pictures of alerts that are no longer in it. */
  save(alerts: Alert[]): void {
    try {
      mkdirSync(this.pictures, { recursive: true, mode: 0o700 });
      writeFileSync(`${this.file}.tmp`, JSON.stringify(alerts), { mode: 0o600 });
      renameSync(`${this.file}.tmp`, this.file);
      this.problem = '';
    } catch (error) {
      console.error(error);
      this.problem = 'Alerts cannot be saved. They are lost when ZoneGuard closes.';
      return;
    }
    const kept = new Set(alerts.map(({ id }) => id));
    for (const id of this.known) if (!kept.has(id)) rmSync(this.picturePath(id), { force: true });
    this.known = kept;
  }

  savePicture(id: number, jpeg: Uint8Array): boolean {
    try {
      mkdirSync(this.pictures, { recursive: true, mode: 0o700 });
      writeFileSync(this.picturePath(id), jpeg, { mode: 0o600 });
      return true;
    } catch (error) {
      console.error(error);
      return false;
    }
  }

  readPicture(id: number): Uint8Array | null {
    try {
      return readFileSync(this.picturePath(id));
    } catch {
      return null;
    }
  }

  /** Deletes old pictures that belong to no alert, for example after a crash. */
  deleteLeftovers(before: number): void {
    try {
      for (const name of readdirSync(this.pictures)) {
        const id = Number(/^(\d+)\.jpg$/.exec(name)?.[1] ?? NaN);
        if (Number.isNaN(id) || this.known.has(id)) continue;
        if (statSync(this.picturePath(id)).mtimeMs < before) rmSync(this.picturePath(id));
      }
    } catch (error) {
      if ((error as NodeJS.ErrnoException).code !== 'ENOENT') console.error(error);
    }
  }

  private picturePath(id: number): string {
    return join(this.pictures, `${id}.jpg`);
  }
}

/** A table for a spreadsheet. The time is the local one. */
export function toCsv(alerts: Alert[]): string {
  const cell = (value: string) => {
    // A spreadsheet would run a zone name such as "=1+1" as a formula.
    const text = /^[=+\-@\t\r]/.test(value) ? `'${value}` : value;
    return `"${text.replaceAll('"', '""')}"`;
  };
  const time = (value: number) => {
    const local = new Date(value - new Date(value).getTimezoneOffset() * 60_000);
    return local.toISOString().slice(0, 19).replace('T', ' ');
  };
  const rows = alerts.map((alert) => [
    time(alert.time),
    alert.title,
    alert.detail,
    alert.source ?? '',
    alert.score === undefined ? '' : `${Math.round(alert.score * 100)} %`,
    alert.falseAlarm ? 'False alarm' : { open: 'Not acknowledged', acknowledged: 'Acknowledged', info: '' }[alert.status],
  ]);
  const table = [['Time', 'Alert', 'Details', 'Camera or video', 'Score', 'Status'], ...rows];
  // The mark at the start tells spreadsheets that this is UTF-8.
  return `\uFEFF${table.map((row) => row.map(cell).join(',')).join('\r\n')}\r\n`;
}
