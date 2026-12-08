import { listRecord, listRecordEnd, readListRecord } from '../web/list-record'
import type { ListProps, PeachNode } from '../../web/coreContract'

export type PackedListProps = ListProps & {
  window?: { pinned: readonly number[]; prefetchLookahead: number; reserve: boolean }
}

export type PeachListPlan = {
  urgent?: readonly number[]
  rows?: readonly number[]
  prefetch?: readonly number[]
}

declare module '../../web/coreContract' {
  interface PeachCore {
    listPlan?(node: PeachNode, sequence: number): PeachListPlan | null
  }
}

export function packedListRecord(props: PackedListProps): Uint8Array {
  const window = props.window
  if (!window) return listRecord(props)
  const tailBytes = 8 + window.pinned.length * 4
  const bytes = listRecord(props, tailBytes)
  const start = bytes.byteLength - tailBytes
  const view = new DataView(bytes.buffer)
  view.setUint32(28, window.reserve ? 3 : 1, true)
  view.setUint32(start, window.prefetchLookahead, true)
  view.setUint32(start + 4, window.pinned.length, true)
  for (let i = 0; i < window.pinned.length; ++i)
    view.setUint32(start + 8 + i * 4, window.pinned[i]!, true)
  return bytes
}

export function readPackedListRecord(bytes: Uint8Array): PackedListProps {
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength)
  const windowFlags = view.getUint32(28, true)
  if (!windowFlags) return readListRecord(bytes)
  const count = view.getUint32(0, true)
  const recordEnd = listRecordEnd(view)
  const start = Math.ceil(recordEnd / 4) * 4
  const pinCount = view.getUint32(start + 4, true)
  if (
    (windowFlags !== 1 && windowFlags !== 3) ||
    pinCount > count ||
    bytes.length !== start + 8 + pinCount * 4
  )
    throw new Error('invalid list window record')
  return {
    ...readListRecord(bytes.subarray(0, recordEnd)),
    window: {
      pinned: Array.from({ length: pinCount }, (_, i) =>
        view.getUint32(start + 8 + i * 4, true),
      ),
      prefetchLookahead: view.getUint32(start, true),
      reserve: windowFlags === 3,
    },
  }
}
