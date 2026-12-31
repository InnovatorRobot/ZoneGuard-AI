import { expect, test } from 'vitest';
import { skeletonOf } from '../src/shared/pose';
import type { Person } from '../src/shared/types';

const person = (joints: Person['joints']): Person => ({ id: 1, x: 0, y: 0, w: 1, h: 1, alarm: false, joints });
/** Joint number n is at n/100 of the width and 2n/100 of the height. */
const all = (certainty = 0.9): Person['joints'] =>
  Array.from({ length: 14 }, (_, n) => [n / 100, (2 * n) / 100, certainty]);

test('a whole body has 13 lines and 13 points, in pixels', () => {
  const { bones, joints } = skeletonOf(person(all()), 1000, 500);
  expect(bones).toHaveLength(13);
  expect(joints).toHaveLength(13); // the neck only connects
  expect(bones[0]!.map(Math.round)).toEqual([0, 0, 130, 130]); // head to neck
  expect(joints[12]!.map(Math.round)).toEqual([120, 120]);
});

test('joints that are only a guess are not drawn, nor the lines to them', () => {
  const joints = all();
  joints[11] = [0.5, 0.5, 0.1]; // the left ankle is hidden
  const body = skeletonOf(person(joints), 100, 100);
  expect(body.bones).toHaveLength(12);
  expect(body.joints).toHaveLength(12);
  expect(skeletonOf(person(all(0.1)), 100, 100)).toEqual({ bones: [], joints: [] });
  expect(skeletonOf(person([]), 100, 100)).toEqual({ bones: [], joints: [] });
});
