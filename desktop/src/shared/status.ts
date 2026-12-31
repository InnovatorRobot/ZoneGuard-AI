import type { AlertKind, AppState, CameraState, CameraView, Zone } from './types';

/** Whether somebody should look at once. */
export const isUrgent = (kind: AlertKind) => kind !== 'offline' && kind !== 'test';

/**
 * The one answer to "is somebody being watched?", used by the title bar, the
 * tray icon and the mini window, so they can never disagree.
 *
 * alarm: somebody should look. lost: monitoring was started, but does not work.
 * partly: that is so for some cameras, while others work.
 */
export type Mode =
  | 'alarm'
  | 'lost'
  | 'partly'
  | 'slow'
  | 'zonesOff'
  | 'monitoring'
  | 'connecting'
  | 'stopped';

export const MAX_CAMERAS = 6;

/** The state as the screens for one camera need it. */
export const viewOf = (state: AppState, camera: CameraState): CameraView => ({ ...state, ...camera });

export function notMonitoringReason(state: CameraState): string {
  if (state.engine === 'failed') return 'The detection program cannot be started.';
  if (state.engine === 'restarting') return 'The detection stopped. Starting it again…';
  if (state.engine === 'ready' && state.modelProblems.length > 0)
    return 'The detection models are missing or do not fit.';
  if (state.phase !== 'running') return '';
  if (state.cameraLost) return 'Camera connection lost. Reconnecting…';
  if (state.stalled) return 'No pictures are arriving.';
  if (state.modelProblem) return `${state.modelProblem}.`;
  return '';
}

/** Which part of the picture is watched, by the same rules as the engine. */
export function coverageOf(zones: Zone[]): 'full' | 'zones' | 'nothing' {
  // Rest and ignored areas only change how a part of the full picture is treated.
  if (!zones.some((zone) => zone.type === 'monitor')) return 'full';
  return zones.some((zone) => zone.enabled && zone.type !== 'ignore') ? 'zones' : 'nothing';
}

/** What one camera does, whatever the alerts say. */
export function cameraMode(camera: CameraState): Exclude<Mode, 'alarm' | 'partly'> {
  if (notMonitoringReason(camera)) return 'lost';
  if (camera.phase !== 'running') return camera.phase;
  if (coverageOf(camera.zones) === 'nothing') return 'zonesOff';
  return camera.slowFps > 0 ? 'slow' : 'monitoring';
}

/** What all cameras do together, and the camera that explains it if it is not the good case. */
export function overview({ cameras }: AppState): { mode: Exclude<Mode, 'alarm'>; camera?: CameraState } {
  const [first] = cameras;
  if (cameras.length === 1) return { mode: cameraMode(first!), camera: first! };
  const modes = cameras.map((camera) => ({ mode: cameraMode(camera), camera }));
  const used = modes.filter(({ mode }) => mode !== 'stopped');
  // One that could not be started is missed as much as one that was lost.
  const bad = modes.find(({ mode, camera }) => mode === 'lost' || (mode === 'stopped' && camera.startError));
  const watching = used.filter(({ mode }) => mode !== 'lost' && mode !== 'connecting');
  if (bad && watching.length > 0) return { mode: 'partly', camera: bad.camera };
  if (bad?.mode === 'lost') return bad;
  if (used.length === 0) return { mode: 'stopped' };
  for (const mode of ['zonesOff', 'slow'] as const) {
    const found = used.find((item) => item.mode === mode);
    if (found) return found;
  }
  return watching.length > 0 ? { mode: 'monitoring' } : { mode: 'connecting' };
}

export function modeOf(state: AppState): Mode {
  return state.alerts.some((alert) => alert.status === 'open') ? 'alarm' : overview(state).mode;
}

export function describeSource(source: string): string {
  if (/^\d+$/.test(source)) return `Camera ${source}`;
  if (source.includes('://')) return source;
  return source.split(/[\\/]/).pop() || source;
}
