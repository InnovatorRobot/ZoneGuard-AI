import { mkdirSync, readFileSync, renameSync, writeFileSync } from 'node:fs';
import { dirname } from 'node:path';
import type { ThemeChoice } from '../shared/types';

export interface Bounds {
  x: number;
  y: number;
  width: number;
  height: number;
}

/** How the windows look. Zones and settings are saved by the engine. */
export interface Prefs {
  theme: ThemeChoice;
  main?: Bounds;
  mini?: Bounds;
}

export const isTheme = (value: unknown): value is ThemeChoice =>
  value === 'auto' || value === 'dark' || value === 'light';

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
      ...(main && { main }),
      ...(mini && { mini }),
    };
  } catch {
    return { theme: 'auto' }; // the first start, or a damaged file
  }
}

export function savePrefs(path: string, prefs: Prefs): void {
  try {
    mkdirSync(dirname(path), { recursive: true });
    writeFileSync(`${path}.tmp`, JSON.stringify(prefs, null, 2));
    renameSync(`${path}.tmp`, path);
  } catch {
    // Only the look is lost, which is not worth a message.
  }
}
