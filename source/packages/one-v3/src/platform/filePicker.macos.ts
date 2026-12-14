import { NSApplication, NSApplication_ModalResponse, NSOpenPanel } from 'one/macos/AppKit'
import { Bundle, FileManager, NSURL, NSUUID, URLResourceKey } from 'one/macos/Foundation'
import { UTType } from 'one/macos/UniformTypeIdentifiers'
import { SDKHandle } from './sdk/wire'

let picking = false

export type PickedFile = {
  uri: string
  name: string
  type?: string
  mimeType?: string
  size?: number
}

export async function withMacPicker<T>(operation: () => Promise<T>): Promise<T> {
  if (picking) throw new Error('another macOS file picker is open')
  picking = true
  try {
    return await operation()
  } finally {
    picking = false
  }
}

export function pickFiles(
  contentTypes: UTType[],
  multiple: boolean,
): Promise<string[] | null> {
  return openPanel(async (panel) => {
    await panel.setCanChooseDirectories(false)
    await panel.setAllowsMultipleSelection(multiple)
    await panel.setAllowedContentTypes(contentTypes)
  })
}

export async function pickDirectory(): Promise<string | null> {
  const urls = await openPanel(async (panel) => {
    await panel.setCanChooseFiles(false)
    await panel.setCanChooseDirectories(true)
    await panel.setCanCreateDirectories(true)
  })
  return urls?.[0] ?? null
}

function openPanel(
  configure: (panel: NSOpenPanel) => Promise<void>,
): Promise<string[] | null> {
  return withMacPicker(async () => {
    const panel = await NSOpenPanel.init()
    await configure(panel)
    const window = await (await NSApplication.shared).keyWindow
    const okay = await NSApplication_ModalResponse.OK
    const response = window ? await panel.beginSheetModal(window) : await panel.begin()
    if (response !== okay) return null
    return await panel.urls
  })
}

export function cachePickedFiles(uris: string[]) {
  const files = FileManager.default
  const folder = createPickerCache()
  try {
    const cached: PickedFile[] = []
    for (const [index, uri] of uris.entries()) {
      const source = NSURL.initString(uri)
      if (!source?.lastPathComponent)
        throw new Error('the picker returned an invalid file URL')
      const scoped = source.startAccessingSecurityScopedResource()
      try {
        const directory = NSURL.initString(
          folder.appendingPathComponentIsDirectory(String(index), true)!,
        )!
        files.createDirectoryAtWithIntermediateDirectoriesAttributes(
          directory.absoluteString!,
          false,
        )
        const target = directory.appendingPathComponent(source.lastPathComponent)!
        files.copyItemAtTo(uri, target)
        const file = NSURL.initString(target)!
        const contentType = file.getResourceValue(URLResourceKey.contentTypeKey).$out
          .value
        const type =
          contentType instanceof SDKHandle ? new UTType(contentType.$handle) : null
        const size = file.getResourceValue(URLResourceKey.fileSizeKey).$out.value
        cached.push({
          uri: file.absoluteString!,
          name: file.lastPathComponent!,
          type: type?.identifier,
          mimeType: type?.preferredMIMEType ?? undefined,
          size: typeof size === 'number' ? size : undefined,
        })
      } finally {
        if (scoped) source.stopAccessingSecurityScopedResource()
      }
    }
    return { folder: folder.absoluteString!, files: cached }
  } catch (error) {
    files.removeItemAt(folder.absoluteString!)
    throw error
  }
}

export function createPickerCache() {
  const files = FileManager.default
  const root = NSURL.initString(files.urls('cachesDirectory', ['userDomainMask'])[0])!
  const appFolder = NSURL.initString(
    root.appendingPathComponentIsDirectory(Bundle.main.bundleIdentifier ?? 'One', true)!,
  )!
  const folder = NSURL.initString(
    appFolder.appendingPathComponentIsDirectory(NSUUID.init().uuidString, true)!,
  )!
  files.createDirectoryAtWithIntermediateDirectoriesAttributes(
    folder.absoluteString!,
    true,
  )
  return folder
}
