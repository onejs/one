import { Children, isValidElement, useMemo } from 'react'
import { markGreedyContainer } from './containerChildren.native'
import { useControlled } from './controlled'
import { sdkValueText } from './generated/swiftStyleNative.native'
import NativePager from './specs/OneNativeSwiftPagerNativeComponent.native'
import NativeTab from './specs/OneNativeTabNativeComponent.native'
import { viewportStyle } from './viewportStyle.native'
import type { PageProps, PagerProps } from './groupTypes'

const PAGE_STYLE = {
  position: 'absolute',
  left: 0,
  top: 0,
  width: '100%',
  height: '100%',
} as const

export function Page(_props: PageProps): never {
  throw new Error('iOS.Page must be a direct child of iOS.Pager')
}

// a pager is a tab bar without the bar: keyed React Native pages under a controlled
// selection, swiped rather than tapped. pages reuse the Tab component, so the native
// side mounts them through the same slot machinery.
export function Pager({
  children,
  selection,
  onSelectionChange,
  indexDisplayMode = 'automatic',
  revision = 0,
  style,
  ...props
}: PagerProps) {
  const nativeIndexDisplayMode = sdkValueText(
    indexDisplayMode,
    'PageTabViewStyleIndexDisplayMode',
    'iOS.Pager.indexDisplayMode',
  )
  const controlled = useControlled<{
    selection: string
    eventCount: number
    revision: number
  }>((event) => onSelectionChange(event.selection), revision)
  const pages = useMemo(() => {
    const ids = new Set<string>()
    return Children.toArray(children).map((child) => {
      if (!isValidElement<PageProps>(child) || child.type !== Page) {
        throw new Error('iOS.Pager accepts iOS.Page elements as direct children')
      }
      const { id, testID, children: page } = child.props
      if (!id || ids.has(id)) {
        throw new Error(`iOS.Pager requires unique, nonempty page ids: "${id}"`)
      }
      ids.add(id)
      return { id, testID, children: page }
    })
  }, [children])
  const selected = pages.find((page) => page.id === selection)
  if (!selected) {
    throw new Error(`iOS.Pager selection "${selection}" must identify a mounted iOS.Page`)
  }

  return (
    <NativePager
      {...props}
      style={viewportStyle(style)}
      selection={selection}
      indexDisplayMode={nativeIndexDisplayMode}
      acknowledgedEvent={controlled.acknowledgedEvent}
      revision={revision}
      onNativePagerSelectionChange={({ nativeEvent }) =>
        controlled.onNativeChange(nativeEvent)
      }
    >
      {pages.map((page) => {
        const visible = page.id === selection
        return (
          <NativeTab
            key={page.id}
            tabId={page.id}
            title=""
            systemImage=""
            badge=""
            tabRole=""
            kind="page"
            slotHeight={0}
            tabModifiers="{}"
            testID={page.testID}
            style={PAGE_STYLE}
            collapsable={false}
            pointerEvents={visible ? 'auto' : 'none'}
            accessibilityElementsHidden={!visible}
            importantForAccessibility={visible ? 'auto' : 'no-hide-descendants'}
          >
            {page.children}
          </NativeTab>
        )
      })}
    </NativePager>
  )
}
markGreedyContainer(Pager, 'iOS.Pager')
