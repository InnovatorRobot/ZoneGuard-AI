import { expect, test } from 'vitest';
import { nearestLine, zoneProblem } from '../src/shared/geometry';
import type { Point } from '../src/shared/types';

const square: Point[] = [
  [0.1, 0.1],
  [0.9, 0.1],
  [0.9, 0.9],
  [0.1, 0.9],
];

test('usable zones', () => {
  expect(zoneProblem(square)).toBe('');
  expect(zoneProblem([...square].reverse())).toBe('');
  expect(zoneProblem(square.slice(0, 3))).toBe('');
  expect(zoneProblem(square.slice(0, 2))).toBe(''); // still being drawn
});

test('lines that cross or touch', () => {
  const [a, b, c, d] = square as [Point, Point, Point, Point];
  expect(zoneProblem([a, c, b, d])).toContain('cross');
  expect(zoneProblem([a, b, c, d, [0.5, 0.1]])).toContain('cross');
});

test('tiny zones', () => {
  expect(zoneProblem([[0.1, 0.1], [0.12, 0.1], [0.12, 0.12]])).toContain('small');
});

test('the nearest line, in pixels', () => {
  const line = nearestLine(square, [0.5, 0.12], 1000, 500);
  expect(line.index).toBe(0);
  expect(line.distance).toBeCloseTo(10);
  expect(nearestLine(square, [0.11, 0.5], 1000, 500).index).toBe(3);
});
