import { readFileSync } from 'node:fs'
import { SourceMapTrace } from '../../one-bundler/src/sourceMap'
import { jsonArray, jsonObject, jsonRecord, jsonString } from './json'

const [imageUUID, mapsFile, stackFile] = process.argv.slice(2)
if (!imageUUID || !mapsFile || !stackFile)
  throw new Error(
    'usage: symbolicate-aot.ts <image-uuid> <maps.json> <stack.log|report.ips>',
  )

function integer(value: unknown): value is number {
  return typeof value === 'number' && Number.isSafeInteger(value)
}

function isCompiledEntry(value: unknown): value is { offset: number; name: string } {
  return (
    jsonObject(value) &&
    integer(value.offset) &&
    value.offset >= 0 &&
    jsonString(value.name)
  )
}

function parseSymbols(value: unknown) {
  if (
    !jsonObject(value) ||
    !jsonString(value.imageUUID) ||
    !/^[a-f0-9]{8}(?:-[a-f0-9]{4}){3}-[a-f0-9]{12}$/i.test(value.imageUUID) ||
    !jsonRecord(value.maps, jsonString)
  )
    throw new Error('Invalid AoT symbolication map')
  const { imageUUID, maps, compiledFrames } = value
  if (compiledFrames === undefined) return { imageUUID, maps, compiledFrames }
  if (
    !jsonObject(compiledFrames) ||
    !integer(compiledFrames.end) ||
    compiledFrames.end < 0 ||
    !jsonArray(compiledFrames.entries, isCompiledEntry)
  )
    throw new Error('Invalid AoT compiled frames')
  return {
    imageUUID,
    maps,
    compiledFrames: { end: compiledFrames.end, entries: compiledFrames.entries },
  }
}

type Frame = { imageIndex?: number; imageOffset?: number }

function isFrame(value: unknown): value is Frame {
  return (
    jsonObject(value) &&
    (value.imageIndex === undefined || integer(value.imageIndex)) &&
    (value.imageOffset === undefined || integer(value.imageOffset))
  )
}

function isReportThread(value: unknown): value is { frames: Frame[] } {
  return jsonObject(value) && jsonArray(value.frames, isFrame)
}

function isReportImage(value: unknown): value is { uuid?: string } {
  return jsonObject(value) && (value.uuid === undefined || jsonString(value.uuid))
}

const symbols = parseSymbols(JSON.parse(readFileSync(mapsFile, 'utf8')))
if (symbols.imageUUID.toLowerCase() !== imageUUID.toLowerCase())
  throw new Error(`JavaScript source map UUID mismatch: ${symbols.imageUUID}`)

const maps = new Map<string, SourceMapTrace>()
function sourceMap(file: string) {
  let map = maps.get(file)
  if (!map && Object.hasOwn(symbols.maps, file)) {
    map = new SourceMapTrace(symbols.maps[file])
    maps.set(file, map)
  }
  return map
}

function symbolicateCrashReport(input: string) {
  if (!symbols.compiledFrames) throw new Error('the source map has no compiled frames')
  const { end, entries } = symbols.compiledFrames

  function compiledFrame(offset: number) {
    if (offset >= end) return
    const entry = entries.findLast((entry) => entry.offset <= offset)
    if (!entry) return
    let name = entry.name
    const match = /[^\s]*one-native-aot\/([a-f0-9]{64}\.[a-z.]+):([1-9]\d*)\b/.exec(name)
    const position = match && sourceMap(match[1])?.firstPosition(Number(match[2]) - 1)
    if (position) name = name.replace(match[0], `${position.source}:${position.line + 1}`)
    return { symbol: name, symbolLocation: offset - entry.offset }
  }

  if (!input.trimStart().startsWith('{')) {
    const images = /^Binary Images:\r?$/m.exec(input)
    const uuid = imageUUID.replaceAll('-', '').toLowerCase()
    const image =
      images &&
      Array.from(
        input
          .slice(images.index)
          .matchAll(
            /^[ \t]*(0x[\da-f]+)[ \t]+-[ \t]+(0x[\da-f]+)[ \t]+(.+?)[ \t]+\S+[ \t]+<([\da-f-]+)>/gim,
          ),
      ).find((entry) => entry[4].replaceAll('-', '').toLowerCase() === uuid)
    if (!image) throw new Error('the crash report has no matching app image')
    const [, startAddress, endAddress, imageName] = image
    const start = Number(startAddress)
    const limit = Number(endAddress)
    return input.replace(
      /^(\d+[ \t]+(.+?)[ \t]+(0x[\da-f]+)[ \t]+)[^\r\n]+/gim,
      (frame, prefix: string, name: string, address: string) => {
        const pc = Number(address)
        if (name !== imageName || pc < start || pc > limit) return frame
        const resolved = compiledFrame(pc - start)
        return resolved
          ? `${prefix}${resolved.symbol} + ${resolved.symbolLocation}`
          : frame
      },
    )
  }

  const headerEnd = input.indexOf('\n')
  const report: unknown = JSON.parse(input.slice(headerEnd + 1))
  if (
    !jsonObject(report) ||
    !jsonArray(report.usedImages, isReportImage) ||
    !jsonArray(report.threads, isReportThread)
  )
    throw new Error('Invalid Apple crash report')
  const image = report.usedImages.findIndex(
    ({ uuid }) => uuid?.toLowerCase() === imageUUID.toLowerCase(),
  )
  if (image < 0) throw new Error('the crash report has no matching app image')
  for (const { frames } of report.threads) {
    for (const frame of frames) {
      const { imageIndex, imageOffset } = frame
      if (imageIndex !== image || imageOffset === undefined) continue
      const resolved = compiledFrame(imageOffset)
      if (resolved) Object.assign(frame, resolved)
    }
  }
  return input.slice(0, headerEnd + 1) + JSON.stringify(report, null, 2) + '\n'
}

const input = readFileSync(stackFile, 'utf8')
if (stackFile.endsWith('.ips')) process.stdout.write(symbolicateCrashReport(input))
else
  process.stdout.write(
    input.replace(
      /[^\s()@]*one-native-aot\/([a-f0-9]{64}\.[a-z.]+):([1-9]\d{0,8}):([1-9]\d{0,8})\b/g,
      (frame, file: string, line: string, column: string) => {
        const map = sourceMap(file)
        if (!map) return frame
        const original = map.position(Number(line) - 1, Number(column) - 1)
        return original
          ? `${original.source}:${original.line + 1}:${original.column + 1}`
          : frame
      },
    ),
  )
