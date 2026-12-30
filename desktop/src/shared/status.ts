import type { AlertKind, AppState, Zone } from './types';

/** Whether somebody should look at once. */
export const isUrgent = (kind: AlertKind) => kind !== 'offline' && kind !== 'test';

/**
 * The one answer to "is somebody being watched?", used by the title bar, the
 * tray icon and the mini window, so they can never disagree.
 *
 * alarm: somebody should look. lost: monitoring was started, but does not work.
 * zonesOnly: falls are not recognised, but zones with a rule of their own work.
 */
export type Mode = 'alarm' | 'lost' | 'zonesOnly' | 'slow' | 'zonesOff' | 'monitoring' | 'connecting' | 'stopped';

const watchesZonesOnly = ({ canStart, modelProblems, zones }: AppState) =>
  canStart &&
  modelProblems.length > 0 &&
  zones.some(({ enabled, type }) => enabled && ['noEntry', 'timeLimit', 'absence'].includes(type));

export function notMonitoringReason(state: AppState): string {
  if (state.engine === 'failed') return 'The detection program cannot be started.';
  if (state.engine === 'restarting') return 'The detection stopped. Starting it again…';
  if (state.engine === 'ready' && state.modelProblems.length > 0 && !watchesZonesOnly(state))
    return state.canStart
      ? 'Falls are not recognised yet: the action model is missing or does not fit.'
      : 'The detection models are missing or do not fit.';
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

export function modeOf(state: AppState): Mode {
  if (state.alerts.some((alert) => alert.status === 'open')) return 'alarm';
  if (notMonitoringReason(state)) return 'lost';
  if (state.phase !== 'running') return state.phase;
  if (coverageOf(state.zones) === 'nothing') return 'zonesOff';
  if (state.slowFps > 0) return 'slow';
  return watchesZonesOnly(state) ? 'zonesOnly' : 'monitoring';
}

export function describeSource(source: string): string {
  if (/^\d+$/.test(source)) return `Camera ${source}`;
  if (source.includes('://')) return source;
  return source.split(/[\\/]/).pop() || source;
}
