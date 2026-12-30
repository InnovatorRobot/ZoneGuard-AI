import { describeSource, isUrgent } from '../shared/status';
import type { Alert, AppState, EngineCommand, EngineMessage, HistoryChoice, PhoneChoice, PhoneStatus, ThemeChoice } from '../shared/types';

const MAX_ALERTS = 1000;
const DAY_MS = 24 * 60 * 60 * 1000;
/** Nobody watched for this long raises an alert, like a camera that is offline. */
const DOWN_ALERT_MS = 30_000;
/** A restart only counts once it has worked for a while, not between two crashes. */
const STABLE_MS = 10_000;

const TITLES: Record<Alert['kind'], string> = {
  fall: 'Fall detected',
  ground: 'Person on the ground',
  entry: 'No-entry zone entered',
  stay: 'Stayed too long',
  absence: 'Nobody seen',
  offline: 'Camera offline',
  test: 'Test alert',
};

export interface StoreEvents {
  changed(state: AppState): void;
  command(command: EngineCommand): void;
  /** Play the alarm and show a notification, as far as switched on. */
  alerted(alert: Alert, repeated: boolean): void;
  /** Save the current picture if that is wanted. True when it was saved. */
  takePicture(alert: Alert): boolean;
}

/** The state of the app. Windows only show it, so all of them agree. */
export class Store {
  state: AppState;
  private nextAlertId: number;
  /** Alerts below this number are from before the app was started. */
  private readonly firstNewId: number;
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
    history: HistoryChoice,
    alerts: Alert[],
    phone: PhoneChoice,
    private readonly events: StoreEvents,
  ) {
    // From the time, so a number is not used again even if the history was lost.
    this.firstNewId = alerts.reduce((next, { id }) => Math.max(next, id + 1), Date.now());
    this.nextAlertId = this.firstNewId;
    this.state = {
      engine: 'starting',
      fallModel: false,
      modelProblems: [],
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
      alerts,
      history,
      historyProblem: '',
      phone,
      phoneStatus: { problem: '', sentAt: 0 },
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
        this.set({ engine: 'ready', fallModel: message.fallModel, modelProblems: message.modelProblems });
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
        } else if (message.kind === 'absence') {
          this.addAlert('absence', message.zone, { zoneId: message.zoneId });
        } else {
          const place = message.zoneId === 0 ? 'Full picture' : message.zone;
          this.addAlert(message.kind, `${place}, Person ${message.person}`, {
            zoneId: message.zoneId,
            ...(message.score === undefined ? {} : { score: message.score }),
          });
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

  private addAlert(kind: Alert['kind'], detail: string, more: Partial<Alert> = {}): void {
    // The engine repeats an alert while somebody stays on the ground. That sounds
    // the alarm again, but one entry with the time of the fall is enough.
    const open = this.state.alerts.find(
      (item) =>
        item.id >= this.firstNewId && // yesterday's Person 1 was somebody else
        item.status === 'open' &&
        item.kind === kind &&
        item.detail === detail,
    );
    if (open) {
      this.events.alerted(open, true);
      return;
    }
    const aboutPerson = isUrgent(kind);
    const alert: Alert = {
      id: this.nextAlertId++,
      kind,
      title: TITLES[kind],
      detail,
      time: Date.now(),
      ...(kind === 'test' ? {} : { source: describeSource(this.state.source) }),
      ...more,
      status: aboutPerson ? 'open' : 'info',
    };
    // Open alerts are never dropped, however many there are.
    const older = this.state.alerts.filter(
      (item, index) => item.status === 'open' || index < MAX_ALERTS - 1,
    );
    this.set({ alerts: [alert, ...older] });
    this.events.alerted(alert, false);
    // Last, so that nothing about the picture can delay the alarm.
    if (aboutPerson && this.events.takePicture(alert)) this.change(alert.id, { picture: true });
  }

  private change(id: number, part: Partial<Alert>): void {
    this.set({
      alerts: this.state.alerts.map((alert) => (alert.id === id ? { ...alert, ...part } : alert)),
    });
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

  /** Also acknowledges it, because somebody must have looked. */
  markFalseAlarm(id: number, falseAlarm: boolean): void {
    const alert = this.state.alerts.find((item) => item.id === id);
    if (alert && alert.status !== 'info') this.change(id, { status: 'acknowledged', falseAlarm });
  }

  /** Alerts that nobody has acknowledged always stay. */
  deleteAlerts(): void {
    this.set({ alerts: this.state.alerts.filter((alert) => alert.status === 'open') });
  }

  deleteOldAlerts(): void {
    const oldest = Date.now() - this.state.history.keepDays * DAY_MS;
    const alerts = this.state.alerts.filter(
      (alert) => alert.status === 'open' || alert.time >= oldest,
    );
    if (alerts.length < this.state.alerts.length) this.set({ alerts });
  }

  setHistory(history: HistoryChoice): void {
    this.set({ history });
  }

  setPhone(phone: PhoneChoice): void {
    this.set({ phone });
  }

  setPhoneStatus(phoneStatus: PhoneStatus): void {
    this.set({ phoneStatus });
  }

  setHistoryProblem(historyProblem: string): void {
    if (historyProblem !== this.state.historyProblem) this.set({ historyProblem });
  }

  testAlert(): void {
    this.addAlert('test', 'Sent from Settings');
  }
}
