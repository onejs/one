import {
  installDOMFilePicker,
  rememberFileUri,
  trackObjectURLs,
} from '@one/runtime/web/dom-file'
import type {
  DocumentPickerOptions,
  DocumentPickerResult,
} from '../platform/document-picker/types'

// an extension token becomes the mime type its name implies; any token
// without one widens the picker to every file, as a browser would rather
// than hide a file the app asked for
function mimeTypes(accept: readonly string[]) {
  const types = accept.map((token) =>
    token.startsWith('.') ? Bun.file(`file${token}`).type.split(';')[0]! : token,
  )
  return types.length && !types.includes('application/octet-stream') ? types : ['*/*']
}

// <input type="file"> on a native host: the platform document picker copies
// each chosen file into the app cache, and the app gets a File of its bytes
export function installNativeFilePicker(
  getDocument: (options: DocumentPickerOptions) => Promise<DocumentPickerResult>,
) {
  trackObjectURLs()
  installDOMFilePicker(async (accept, multiple) => {
    const result = await getDocument({ type: mimeTypes(accept), multiple })
    if (result.canceled) return null
    return Promise.all(
      result.assets.map(async (asset) => {
        const source = Bun.file(new URL(asset.uri))
        const file = new File([await source.arrayBuffer()], asset.name, {
          type: asset.mimeType ?? source.type,
          lastModified: source.lastModified,
        })
        rememberFileUri(file, asset.uri)
        return file
      }),
    )
  })
}
