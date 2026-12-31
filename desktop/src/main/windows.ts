import { join } from 'node:path';
import { BrowserWindow, type BrowserWindowConstructorOptions, screen } from 'electron';
import type { FrameDetails } from '../shared/types';
import type { Bounds } from './prefs';

const LINUX = process.platform === 'linux';

/** Saved bounds, unless that screen is no longer connected. */
function onScreen(bounds: Bounds | undefined): Bounds | undefined {
  if (!bounds) return undefined;
  const visible = screen.getAllDisplays().some(({ workArea }) => {
    const width = Math.min(bounds.x + bounds.width, workArea.x + workArea.width);
    const height = Math.min(bounds.y + bounds.height, workArea.y + workArea.height);
    return width - Math.max(bounds.x, workArea.x) > 80 && height - Math.max(bounds.y, workArea.y) > 40;
  });
  return visible ? bounds : undefined;
}

function create(view: 'main' | 'mini', options: BrowserWindowConstructorOptions): BrowserWindow {
  const window = new BrowserWindow({
    title: 'ZoneGuard',
    show: false,
    frame: false,
    // macOS and Windows round the corners themselves.
    ...(LINUX ? { transparent: true, backgroundColor: '#00000000' } : {}),
    ...options,
    webPreferences: {
      preload: join(import.meta.dirname, '../preload/index.cjs'),
      additionalArguments: [`--zoneguard-view=${view}`],
      contextIsolation: true,
      sandbox: true,
      nodeIntegration: false,
      // The alarm must sound at once and also while the window is hidden.
      backgroundThrottling: false,
      autoplayPolicy: 'no-user-gesture-required',
    },
  });
  window.setMenu(null);

  // The app shows nothing but its own page.
  const { webContents } = window;
  webContents.setWindowOpenHandler(() => ({ action: 'deny' }));
  webContents.on('will-navigate', (event) => event.preventDefault());
  webContents.session.setPermissionRequestHandler((_contents, _permission, answer) => answer(false));
  // A crashed page would otherwise stay empty and silent.
  webContents.on('render-process-gone', (_event, { reason }) => {
    if (reason !== 'clean-exit' && !window.isDestroyed()) setTimeout(() => load(window), 500);
  });
  load(window);
  return window;
}

function load(window: BrowserWindow): void {
  if (window.isDestroyed()) return;
  const developing = process.env['ELECTRON_RENDERER_URL'];
  if (developing) void window.loadURL(developing);
  else void window.loadFile(join(import.meta.dirname, '../renderer/index.html'));
}

export function createMainWindow(saved: Bounds | undefined): BrowserWindow {
  return create('main', {
    width: 1280,
    height: 748,
    ...onScreen(saved),
    minWidth: 940,
    minHeight: 640,
  });
}

export function createMiniWindow(saved: Bounds | undefined): BrowserWindow {
  const [width, height] = [392, 342];
  const { workArea } = screen.getPrimaryDisplay();
  const window = create('mini', {
    width,
    height,
    x: workArea.x + workArea.width - width - 24,
    y: workArea.y + workArea.height - height - 24,
    ...onScreen(saved),
    minWidth: 330,
    minHeight: 260,
    maximizable: false,
    fullscreenable: false,
    skipTaskbar: true,
    alwaysOnTop: true,
  });
  window.setAlwaysOnTop(true, 'floating');
  return window;
}

/** Pictures of cameras that are not shown large; more would only cost computing time. */
const SMALL_INTERVAL_MS = 300;

/**
 * Sends pictures to one window, always the newest of each camera, and only as fast
 * as it can show them. A hidden window gets none.
 */
export class FrameFeed {
  /** By camera, the one that has waited longest first. */
  private readonly waiting = new Map<number, { details: FrameDetails; jpeg: Uint8Array }>();
  private readonly sentAt = new Map<number, number>();
  private busy = false;
  /** The camera that gets every picture, or null when all are equally small. */
  large: number | null = null;

  constructor(private readonly window: BrowserWindow) {
    window.webContents.on('did-start-loading', () => (this.busy = true));
    window.on('show', () => this.flush());
    window.on('restore', () => this.flush());
  }

  push(camera: number, details: FrameDetails, jpeg: Uint8Array): void {
    if (camera !== this.large && Date.now() - (this.sentAt.get(camera) ?? 0) < SMALL_INTERVAL_MS) return;
    this.waiting.set(camera, { details, jpeg });
    this.flush();
  }

  /** The window is ready for the next picture. */
  done(): void {
    this.busy = false;
    this.flush();
  }

  clear(camera: number): void {
    this.waiting.delete(camera);
    this.sentAt.delete(camera);
  }

  private flush(): void {
    const { window } = this;
    const [next] = this.waiting;
    if (!next || this.busy || window.isDestroyed()) return;
    if (!window.isVisible() || window.isMinimized()) return;
    const [camera, { details, jpeg }] = next;
    this.waiting.delete(camera);
    this.sentAt.set(camera, Date.now());
    this.busy = true;
    window.webContents.send('frame', camera, details, jpeg);
  }
}
