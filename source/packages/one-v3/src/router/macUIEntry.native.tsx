import { onAppleAppDeactivation } from '@one/runtime/one/apple-app-services'
import { hasPendingViewTransitionUpdate } from '@one/runtime/web/dom-view-transition'
import {
  flushSyncWork,
  runWithDiscreteEventPriority,
} from '@one/runtime/web/react-client'
import { startTransition } from 'react'
import { createAppleApp, type AppleRootProps } from './appleEntry.native'
import { AppKitSplit } from './macSplitHost'
import { AppKitStackHost } from './macStackHost'
import { AppKitTabsHost } from './macTabsHost'
import { Root } from './routeContext'
import { SafeAreaRoot } from './safeAreaUI.desktop'
import { SplitHostContext } from './Split'
import { StackHostContext } from './Stack'
import { TabsHostContext } from './tabsHostContext'

function scheduleNavigation(update: () => void, immediate = false) {
  if (immediate || hasPendingViewTransitionUpdate()) {
    runWithDiscreteEventPriority(update, false)
    if (immediate) flushSyncWork()
  } else {
    startTransition(update)
  }
}

function DesktopRoot({
  NativeView: _nativeView,
  wrapper: Wrapper,
  ...props
}: AppleRootProps) {
  const app = (
    <StackHostContext value={AppKitStackHost}>
      <TabsHostContext value={AppKitTabsHost}>
        <SplitHostContext value={AppKitSplit}>
          <Root {...props} scheduleNavigation={scheduleNavigation} />
        </SplitHostContext>
      </TabsHostContext>
    </StackHostContext>
  )
  return <SafeAreaRoot>{Wrapper ? <Wrapper>{app}</Wrapper> : app}</SafeAreaRoot>
}

export function createApp(options: Parameters<typeof createAppleApp>[0]) {
  return createAppleApp(options, DesktopRoot, onAppleAppDeactivation)
}
