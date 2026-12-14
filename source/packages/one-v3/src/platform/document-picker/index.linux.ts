import { getDirectory } from './directory'
import { resolveDocumentPickerOptions } from './options'
import type { DocumentPickerOptions, DocumentPickerResult } from './types'

export type * from './types'

declare global {
  function __peachCall(
    op: 'pickLinuxDocuments',
    types: readonly string[],
    multiple: boolean,
  ): Promise<DocumentPickerResult>
}

function getDocument(options?: DocumentPickerOptions): Promise<DocumentPickerResult> {
  const { types, multiple } = resolveDocumentPickerOptions(options)
  return __peachCall('pickLinuxDocuments', types, multiple)
}

export const DocumentPicker = Object.freeze({
  getDocument,
  getDirectory,
})
