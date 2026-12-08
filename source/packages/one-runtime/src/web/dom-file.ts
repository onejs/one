// <input type="file"> on native and in Stage: activating it asks the host's
// picker, and the chosen files are the runtime's own File objects
// (plans/one/one-v3/html-api-stage-2.md row 75)

// accept tokens are lowercase mime types, wildcards like audio/*, or
// extensions like .mp3; null is a dismissed picker
export type FilePicker = (
  accept: readonly string[],
  multiple: boolean,
) => Promise<readonly File[] | null>

let picker: FilePicker | undefined

export class FileList {
  readonly length: number;
  [index: number]: File

  constructor(files: readonly File[]) {
    this.length = files.length
    files.forEach((file, index) => {
      this[index] = file
    })
  }

  item(index: number): File | null {
    return this[index] ?? null
  }

  *[Symbol.iterator]() {
    for (let index = 0; index < this.length; index++) yield this[index]!
  }
}

export function installDOMFilePicker(pick: FilePicker) {
  picker = pick
}

export function installFileList() {
  if (!('FileList' in globalThis))
    Object.defineProperty(globalThis, 'FileList', {
      value: FileList,
      configurable: true,
      writable: true,
    })
}

export function acceptTokens(accept: unknown): string[] {
  if (typeof accept !== 'string') return []
  return [
    ...new Set(
      accept
        .split(',')
        .map((token) => token.trim().toLowerCase())
        .filter((token) => /^\.[^\s.]+$/.test(token) || /^[^\s/]+\/[^\s/]+$/.test(token)),
    ),
  ]
}

// undefined on a host without a picker, where activation does nothing
export function pickFiles(accept: readonly string[], multiple: boolean) {
  return picker?.(accept, multiple)
}

const chosen = new WeakMap<object, FileList>()

export function chosenFiles(input: object) {
  return chosen.get(input) ?? new FileList([])
}

export function setChosenFiles(input: object, files: FileList) {
  if (files.length) chosen.set(input, files)
  else chosen.delete(input)
}

// a native player opens files by path, so an object URL for a picked file
// resolves back to the file the picker copied
const fileUris = new WeakMap<Blob, string>()
const objectUrls = new Map<string, Blob>()
let urlsTracked = false

export function rememberFileUri(file: Blob, uri: string) {
  fileUris.set(file, uri)
}

export function objectURLBlob(url: string) {
  return objectUrls.get(url)
}

export function objectURLFile(url: string) {
  const blob = objectUrls.get(url)
  return blob && fileUris.get(blob)
}

export function trackObjectURLs() {
  if (urlsTracked) return
  urlsTracked = true
  const create = URL.createObjectURL.bind(URL)
  const revoke = URL.revokeObjectURL.bind(URL)
  URL.createObjectURL = (object: Blob | MediaSource) => {
    const url = create(object)
    if (object instanceof Blob) objectUrls.set(url, object)
    return url
  }
  URL.revokeObjectURL = (url: string) => {
    objectUrls.delete(url)
    revoke(url)
  }
}
