import type { Person } from './types';

/** Pairs of joints that are connected, by their place in `Person.joints`. */
const BONES = [
  [0, 13], // head
  [1, 2], // shoulders
  [1, 3],
  [3, 5], // left arm
  [2, 4],
  [4, 6], // right arm
  [1, 7],
  [2, 8],
  [7, 8], // body
  [7, 9],
  [9, 11], // left leg
  [8, 10],
  [10, 12], // right leg
] as const;
const NECK = 13;

/** Less certain joints are drawn paler: mostly hidden parts, or somebody in a rare position. */
const SURE = 0.3;
/** Below this it is a mere guess and not drawn. */
const MIN_CERTAINTY = 0.2;

interface Part {
  sure: boolean;
}

export interface Skeleton {
  bones: (Part & { from: [number, number]; to: [number, number] })[];
  joints: (Part & { at: [number, number] })[];
}

/** What to draw of a person on a picture of this size. */
export function skeletonOf({ joints }: Person, width: number, height: number): Skeleton {
  const places = joints.map(([x, y, certainty]) => ({
    at: [x * width, y * height] as [number, number],
    sure: certainty >= SURE,
    known: certainty >= MIN_CERTAINTY,
  }));
  return {
    bones: BONES.flatMap(([a, b]) => {
      const [from, to] = [places[a], places[b]];
      return from?.known && to?.known ? [{ from: from.at, to: to.at, sure: from.sure && to.sure }] : [];
    }),
    // A single point without a line would say nothing.
    joints: places.flatMap(({ at, sure, known }, index) =>
      known && index !== NECK && BONES.some(([a, b]) => (a === index && places[b]?.known) || (b === index && places[a]?.known))
        ? [{ at, sure }]
        : [],
    ),
  };
}
