/** A video that shows one JPEG picture again and again, as an AVI file. */
export function makeAvi(jpeg, { width, height, fps, frames }) {
  const u32 = (...values) => {
    const bytes = Buffer.alloc(values.length * 4);
    values.forEach((value, index) => bytes.writeUInt32LE(value, index * 4));
    return bytes;
  };
  const u16 = (...values) => {
    const bytes = Buffer.alloc(values.length * 2);
    values.forEach((value, index) => bytes.writeUInt16LE(value, index * 2));
    return bytes;
  };
  const chunk = (name, ...parts) => {
    const content = Buffer.concat(parts.map((part) => Buffer.from(part)));
    const padding = Buffer.alloc(content.length % 2);
    return Buffer.concat([Buffer.from(name), u32(content.length), content, padding]);
  };
  const list = (name, ...parts) => chunk('LIST', name, ...parts);

  const header = list(
    'hdrl',
    chunk('avih', u32(1e6 / fps, 0, 0, 0x10, frames, 0, 1, jpeg.length, width, height, 0, 0, 0, 0)),
    list(
      'strl',
      chunk('strh', 'vids', 'MJPG', u32(0, 0, 0, 1, fps, 0, frames, jpeg.length, 0, 0), u16(0, 0, width, height)),
      chunk('strf', u32(40, width, height), u16(1, 24), 'MJPG', u32(width * height * 3, 0, 0, 0, 0)),
    ),
  );
  const picture = chunk('00dc', jpeg);
  const movie = list('movi', ...Array(frames).fill(picture));
  const index = Array.from({ length: frames }, (_, number) =>
    Buffer.concat([Buffer.from('00dc'), u32(0x10, 4 + number * picture.length, jpeg.length)]),
  );
  return chunk('RIFF', 'AVI ', header, movie, chunk('idx1', ...index));
}
