import { expect, test } from 'vitest';
import { canFinish, canUndo, draftOf, finish, freeName, newDraft, undo, withPoints } from '../src/renderer/draft';
import type { Point, Zone } from '../src/shared/types';

const points: Point[] = [
  [0.1, 0.1],
  [0.9, 0.1],
  [0.5, 0.9],
];
const sofa: Zone = { id: 4, name: 'Sofa', type: 'noEntry', enabled: false, alertFrom: 60, alertTo: 90, maxStaySeconds: 60, maxAbsenceSeconds: 90, points };

test('dragging is one step for Undo', () => {
  let draft = draftOf(sofa);
  expect(canUndo(draft)).toBe(false);
  const moved: Point[] = [[0.2, 0.2], ...points.slice(1)];
  draft = withPoints(draft, [[0.15, 0.15], ...points.slice(1)], false);
  draft = withPoints(draft, moved, false);
  draft = withPoints(draft, moved, true);
  expect(undo(draft).points).toEqual(points);
  expect(canUndo(undo(draft))).toBe(false);
});

test('names are unique, whatever their case', () => {
  const zones = [sofa, { ...sofa, id: 5, name: 'zone 1' }];
  expect(freeName(zones)).toBe('Zone 2');
  const draft = { ...draftOf(sofa), name: 'ZONE 1' };
  expect(canFinish(draft, zones)).toBe(false);
  expect(canFinish({ ...draft, name: ' ' }, zones)).toBe(false);
  expect(canFinish({ ...draft, name: 'sofa' }, zones)).toBe(true);
});

test('finishing changes only what was edited', () => {
  const changed = finish({ ...draftOf(sofa), name: ' Couch ' }, [sofa]);
  expect(changed).toEqual([{ ...sofa, name: 'Couch' }]);
  const added = finish(withPoints(newDraft([sofa]), points, true), [sofa]);
  expect(added[1]).toEqual({ id: 0, name: 'Zone 1', type: 'monitor', enabled: true, alertFrom: 0, alertTo: 0, maxStaySeconds: 600, maxAbsenceSeconds: 14400, points });
});
