import { zoneProblem } from '../shared/geometry';
import type { Point, Zone, ZoneType } from '../shared/types';

/** A zone that is being drawn or changed. Nothing is saved before Finish. */
export interface Draft {
  id: number; // 0 for a new zone
  name: string;
  type: ZoneType;
  alertFrom: number;
  alertTo: number;
  maxStaySeconds: number;
  points: Point[];
  /** Every finished step, oldest first, for Undo. */
  history: Point[][];
}

export const newDraft = (zones: Zone[]): Draft => ({
  id: 0,
  name: freeName(zones),
  type: 'monitor',
  alertFrom: 0,
  alertTo: 0,
  maxStaySeconds: 600,
  points: [],
  history: [[]],
});

export const draftOf = ({ id, name, type, alertFrom, alertTo, maxStaySeconds, points }: Zone): Draft => ({
  id,
  name,
  type,
  alertFrom,
  alertTo,
  maxStaySeconds,
  points,
  history: [points],
});

/** `done` ends a step; while a point is dragged there is none yet. */
export function withPoints(draft: Draft, points: Point[], done: boolean): Draft {
  return { ...draft, points, history: done ? [...draft.history, points] : draft.history };
}

export const canUndo = (draft: Draft) => draft.history.length > 1;

export function undo(draft: Draft): Draft {
  if (!canUndo(draft)) return draft;
  const history = draft.history.slice(0, -1);
  return { ...draft, history, points: history.at(-1)! };
}

export function nameProblem(name: string, zones: Zone[], id: number): string {
  const wanted = name.trim().toLowerCase();
  if (!wanted) return 'A zone needs a name';
  const taken = zones.some((zone) => zone.id !== id && zone.name.toLowerCase() === wanted);
  return taken ? 'This name is already used' : '';
}

export function freeName(zones: Zone[]): string {
  let number = 1;
  while (nameProblem(`Zone ${number}`, zones, 0)) number++;
  return `Zone ${number}`;
}

export const canFinish = (draft: Draft, zones: Zone[]) =>
  draft.points.length >= 3 &&
  !zoneProblem(draft.points) &&
  !nameProblem(draft.name, zones, draft.id);

/** The list of zones with the drawn one in it. */
export function finish(draft: Draft, zones: Zone[]): Zone[] {
  const { id, type, alertFrom, alertTo, maxStaySeconds, points } = draft;
  const name = draft.name.trim();
  const changed = { name, type, alertFrom, alertTo, maxStaySeconds, points };
  if (id === 0) return [...zones, { id, ...changed, enabled: true }];
  return zones.map((zone) => (zone.id === id ? { ...zone, ...changed } : zone));
}
