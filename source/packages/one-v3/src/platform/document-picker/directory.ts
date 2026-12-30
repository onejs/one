import { oneError } from '../errors'
import type { DocumentPickerDirectoryResult } from './types'

// folder picking is macOS only for now
export function getDirectory(): Promise<DocumentPickerDirectoryResult> {
  return Promise.reject(
    oneError(
      'E_DOCUMENT_PICKER_UNAVAILABLE',
      'DocumentPicker.getDirectory needs a macOS build',
    ),
  )
}
