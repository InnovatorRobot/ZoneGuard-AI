import { mkdirSync, readFileSync, renameSync, writeFileSync } from 'node:fs';
import { dirname } from 'node:path';
import type { HistoryChoice, PhoneChoice, ThemeChoice } from '../shared/types';
import { phoneFrom } from './phone';

export interface Bounds {
  x: number;
  y: number;
  width: number;
  height: number;
}

/** What only this app needs. Zones and settings are saved by the engine. */
export interface Prefs {
  theme: ThemeChoice;
  history: HistoryChoice;
  phone: PhoneChoice;
  main?: Bounds;
  mini?: Bounds;
}

export const isTheme = (value: unknown): value is ThemeChoice =>
  value === 'auto' || value === 'dark' || value === 'light';

export const MAX_KEEP_DAYS = 365;

/** Pictures of people are only saved after somebody has chosen it. */
export function historyFrom(value: unknown): HistoryChoice {
  const saved = value as Partial<HistoryChoice> | undefined;
  const days = saved?.keepDays;
  return {
    savePictures: saved?.savePictures === true,
    keepDays: Number.isInteger(days) ? Math.max(1, Math.min(MAX_KEEP_DAYS, days!)) : 30,
  };
}

function boundsFrom(value: unknown): Bounds | undefined {
  const bounds = value as Bounds | undefined;
  const numbers = [bounds?.x, bounds?.y, bounds?.width, bounds?.height];
  return numbers.every(Number.isInteger) ? bounds : undefined;
}

export function loadPrefs(path: string): Prefs {
  try {
    const saved = JSON.parse(readFileSync(path, 'utf8'));
    const [main, mini] = [boundsFrom(saved.main), boundsFrom(saved.mini)];
    return {
      theme: isTheme(saved.theme) ? saved.theme : 'auto',
      history: historyFrom(saved.history),
      phone: phoneFrom(saved.phone),
      ...(main && { main }),
      ...(mini && { mini }),
    };
  } catch {
    return { theme: 'auto', history: historyFrom(undefined), phone: phoneFrom(undefined) }; // the first start, or a damaged file
  }
}

export function savePrefs(path: string, prefs: Prefs): void {
  try {
    mkdirSync(dirname(path), { recursive: true });
    writeFileSync(`${path}.tmp`, JSON.stringify(prefs, null, 2), { mode: 0o600 });
    renameSync(`${path}.tmp`, path);
  } catch {
    // Only a few choices are lost, which is not worth a message.
  }
}
