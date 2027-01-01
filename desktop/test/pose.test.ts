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
  expect(bones[0]!.from).toEqual([0, 0]); // head to neck
  expect(bones[0]!.to.map(Math.round)).toEqual([130, 130]);
  expect(joints[12]!.at.map(Math.round)).toEqual([120, 120]);
  expect([...bones, ...joints].every(({ sure }) => sure)).toBe(true);
});

test('a guess is not drawn, and what is not certain is marked', () => {
  const joints = all();
  joints[11] = [0.5, 0.5, 0.05]; // the left ankle is hidden
  joints[5] = [0.5, 0.5, 0.25]; // the left wrist is hard to see
  const body = skeletonOf(person(joints), 100, 100);
  expect(body.bones).toHaveLength(12);
  expect(body.joints).toHaveLength(12);
  expect(body.bones.filter(({ sure }) => !sure)).toHaveLength(1);
  expect(body.joints.filter(({ sure }) => !sure)).toHaveLength(1);
  expect(skeletonOf(person(all(0.05)), 100, 100)).toEqual({ bones: [], joints: [] });
  const lonely = all(0.05);
  lonely[12] = [0.5, 0.5, 0.9]; // a foot without a leg
  expect(skeletonOf(person(lonely), 100, 100).joints).toEqual([]);
  expect(skeletonOf(person([]), 100, 100)).toEqual({ bones: [], joints: [] });
});
