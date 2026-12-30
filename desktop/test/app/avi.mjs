/** A video of JPEG pictures as an AVI file; `pictureOf` returns the one for each number. */
export function makeAvi(pictureOf, { width, height, fps, frames }) {
  const pictures = Array.from({ length: frames }, (_, number) => pictureOf(number));
  const largest = Math.max(...new Set(pictures.map(({ length }) => length)));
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
    chunk('avih', u32(1e6 / fps, 0, 0, 0x10, frames, 0, 1, largest, width, height, 0, 0, 0, 0)),
    list(
      'strl',
      chunk('strh', 'vids', 'MJPG', u32(0, 0, 0, 1, fps, 0, frames, largest, 0, 0), u16(0, 0, width, height)),
      chunk('strf', u32(40, width, height), u16(1, 24), 'MJPG', u32(width * height * 3, 0, 0, 0, 0)),
    ),
  );
  // Each picture is needed as a chunk only once, however often it is shown.
  const chunks = new Map([...new Set(pictures)].map((jpeg) => [jpeg, chunk('00dc', jpeg)]));
  const movie = list('movi', ...pictures.map((jpeg) => chunks.get(jpeg)));
  let position = 4;
  const index = pictures.map((jpeg) => {
    const entry = Buffer.concat([Buffer.from('00dc'), u32(0x10, position, jpeg.length)]);
    position += chunks.get(jpeg).length;
    return entry;
  });
  return chunk('RIFF', 'AVI ', header, movie, chunk('idx1', ...index));
}
