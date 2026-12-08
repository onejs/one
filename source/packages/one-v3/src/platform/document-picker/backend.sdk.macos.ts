import { UTType } from 'one/macos/UniformTypeIdentifiers'
import { cachePickedFiles, pickFiles } from '../filePicker.macos'
import type { DocumentPickerNativeResult } from '../specs/OneDocumentPicker.nitro'
import type { ResolvedDocumentPickerOptions } from './options'

function contentType(mime: string) {
  switch (mime) {
    case 'image/*':
      return UTType.image
    case 'video/*':
      return UTType.movie
    case 'audio/*':
      return UTType.audio
    case 'text/*':
      return UTType.text
    default:
      return UTType.initMimeTypeConformingTo(mime)
  }
}

async function getDocument(
  options: ResolvedDocumentPickerOptions,
): Promise<DocumentPickerNativeResult> {
  try {
    const types = options.types
      .map(contentType)
      .filter((type): type is UTType => type !== null && !type.isDynamic)
    const uris = await pickFiles(
      types.length === options.types.length ? types : [],
      options.multiple,
    )
    if (!uris?.length) return { canceled: true }
    const { files } = cachePickedFiles(uris)
    const assets = files.map(({ uri, name, mimeType, size }) => ({
      uri,
      name,
      mimeType,
      size,
    }))
    return { canceled: false, assets }
  } catch (error) {
    throw Object.assign(
      new Error(
        `DocumentPicker.getDocument: ${error instanceof Error ? error.message : String(error)}`,
        { cause: error },
      ),
      {
        code: 'E_DOCUMENT_PICKER_FAILED',
      },
    )
  }
}

export function documentPickerNative(_verb: string) {
  return { getDocument }
}
