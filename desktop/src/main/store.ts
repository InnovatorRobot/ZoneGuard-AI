import { describeSource, isUrgent, MAX_CAMERAS } from '../shared/status';
import type { Alert, AppState, CameraState, EngineCommand, EngineMessage, HistoryChoice, PhoneChoice, PhoneStatus, ThemeChoice } from '../shared/types';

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
  command(cameraId: number, command: EngineCommand): void;
  /** Play the alarm and show a notification, as far as switched on. */
  alerted(alert: Alert, repeated: boolean): void;
  /** Save the current picture if that is wanted. True when it was saved. */
  takePicture(alert: Alert): boolean;
}

/** What the windows never see of a camera. */
interface Private {
  /** With its password, to start again after a crash. */
  wantedSource: string | null;
  /** The last address as shown (without its password) and in full. */
  known: { shown: string; full: string };
  /** Zones keep their number for good, so old alerts never mean a new zone. */
  nextZoneId: number;
  /** As its detection program reported them. */
  settings?: AppState['settings'];
  downTimer?: NodeJS.Timeout | undefined;
  stableTimer?: NodeJS.Timeout | undefined;
}

const isWebcam = (source: string) => /^\d+$/.test(source);

const newCamera = (id: number, name: string): CameraState => ({
  id,
  name,
  engine: 'starting',
  modelProblems: [],
  phase: 'stopped',
  source: '0',
  sourceKey: '',
  startError: '',
  ended: false,
  zones: [],
  zoneProblem: '',
  modelProblem: '',
  cameraLost: false,
  stalled: false,
  slowFps: 0,
  settingsProblem: '',
  saveProblem: '',
});

/** The state of the app. Windows only show it, so all of them agree. */
export class Store {
  state: AppState;
  private nextAlertId: number;
  /** Alerts below this number are from before the app was started. */
  private readonly firstNewId: number;
  private readonly hidden = new Map<number, Private>();

  constructor(
    theme: ThemeChoice,
    notifications: boolean,
    history: HistoryChoice,
    alerts: Alert[],
    phone: PhoneChoice,
    cameras: { id: number; name: string }[],
    showPose: boolean,
    private readonly events: StoreEvents,
  ) {
    // From the time, so a number is not used again even if the history was lost.
    this.firstNewId = alerts.reduce((next, { id }) => Math.max(next, id + 1), Date.now());
    this.nextAlertId = this.firstNewId;
    for (const { id } of cameras) this.addPrivate(id);
    this.state = {
      cameras: cameras.map(({ id, name }) => newCamera(id, name)),
      shown: cameras.length === 1 ? cameras[0]!.id : null,
      settings: {
        cooldownSeconds: 5,
        sound: true,
        desktop: true,
        confirmMs: 200,
        lyingAlertMs: 10_000,
      },
      alerts,
      history,
      historyProblem: '',
      phone,
      phoneStatus: { problem: '', sentAt: 0 },
      notifications,
      theme,
      showPose,
    };
  }

  private set(change: Partial<AppState>): void {
    this.state = { ...this.state, ...change };
    this.events.changed(this.state);
  }

  private addPrivate(id: number): void {
    this.hidden.set(id, { wantedSource: null, known: { shown: '', full: '' }, nextZoneId: 1 });
  }

  camera(id: number): CameraState | undefined {
    return this.state.cameras.find((camera) => camera.id === id);
  }

  private setCamera(id: number, change: Partial<CameraState>): void {
    this.set({
      cameras: this.state.cameras.map((camera) => (camera.id === id ? { ...camera, ...change } : camera)),
    });
  }

  onEngineMessage(id: number, message: EngineMessage): void {
    const hidden = this.hidden.get(id);
    const camera = this.camera(id);
    if (!hidden || !camera) return; // removed a moment ago
    switch (message.type) {
      case 'ready':
        this.setCamera(id, { engine: 'ready', modelProblems: message.modelProblems });
        if (hidden.wantedSource !== null) {
          this.events.command(id, { type: 'start', source: hidden.wantedSource });
        }
        break;
      case 'state':
        hidden.nextZoneId = Math.max(hidden.nextZoneId, ...message.zones.map((zone) => zone.id + 1));
        if (hidden.wantedSource !== null && message.phase !== 'stopped') {
          hidden.known = { shown: message.source, full: hidden.wantedSource };
        }
        // The engine first reports "stopped" after a crash, before it starts again.
        if (message.phase === 'stopped' && hidden.wantedSource !== null) {
          if (!message.error && !message.ended) return;
          hidden.wantedSource = null;
          this.clearDown(hidden);
        }
        this.setCamera(id, {
          phase: message.phase,
          source: message.source,
          sourceKey: message.sourceKey,
          zones: message.zones,
          startError: message.error,
          ended: message.ended,
        });
        if (message.phase === 'running' && hidden.downTimer) {
          clearTimeout(hidden.stableTimer);
          hidden.stableTimer = setTimeout(() => this.clearDown(hidden), STABLE_MS);
        }
        break;
      case 'zones':
        this.setCamera(id, { zones: message.zones, zoneProblem: message.problem });
        break;
      case 'settings':
        hidden.settings = message.settings;
        this.shareSettings();
        break;
      case 'problems':
        this.setCamera(id, {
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
          this.addAlert('offline', '', camera);
        } else if (message.kind === 'absence') {
          this.addAlert('absence', message.zone, camera, message.zoneId);
        } else {
          const place = message.zoneId === 0 ? 'Full picture' : message.zone;
          this.addAlert(message.kind, `${place}, Person ${message.person}`, camera, message.zoneId);
        }
        break;
      case 'alive':
      case 'error':
        break;
    }
  }

  /** Every camera follows the settings of the first one. */
  private shareSettings(): void {
    const [first, ...others] = this.state.cameras;
    const settings = this.hidden.get(first!.id)?.settings;
    if (!settings) return;
    this.set({ settings });
    for (const { id } of others) {
      const own = this.hidden.get(id)?.settings;
      const keys = Object.keys(settings) as (keyof typeof settings)[];
      if (own && keys.some((key) => own[key] !== settings[key])) {
        this.events.command(id, { type: 'setSettings', settings });
      }
    }
  }

  onEngineDown(id: number, failed: boolean): void {
    const hidden = this.hidden.get(id);
    if (!hidden) return;
    clearTimeout(hidden.stableTimer);
    this.setCamera(id, {
      engine: failed ? 'failed' : 'restarting',
      cameraLost: false,
      stalled: false,
      slowFps: 0,
      modelProblem: '',
    });
    if (hidden.wantedSource !== null && !hidden.downTimer) {
      hidden.downTimer = setTimeout(() => {
        this.addAlert('offline', 'The detection stopped working', this.camera(id));
      }, DOWN_ALERT_MS);
    }
  }

  private clearDown(hidden: Private): void {
    clearTimeout(hidden.downTimer);
    clearTimeout(hidden.stableTimer);
    hidden.downTimer = undefined;
  }

  private addAlert(kind: Alert['kind'], text: string, camera?: CameraState, zoneId?: number): void {
    const several = this.state.cameras.length > 1;
    const source = camera && describeSource(camera.source);
    let detail = text || source || '';
    if (camera && several) {
      // "Full picture, Person 1" becomes "Hallway, Person 1".
      if (!text) detail = camera.name;
      else if (zoneId === 0) detail = text.replace('Full picture', () => camera.name);
      else detail = `${camera.name}: ${text}`;
    }
    // The engine repeats an alert while somebody stays on the ground. That sounds
    // the alarm again, but one entry with the time of the fall is enough.
    const open = this.state.alerts.find(
      (item) =>
        item.id >= this.firstNewId && // yesterday's Person 1 was somebody else
        item.status === 'open' &&
        item.kind === kind &&
        item.cameraId === camera?.id &&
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
      ...(camera && { cameraId: camera.id, source: source! }),
      ...(camera && several && { cameraName: camera.name }),
      ...(zoneId !== undefined && { zoneId }),
      status: aboutPerson ? 'open' : 'info',
    };
    // Whoever needs help comes to the front, unless the camera in front has an alert too.
    const busy = this.state.alerts.some(
      (item) => item.status === 'open' && item.cameraId === this.state.shown,
    );
    // Open alerts are never dropped, however many there are.
    const older = this.state.alerts.filter(
      (item, index) => item.status === 'open' || index < MAX_ALERTS - 1,
    );
    this.set({
      alerts: [alert, ...older],
      ...(aboutPerson && camera && !busy && { shown: camera.id }),
    });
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

  start(id: number, shown: string): void {
    const hidden = this.hidden.get(id);
    if (!hidden) return;
    // A webcam can only be opened once, and would otherwise only fail with a vague message.
    const other = this.state.cameras.find((camera) => {
      const used = this.hidden.get(camera.id)!.wantedSource;
      return camera.id !== id && used !== null && isWebcam(used) && isWebcam(shown) && Number(used) === Number(shown);
    });
    if (other) {
      this.setCamera(id, { startError: `${other.name} already uses this camera.`, ended: false });
      return;
    }
    const source = shown === hidden.known.shown ? hidden.known.full : shown;
    hidden.wantedSource = source;
    this.setCamera(id, { startError: '', ended: false });
    this.events.command(id, { type: 'start', source });
  }

  startAll(): void {
    for (const { id, source } of this.state.cameras) {
      const camera = this.camera(id)!;
      const idle = camera.phase === 'stopped' && this.hidden.get(id)!.wantedSource === null;
      if (idle && camera.engine === 'ready' && source) this.start(id, source);
    }
  }

  /** One camera, or all of them. */
  stop(only?: number): void {
    for (const { id, engine } of this.state.cameras) {
      const hidden = this.hidden.get(id)!;
      if (only !== undefined && id !== only) continue;
      hidden.wantedSource = null;
      this.clearDown(hidden);
      this.events.command(id, { type: 'stop' });
      if (engine !== 'ready') this.setCamera(id, { phase: 'stopped' });
    }
  }

  /** Whether any camera should be watched. */
  get monitoring(): boolean {
    return [...this.hidden.values()].some(({ wantedSource }) => wantedSource !== null);
  }

  // --- Cameras ---

  addCamera(id: number): CameraState | null {
    const { cameras } = this.state;
    if (cameras.length >= MAX_CAMERAS) return null;
    let number = cameras.length + 1;
    while (cameras.some(({ name }) => name === `Camera ${number}`)) number++;
    const camera = { ...newCamera(id, `Camera ${number}`), source: '' };
    this.addPrivate(id);
    this.set({ cameras: [...cameras, camera], shown: id });
    return camera;
  }

  renameCamera(id: number, name: string): void {
    if (name) this.setCamera(id, { name });
  }

  /** The last one stays: the app always has a camera to set up. */
  removeCamera(id: number): boolean {
    const hidden = this.hidden.get(id);
    if (!hidden || this.state.cameras.length < 2) return false;
    this.clearDown(hidden);
    this.hidden.delete(id);
    const cameras = this.state.cameras.filter((camera) => camera.id !== id);
    const { shown } = this.state;
    this.set({ cameras, shown: cameras.length === 1 ? cameras[0]!.id : shown === id ? null : shown });
    return true;
  }

  look(id: number | null): void {
    const { cameras, shown } = this.state;
    const wanted = cameras.length === 1 ? cameras[0]!.id : id;
    if (wanted !== shown && (wanted === null || this.camera(wanted))) this.set({ shown: wanted });
  }

  setZones(id: number, zones: CameraState['zones']): void {
    const hidden = this.hidden.get(id);
    if (!hidden) return;
    // A new zone comes with the number 0.
    const numbered = zones.map((zone) => (zone.id > 0 ? zone : { ...zone, id: hidden.nextZoneId++ }));
    this.events.command(id, { type: 'setZones', zones: numbered });
  }

  setSettings(settings: Partial<AppState['settings']>): void {
    // The first one checks and answers them, and the others follow.
    this.events.command(this.state.cameras[0]!.id, { type: 'setSettings', settings });
  }

  setShowPose(showPose: boolean): void {
    this.set({ showPose });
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
