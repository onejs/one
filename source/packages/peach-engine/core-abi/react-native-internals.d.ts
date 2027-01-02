declare module 'react-native/Libraries/StyleSheet/splitLayoutProps' {
  export default function splitLayoutProps<T extends object>(
    props: T | null | undefined,
  ): { outer: Partial<T> | null; inner: Partial<T> | null }
}

declare module 'react-native/Libraries/Components/View/ReactNativeStyleAttributes' {
  const attributes: Record<string, unknown>
  export default attributes
}

declare module 'react-native/Libraries/Components/Touchable/Touchable' {
  const Touchable: Record<string, unknown>
  export default Touchable
}

declare module 'react-native/Libraries/Core/setUpGlobals' {}
declare module 'react-native/Libraries/Network/fetch' {}

declare module 'react-native/src/private/webapis/dom/abort-api/AbortController' {
  export const AbortController: typeof globalThis.AbortController
}

declare module 'react-native/src/private/webapis/dom/abort-api/AbortSignal' {
  export const AbortSignal_public: typeof globalThis.AbortSignal
}

declare module '@react-native/virtualized-lists/Lists/VirtualizedListCellRenderer' {
  import type { ElementType, PureComponent, ReactElement, ReactNode, Ref } from 'react'
  import type { LayoutChangeEvent, StyleProp, ViewStyle } from 'react-native'

  export type Props<ItemT> = {
    ref?: Ref<CellRenderer<ItemT>>
    CellRendererComponent?: ElementType | null
    ItemSeparatorComponent?: ElementType | ReactElement | null
    ListItemComponent?: ElementType | ReactElement | null
    cellKey: string
    horizontal?: boolean | null
    index: number
    inversionStyle?: StyleProp<ViewStyle>
    item: ItemT
    onCellLayout?: (event: LayoutChangeEvent, cellKey: string, index: number) => void
    onCellFocusCapture?: (cellKey: string) => void
    onUnmount: (cellKey: string) => void
    onUpdateSeparators: (cellKeys: Array<string | undefined>, props: object) => void
    prevCellKey?: string | null
    renderItem?:
      | ((info: { item: ItemT; index: number; separators: unknown }) => ReactNode)
      | null
  }

  export default class CellRenderer<ItemT = unknown> extends PureComponent<Props<ItemT>> {
    updateSeparatorProps(newProps: object): void
  }
}

declare module 'react-native/Libraries/Components/ScrollView/ScrollViewContext' {
  import type { Context } from 'react'
  type Direction = { horizontal: boolean }
  const scrollViewContext: Context<Direction | null>
  export default scrollViewContext
  export const HORIZONTAL: Direction
  export const VERTICAL: Direction
}
