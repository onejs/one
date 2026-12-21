import { openFile as openAndroidFile } from '@one/runtime/android/navigation'
import { Compose } from './compose.android'
import { VideoPlayer } from './VideoPlayer.android'

const openFile: (uri: string, mimeType?: string) => Promise<void> = openAndroidFile

export const androidControls = {
  ...Compose,
  VideoPlayer,
  openFile,
}
