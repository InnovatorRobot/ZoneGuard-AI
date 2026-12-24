import { describeSource } from '../shared/status';
import type { Alert, AppState, EngineCommand, EngineMessage, ThemeChoice } from '../shared/types';

const MAX_ALERTS = 200;
/** Nobody watched for this long raises an alert, like a camera that is offline. */
const DOWN_ALERT_MS = 30_000;
/** A restart only counts once it has worked for a while, not between two crashes. */
const STABLE_MS = 10_000;

const TITLES: Record<Alert['kind'], string> = {
  fall: 'Fall detected',
  ground: 'Person on the ground',
  offline: 'Camera offline',
  test: 'Test alert',
};

export interface StoreEvents {
  changed(state: AppState): void;
  command(command: EngineCommand): void;
  /** Play the alarm and show a notification, as far as switched on. */
  alerted(alert: Alert, repeated: boolean): void;
}

/** The state of the app. Windows only show it, so all of them agree. */
export class Store {
  state: AppState;
  private nextAlertId = 1;
  /** Zones keep their number for good, so old alerts never mean a new zone. */
  private nextZoneId = 1;
  /** With its password, to start again after a crash. Never sent to a window. */
  private wantedSource: string | null = null;
  /** The last address as shown (without its password) and in full. */
  private known = { shown: '', full: '' };
  private downTimer: NodeJS.Timeout | undefined;
  private stableTimer: NodeJS.Timeout | undefined;

  constructor(
    theme: ThemeChoice,
    notifications: boolean,
    private readonly events: StoreEvents,
  ) {
    this.state = {
      engine: 'starting',
      missingModels: [],
      phase: 'stopped',
      source: '0',
      sourceKey: '',
      startError: '',
      ended: false,
      zones: [],
      zoneProblem: '',
      settings: {
        cooldownSeconds: 5,
        sound: true,
        desktop: true,
        confirmMs: 200,
        lyingAlertMs: 10_000,
        minFallScore: 0.05,
        minLyingScore: 0.05,
      },
      modelProblem: '',
      cameraLost: false,
      stalled: false,
      slowFps: 0,
      settingsProblem: '',
      saveProblem: '',
      alerts: [],
      notifications,
      theme,
    };
  }

  private set(change: Partial<AppState>): void {
    this.state = { ...this.state, ...change };
    this.events.changed(this.state);
  }

  onEngineMessage(message: EngineMessage): void {
    switch (message.type) {
      case 'ready':
        this.set({ engine: 'ready', missingModels: message.missingModels });
        if (this.wantedSource !== null) {
          this.events.command({ type: 'start', source: this.wantedSource });
        }
        break;
      case 'state':
        this.nextZoneId = Math.max(this.nextZoneId, ...message.zones.map((zone) => zone.id + 1));
        if (this.wantedSource !== null && message.phase !== 'stopped') {
          this.known = { shown: message.source, full: this.wantedSource };
        }
        // The engine first reports "stopped" after a crash, before it starts again.
        if (message.phase === 'stopped' && this.wantedSource !== null) {
          if (!message.error && !message.ended) return;
          this.wantedSource = null;
          this.clearDown();
        }
        this.set({
          phase: message.phase,
          source: message.source,
          sourceKey: message.sourceKey,
          zones: message.zones,
          startError: message.error,
          ended: message.ended,
        });
        if (message.phase === 'running' && this.downTimer) {
          clearTimeout(this.stableTimer);
          this.stableTimer = setTimeout(() => this.clearDown(), STABLE_MS);
        }
        break;
      case 'zones':
        this.set({ zones: message.zones, zoneProblem: message.problem });
        break;
      case 'settings':
        this.set({ settings: message.settings });
        break;
      case 'problems':
        this.set({
          modelProblem: message.model,
          cameraLost: message.cameraLost,
          stalled: message.stalled,
          slowFps: message.slowFps,
          settingsProblem: message.settings,
          saveProblem: message.save,
        });
        break;
      case 'alert':
        if (message.kind === 'offline') {
          this.addAlert('offline', describeSource(this.state.source));
        } else {
          const place = message.zoneId === 0 ? 'Full picture' : message.zone;
          this.addAlert(message.kind, `${place}, Person ${message.person}`, message.zoneId);
        }
        break;
      case 'alive':
      case 'error':
        break;
    }
  }

  onEngineDown(failed: boolean): void {
    clearTimeout(this.stableTimer);
    this.set({
      engine: failed ? 'failed' : 'restarting',
      cameraLost: false,
      stalled: false,
      slowFps: 0,
      modelProblem: '',
    });
    if (this.wantedSource !== null && !this.downTimer) {
      this.downTimer = setTimeout(() => {
        this.addAlert('offline', 'The detection stopped working');
      }, DOWN_ALERT_MS);
    }
  }

  private clearDown(): void {
    clearTimeout(this.downTimer);
    clearTimeout(this.stableTimer);
    this.downTimer = undefined;
  }

  private addAlert(kind: Alert['kind'], detail: string, zoneId?: number): void {
    // The engine repeats an alert while somebody stays on the ground. That sounds
    // the alarm again, but one entry with the time of the fall is enough.
    const open = this.state.alerts.find(
      (item) => item.status === 'open' && item.kind === kind && item.detail === detail,
    );
    if (open) {
      this.events.alerted(open, true);
      return;
    }
    const alert: Alert = {
      id: this.nextAlertId++,
      kind,
      title: TITLES[kind],
      detail,
      time: Date.now(),
      ...(zoneId === undefined ? {} : { zoneId }),
      status: kind === 'fall' || kind === 'ground' ? 'open' : 'info',
    };
    // Open alerts are never dropped, however many there are.
    const older = this.state.alerts.filter(
      (item, index) => item.status === 'open' || index < MAX_ALERTS - 1,
    );
    this.set({ alerts: [alert, ...older] });
    this.events.alerted(alert, false);
  }

  // --- What the windows ask for ---

  start(shown: string): void {
    const source = shown === this.known.shown ? this.known.full : shown;
    this.wantedSource = source;
    this.set({ startError: '', ended: false });
    this.events.command({ type: 'start', source });
  }

  stop(): void {
    this.wantedSource = null;
    this.clearDown();
    this.events.command({ type: 'stop' });
    if (this.state.engine !== 'ready') this.set({ phase: 'stopped' });
  }

  get monitoring(): boolean {
    return this.wantedSource !== null;
  }

  setZones(zones: AppState['zones']): void {
    // A new zone comes with the number 0.
    const numbered = zones.map((zone) => (zone.id > 0 ? zone : { ...zone, id: this.nextZoneId++ }));
    this.events.command({ type: 'setZones', zones: numbered });
  }

  setSettings(settings: Partial<AppState['settings']>): void {
    this.events.command({ type: 'setSettings', settings });
  }

  setTheme(theme: ThemeChoice): void {
    this.set({ theme });
  }

  acknowledge(): void {
    this.set({
      alerts: this.state.alerts.map((alert) =>
        alert.status === 'open' ? { ...alert, status: 'acknowledged' } : alert,
      ),
    });
  }

  clearAlerts(): void {
    this.set({ alerts: this.state.alerts.filter((alert) => alert.status === 'open') });
  }

  testAlert(): void {
    this.addAlert('test', 'Sent from Settings');
  }
}
