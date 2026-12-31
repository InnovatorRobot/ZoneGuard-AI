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

/** Less certain joints are guesses, mostly of hidden parts of the body. */
export const MIN_CERTAINTY = 0.3;

export interface Skeleton {
  /** From, to: x1, y1, x2, y2. */
  bones: [number, number, number, number][];
  joints: [number, number][];
}

/** What to draw of a person on a picture of this size. */
export function skeletonOf({ joints }: Person, width: number, height: number): Skeleton {
  const sure = joints.map(([, , certainty]) => certainty >= MIN_CERTAINTY);
  const at = (index: number): [number, number] => [joints[index]![0] * width, joints[index]![1] * height];
  return {
    bones: BONES.filter(([from, to]) => sure[from] && sure[to]).map(([from, to]) => [...at(from), ...at(to)]),
    joints: joints.flatMap((_, index) => (sure[index] && index !== NECK ? [at(index)] : [])),
  };
}
