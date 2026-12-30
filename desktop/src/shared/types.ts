/** What the engine sends and what the windows show. See docs/engine-protocol.md. */

export type ZoneType = 'monitor' | 'noEntry' | 'timeLimit' | 'absence' | 'rest' | 'ignore';
/** Relative to the picture: 0 to 1 from the left and from the top. */
export type Point = [number, number];

export interface Zone {
  id: number;
  name: string;
  type: ZoneType;
  enabled: boolean;
  points: Point[];
  /**
   * When a no-entry or absence zone does its own work, in minutes after midnight. It may
   * span midnight; two equal values mean always.
   */
  alertFrom: number;
  alertTo: number;
  /** For a time limit: staying longer raises an alert. */
  maxStaySeconds: number;
  /** For an absence zone: nobody seen for longer raises an alert. */
  maxAbsenceSeconds: number;
}

export interface Settings {
  cooldownSeconds: number;
  sound: boolean;
  desktop: boolean;
  confirmMs: number;
  lyingAlertMs: number;
  minFallScore: number;
  minLyingScore: number;
}

export interface Person {
  id: number;
  x: number;
  y: number;
  w: number;
  h: number;
  alarm: boolean;
}

export interface FrameDetails {
  width: number;
  height: number;
  people: Person[];
  alarmZones: number[];
}

export type Phase = 'stopped' | 'connecting' | 'running';

/** A model that cannot be used. Without a reason, the file is missing. */
export interface ModelProblem {
  path: string;
  reason: string;
}

export type EngineMessage =
  | { type: 'ready'; protocol: number; fallModel: boolean; modelProblems: ModelProblem[] }
  | { type: 'alive' }
  | {
      type: 'state';
      phase: Phase;
      source: string;
      sourceKey: string;
      zones: Zone[];
      error: string;
      ended: boolean;
    }
  | { type: 'zones'; zones: Zone[]; problem: string }
  | { type: 'settings'; settings: Settings }
  | {
      type: 'problems';
      model: string;
      cameraLost: boolean;
      stalled: boolean;
      slowFps: number;
      settings: string;
      save: string;
    }
  | { type: 'alert'; kind: 'fall' | 'ground' | 'entry' | 'stay'; person: number; zoneId: number; zone: string; score?: number }
  | { type: 'alert'; kind: 'absence'; zoneId: number; zone: string }
  | { type: 'alert'; kind: 'offline' }
  | { type: 'error'; message: string };

export type EngineCommand =
  | { type: 'start'; source: string }
  | { type: 'stop' }
  | { type: 'setZones'; zones: Zone[] }
  | { type: 'setSettings'; settings: Partial<Settings> };

export type AlertKind = 'fall' | 'ground' | 'entry' | 'stay' | 'absence' | 'offline' | 'test';

export interface Alert {
  id: number;
  kind: AlertKind;
  title: string;
  detail: string;
  /** 0 stands for the full picture; missing when it is about no zone. */
  zoneId?: number;
  /** Unix time in milliseconds. */
  time: number;
  /** Alerts about people stay open until somebody has seen them. */
  status: 'open' | 'acknowledged' | 'info';
  /** Somebody looked and nothing had happened. */
  falseAlarm?: boolean;
  /** How sure the detection was, from 0 to 1. */
  score?: number;
  /** The camera or video, without a password. */
  source?: string;
  /** A picture of this moment was saved. */
  picture?: boolean;
}

/** What is kept about alerts. */
export interface HistoryChoice {
  savePictures: boolean;
  keepDays: number;
}

/** Alerts on a phone, through an ntfy server. */
export interface PhoneChoice {
  on: boolean;
  server: string;
  /** Works like a password: whoever knows it can read the alerts. */
  topic: string;
}

export interface PhoneStatus {
  /** Why the last alert has not been sent, or ''. */
  problem: string;
  /** When the server last accepted an alert, or 0. */
  sentAt: number;
}

export type ThemeChoice = 'auto' | 'dark' | 'light';

/** Everything the windows show, except the pictures. */
export interface AppState {
  /** Whether the background program works. */
  engine: 'starting' | 'ready' | 'restarting' | 'failed';
  /** Whether a trained model recognises falls. Otherwise rules do. */
  fallModel: boolean;
  modelProblems: ModelProblem[];
  phase: Phase;
  source: string;
  sourceKey: string;
  /** Why the last start did not work. */
  startError: string;
  /** The video file has played to its end. */
  ended: boolean;
  zones: Zone[];
  zoneProblem: string;
  settings: Settings;
  modelProblem: string;
  cameraLost: boolean;
  stalled: boolean;
  slowFps: number;
  settingsProblem: string;
  saveProblem: string;
  alerts: Alert[];
  history: HistoryChoice;
  historyProblem: string;
  phone: PhoneChoice;
  phoneStatus: PhoneStatus;
  /** Whether this computer can show desktop notifications. */
  notifications: boolean;
  theme: ThemeChoice;
}

export interface Command {
  start: [source: string];
  stop: [];
  setZones: [zones: Zone[]];
  setSettings: [settings: Partial<Settings>];
  setTheme: [theme: ThemeChoice];
  acknowledge: [];
  markFalseAlarm: [id: number, falseAlarm: boolean];
  setHistory: [choice: Partial<HistoryChoice>];
  setPhone: [choice: Partial<Pick<PhoneChoice, 'on' | 'server'>>];
  newTopic: [];
  copyTopic: [];
  deleteAlerts: [];
  exportAlerts: [];
  testAlert: [];
  openModels: [];
  openMini: [];
  closeMini: [];
  minimize: [];
  toggleMaximize: [];
  close: [];
}

/** What a window can do, provided by the preload script. */
export interface Api {
  view: 'main' | 'mini';
  getState(): Promise<AppState>;
  onState(listener: (state: AppState) => void): () => void;
  /** The next picture is only sent once the returned promise has finished. */
  onFrame(listener: (details: FrameDetails, jpeg: Uint8Array) => Promise<void>): () => void;
  /** Play the alarm sound now. */
  onAlarm(listener: () => void): () => void;
  onMaximized(listener: (maximized: boolean) => void): () => void;
  send<K extends keyof Command>(command: K, ...args: Command[K]): void;
  chooseVideo(): Promise<string | null>;
  /** The saved picture of an alert as a JPEG, or null when it is gone. */
  savedPicture(id: number): Promise<Uint8Array | null>;
}
