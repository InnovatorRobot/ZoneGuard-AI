import { expect, test } from 'vitest';
import { Decoder } from '../src/main/decoder';

const length = (value: number) => {
  const bytes = Buffer.alloc(4);
  bytes.writeUInt32LE(value);
  return bytes;
};
const message = (kind: string, content: Buffer) =>
  Buffer.concat([Buffer.from(kind), length(content.length), content]);

function collect() {
  const received: unknown[] = [];
  const decoder = new Decoder(
    (json) => received.push(json),
    (details, jpeg) => received.push([details, jpeg.toString('latin1')]),
  );
  return { received, decoder };
}

const details = Buffer.from('{"width":4}');
const stream = Buffer.concat([
  message('J', Buffer.from('{"type":"error","message":"é"}')),
  message('F', Buffer.concat([length(details.length), details, Buffer.from('JPEG')])),
  message('J', Buffer.from('{"type":"alive"}')),
]);
const expected = [{ type: 'error', message: 'é' }, [{ width: 4 }, 'JPEG'], { type: 'alive' }];

test.each([1, 2, 3, 7, 1000])('messages survive being cut into pieces of %i bytes', (size) => {
  const { received, decoder } = collect();
  for (let at = 0; at < stream.length; at += size) decoder.push(stream.subarray(at, at + size));
  expect(received).toEqual(expected);
});

test('nonsense is refused instead of waiting forever', () => {
  expect(() => collect().decoder.push(message('X', Buffer.from('?')))).toThrow('unknown kind');
  expect(() => collect().decoder.push(Buffer.from('Hello, world'))).toThrow('impossible length');
});
