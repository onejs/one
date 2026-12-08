import { NativeViews } from '@one/runtime/react-native/native-views'
import { createLinuxApp } from './linuxEntry'
import { SafeAreaProvider } from './safeAreaNative.linux.native'
import type { ReactNode } from 'react'

function Root({ children }: { children: ReactNode }) {
  return (
    <NativeViews>
      <SafeAreaProvider>{children}</SafeAreaProvider>
    </NativeViews>
  )
}

export function createApp(options: Parameters<typeof createLinuxApp>[0]) {
  return createLinuxApp(options, Root)
}
