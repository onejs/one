import { Bundle, FileManager, NSURL } from 'one/macos/Foundation'

// security-scoped bookmarks for folders the user picked, so a sandboxed app keeps
// access to them after it restarts; one file per folder path
function bookmarkFolder() {
  const files = FileManager.default
  const root = NSURL.initString(
    files.urls('applicationSupportDirectory', ['userDomainMask'])[0],
  )!
  const folder = NSURL.initString(
    root.appendingPathComponentIsDirectory(
      `${Bundle.main.bundleIdentifier ?? 'One'}/directory-access`,
      true,
    )!,
  )!
  files.createDirectoryAtWithIntermediateDirectoriesAttributes(
    folder.absoluteString!,
    true,
  )
  return folder.path!
}

export function rememberDirectory(uri: string) {
  const url = NSURL.initString(uri)!
  const bookmark = url.bookmarkDataOptionsIncludingResourceValuesForKeysRelativeTo([
    'withSecurityScope',
  ])
  FileManager.default.createFile(
    `${bookmarkFolder()}/${encodeURIComponent(url.path!)}`,
    bookmark,
  )
}

let restored = false

export function restoreDirectoryAccess() {
  if (restored) return
  restored = true
  const files = FileManager.default
  const folder = bookmarkFolder()
  for (const name of files.contentsOfDirectoryAtPath(folder)) {
    const file = `${folder}/${name}`
    try {
      const { $ret: url, $out } =
        NSURL.initResolvingBookmarkDataOptionsRelativeToBookmarkDataIsStale(
          files.contents(file)!,
          ['withSecurityScope'],
        )
      url.startAccessingSecurityScopedResource()
      if ($out.isStale) rememberDirectory(url.absoluteString!)
    } catch {
      // the folder was moved or deleted, so its access is gone
      files.removeItemAtPath(file)
    }
  }
}
