import { mkdirSync, readFileSync, renameSync, writeFileSync } from 'node:fs';
import { dirname } from 'node:path';
import { MAX_CAMERAS } from '../shared/status';
import type { HistoryChoice, PhoneChoice, ThemeChoice } from '../shared/types';
import { phoneFrom } from './phone';

export interface Bounds {
  x: number;
  y: number;
  width: number;
  height: number;
}

/** What it watches and where the zones are is known by the detection program of each. */
export interface SavedCamera {
  id: number;
  name: string;
}

/** What only this app needs. Zones and settings are saved by the engine. */
export interface Prefs {
  theme: ThemeChoice;
  showPose: boolean;
  history: HistoryChoice;
  phone: PhoneChoice;
  cameras: SavedCamera[];
  /** The number for the next camera. */
  nextCameraId: number;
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

export function cleanName(value: unknown): string {
  return typeof value === 'string' ? value.trim().replace(/\s+/g, ' ').slice(0, 40) : '';
}

/** At least the first camera. */
export function camerasFrom(value: unknown): SavedCamera[] {
  const seen = new Set<number>();
  const cameras: SavedCamera[] = [];
  for (const item of Array.isArray(value) ? (value as Partial<SavedCamera | null>[]) : []) {
    const id = item?.id;
    if (!Number.isSafeInteger(id) || id! < 1 || seen.has(id!) || cameras.length >= MAX_CAMERAS) continue;
    seen.add(id!);
    cameras.push({ id: id!, name: cleanName(item?.name) || `Camera ${id}` });
  }
  return cameras.length > 0 ? cameras : [{ id: 1, name: 'Camera 1' }];
}

export function loadPrefs(path: string): Prefs {
  try {
    const saved = JSON.parse(readFileSync(path, 'utf8'));
    const cameras = camerasFrom(saved.cameras);
    const next = Math.max(...cameras.map(({ id }) => id)) + 1;
    const [main, mini] = [boundsFrom(saved.main), boundsFrom(saved.mini)];
    return {
      theme: isTheme(saved.theme) ? saved.theme : 'auto',
      showPose: saved.showPose !== false,
      history: historyFrom(saved.history),
      phone: phoneFrom(saved.phone),
      cameras,
      nextCameraId: Number.isSafeInteger(saved.nextCameraId) ? Math.max(next, saved.nextCameraId) : next,
      ...(main && { main }),
      ...(mini && { mini }),
    };
  } catch {
    // The first start, or a damaged file.
    return {
      theme: 'auto',
      showPose: true,
      history: historyFrom(undefined),
      phone: phoneFrom(undefined),
      cameras: camerasFrom(undefined),
      nextCameraId: 2,
    };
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
