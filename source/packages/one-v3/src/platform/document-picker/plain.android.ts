import { callAndroidService } from '../androidService'
import { getDirectory } from './directory'
import { resolveDocumentPickerOptions } from './options'
import type { DocumentPickerOptions, DocumentPickerResult } from './types'

export const DocumentPicker = Object.freeze({
  getDocument(options?: DocumentPickerOptions): Promise<DocumentPickerResult> {
    return callAndroidService(
      'Media',
      'getDocument',
      resolveDocumentPickerOptions(options),
    )
  },
  getDirectory,
})
