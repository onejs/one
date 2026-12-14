import type { DocumentPickerDirectoryResult } from './types'

// folder picking is macOS only for now
export function getDirectory(): Promise<DocumentPickerDirectoryResult> {
  return Promise.reject(
    Object.assign(new Error('DocumentPicker.getDirectory needs a macOS build'), {
      code: 'E_DOCUMENT_PICKER_UNAVAILABLE',
    }),
  )
}
