import { Directory } from '../file-system/classes.native'
import { rememberDirectory } from '../file-system/directoryAccess.macos'
import { pickDirectory } from '../filePicker.macos'

// NSOpenPanel for one folder; the app keeps read and write access to it, also
// after a restart
export async function getDirectory(): Promise<
  { canceled: false; directory: Directory } | { canceled: true; directory: null }
> {
  const uri = await pickDirectory()
  if (!uri) return { canceled: true, directory: null }
  rememberDirectory(uri)
  return { canceled: false, directory: new Directory(uri) }
}
