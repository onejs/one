import type { ListProps } from '../../web/coreContract'

const header = 40
const changes = 6

export function listRecord(props: ListProps, trailingBytes = 0): Uint8Array {
  const { keys, motion, followThreshold } = props
  const end = header + keys.length * 8
  const len =
    motion?.reduce((sum, driver) => sum + 8 + (driver.source?.length ?? 0) * 8, end) ??
    end
  const bytes = new Uint8Array(len + trailingBytes)
  const view = new DataView(bytes.buffer)
  view.setUint32(0, keys.length, true)
  view.setUint32(
    4,
    props.followEnd ? (followThreshold ? (followThreshold.relative ? 3 : 2) : 1) : 0,
    true,
  )
  view.setFloat64(8, props.estimate, true)
  view.setFloat64(16, props.lead, true)
  view.setUint32(24, motion ? 1 : 0, true)
  view.setFloat64(32, followThreshold?.value ?? 0, true)
  if (keys instanceof Uint32Array) {
    const u32 = new Uint32Array(bytes.buffer, header, keys.length * 2)
    for (let i = 0; i < keys.length; i++) u32[i << 1] = keys[i]!
  } else {
    for (let i = 0; i < keys.length; i++) {
      const k = keys[i]!
      if (typeof k === 'number') view.setUint32(header + i * 8, k, true)
      else view.setBigUint64(header + i * 8, k, true)
    }
  }
  let offset = end
  for (const driver of motion ?? []) {
    view.setUint32(offset, driver.source?.length ?? 0, true)
    view.setUint32(offset + 4, Number(driver.observe ?? false), true)
    offset += 8
    for (const parameter of driver.source ?? []) {
      view.setFloat64(offset, parameter, true)
      offset += 8
    }
  }
  return bytes
}

export function listRecordEnd(view: DataView): number {
  let offset = header + view.getUint32(0, true) * 8
  const flags = view.getUint32(24, true)
  if (flags > 1) throw new RangeError('invalid list motion record')
  if (flags) {
    for (let i = 0; i < changes; i++) offset += 8 + view.getUint32(offset, true) * 8
  }
  return offset
}

export function readListRecord(bytes: Uint8Array): ListProps {
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength)
  const count = view.getUint32(0, true)
  const follow = view.getUint32(4, true)
  if (follow > 3 || bytes.length !== listRecordEnd(view))
    throw new RangeError('invalid list record')
  let motion: ListProps['motion']
  if (view.getUint32(24, true)) {
    let offset = header + count * 8
    motion = Array.from({ length: changes }, () => {
      const count = view.getUint32(offset, true)
      const observe = view.getUint32(offset + 4, true) === 1
      offset += 8
      const data = count
        ? Array.from({ length: count }, (_, i) => view.getFloat64(offset + i * 8, true))
        : undefined
      offset += count * 8
      return { source: data, observe }
    })
  }
  return {
    followEnd: follow > 0,
    followThreshold:
      follow > 1
        ? { value: view.getFloat64(32, true), relative: follow === 3 }
        : undefined,
    keys: Array.from({ length: count }, (_, index) =>
      view.getBigUint64(header + index * 8, true),
    ),
    estimate: view.getFloat64(8, true),
    lead: view.getFloat64(16, true),
    motion,
  }
}
