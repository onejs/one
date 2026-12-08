import svgpath from 'svgpath'
import { VectorOp } from './recordContract'

const SVG_COMMAND_CACHE_BYTES = 512 * 1024
const commandsByPath = new Map<string, { words: readonly number[]; bytes: number }>()
let commandCacheBytes = 0

export function cachedSvgPathCommands(data: string): readonly number[] {
  const cached = commandsByPath.get(data)
  if (cached) {
    commandsByPath.delete(data)
    commandsByPath.set(data, cached)
    return cached.words
  }
  const words: number[] = []
  const emit = (op: number, ...args: number[]) => {
    words.push(op, args.length, ...args)
  }
  svgpath(data)
    .abs()
    .unshort()
    .unarc()
    .iterate((segment, _index, x, y) => {
      switch (segment[0]) {
        case 'M':
          emit(VectorOp.move, segment[1], segment[2])
          break
        case 'L':
          emit(VectorOp.line, segment[1], segment[2])
          break
        case 'H':
          emit(VectorOp.line, segment[1], y)
          break
        case 'V':
          emit(VectorOp.line, x, segment[1])
          break
        case 'C':
          emit(VectorOp.cubic, ...segment.slice(1).map(Number))
          break
        case 'Q':
          emit(VectorOp.quad, ...segment.slice(1).map(Number))
          break
        case 'Z':
        case 'z':
          emit(VectorOp.close)
          break
        default:
          throw new Error('unexpanded vector path command')
      }
    })
  const bytes = 64 + data.length * 2 + words.length * 8
  if (bytes <= SVG_COMMAND_CACHE_BYTES) {
    for (const [key, entry] of commandsByPath) {
      if (commandCacheBytes + bytes <= SVG_COMMAND_CACHE_BYTES) break
      commandsByPath.delete(key)
      commandCacheBytes -= entry.bytes
    }
    commandsByPath.set(data, { words, bytes })
    commandCacheBytes += bytes
  }
  return words
}
