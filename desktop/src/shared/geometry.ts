import type { Point } from './types';

/** The same limit as in the engine: 0.1 % of the picture. */
const MIN_AREA = 0.001;

const cross = (a: Point, b: Point, c: Point) =>
  (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);

function within(a: Point, b: Point, p: Point): boolean {
  return (
    Math.min(a[0], b[0]) <= p[0] &&
    p[0] <= Math.max(a[0], b[0]) &&
    Math.min(a[1], b[1]) <= p[1] &&
    p[1] <= Math.max(a[1], b[1])
  );
}

function linesMeet(a: Point, b: Point, c: Point, d: Point): boolean {
  const [abc, abd, cda, cdb] = [cross(a, b, c), cross(a, b, d), cross(c, d, a), cross(c, d, b)];
  if (abc * abd < 0 && cda * cdb < 0) return true;
  return (
    (abc === 0 && within(a, b, c)) ||
    (abd === 0 && within(a, b, d)) ||
    (cda === 0 && within(c, d, a)) ||
    (cdb === 0 && within(c, d, b))
  );
}

/**
 * Why the points cannot be used as a zone, or '' when they can. This is for
 * quick feedback while drawing; the engine checks every zone again.
 */
export function zoneProblem(points: Point[]): string {
  const count = points.length;
  if (count < 3) return '';
  const at = (index: number) => points[index % count]!;
  for (let i = 0; i < count; i++) {
    for (let j = i + 2; j < count; j++) {
      const neighbours = i === 0 && j === count - 1;
      if (!neighbours && linesMeet(at(i), at(i + 1), at(j), at(j + 1))) return 'Lines can’t cross';
    }
  }
  let area = 0;
  for (let i = 0; i < count; i++) area += at(i)[0] * at(i + 1)[1] - at(i + 1)[0] * at(i)[1];
  return Math.abs(area / 2) < MIN_AREA ? 'This zone is too small' : '';
}

/** The line (by its first point) closest to `point`, measured in pixels. */
export function nearestLine(
  points: Point[],
  point: Point,
  width: number,
  height: number,
): { index: number; distance: number } {
  let best = { index: 0, distance: Infinity };
  points.forEach((start, index) => {
    const end = points[(index + 1) % points.length]!;
    const [dx, dy] = [(end[0] - start[0]) * width, (end[1] - start[1]) * height];
    const [px, py] = [(point[0] - start[0]) * width, (point[1] - start[1]) * height];
    const length = dx * dx + dy * dy;
    const along = length === 0 ? 0 : Math.max(0, Math.min(1, (px * dx + py * dy) / length));
    const distance = Math.hypot(px - along * dx, py - along * dy);
    if (distance < best.distance) best = { index, distance };
  });
  return best;
}
