import type { EngineMessage, FrameDetails } from '../shared/types';

const HEADER = 5; // one byte for the kind and four for the length
const MAX_LENGTH = 64 * 1024 * 1024;

/** Turns the engine's output, which arrives in arbitrary pieces, into messages. */
export class Decoder {
  private pieces: Buffer[] = [];
  private size = 0;

  constructor(
    private readonly onMessage: (message: EngineMessage) => void,
    private readonly onFrame: (details: FrameDetails, jpeg: Buffer) => void,
  ) {}

  /** Throws when the data makes no sense; the engine must then be restarted. */
  push(piece: Buffer): void {
    this.pieces.push(piece);
    this.size += piece.length;
    while (this.size >= HEADER) {
      const length = this.peek(HEADER).readUInt32LE(1);
      if (length > MAX_LENGTH) throw new Error('The engine sent an impossible length');
      if (this.size < HEADER + length) return;
      const message = this.take(HEADER + length);
      this.decode(message.readUInt8(0), message.subarray(HEADER));
    }
  }

  private decode(kind: number, content: Buffer): void {
    if (kind === 0x4a) {
      this.onMessage(JSON.parse(content.toString('utf8')));
    } else if (kind === 0x46) {
      const end = 4 + content.readUInt32LE(0);
      this.onFrame(JSON.parse(content.toString('utf8', 4, end)), content.subarray(end));
    } else {
      throw new Error('The engine sent an unknown kind of message');
    }
  }

  /** Joins pieces only as far as needed, so a large picture is copied once. */
  private peek(count: number): Buffer {
    if (this.pieces[0]!.length < count) this.pieces = [Buffer.concat(this.pieces)];
    return this.pieces[0]!;
  }

  private take(count: number): Buffer {
    const all = this.peek(count);
    this.size -= count;
    if (all.length === count) this.pieces.shift();
    else this.pieces[0] = all.subarray(count);
    return all.subarray(0, count);
  }
}
