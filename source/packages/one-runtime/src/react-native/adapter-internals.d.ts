declare module 'react-native/Libraries/StyleSheet/splitLayoutProps' {
  export default function splitLayoutProps<T extends object>(
    props: T | null | undefined,
  ): { outer: Partial<T> | null; inner: Partial<T> | null }
}

declare module 'react-native/Libraries/Components/Touchable/Touchable' {
  const Touchable: Record<string, unknown>
  export default Touchable
}

declare module 'react-native/Libraries/Components/ScrollView/ScrollViewContext' {
  import type { Context } from 'react'
  type Direction = { horizontal: boolean }
  const scrollViewContext: Context<Direction | null>
  export default scrollViewContext
  export const HORIZONTAL: Direction
  export const VERTICAL: Direction
}

declare module 'react-native/Libraries/Components/TextInput/TextInputState' {
  const TextInputState: {
    currentlyFocusedInput(): unknown
    isTextInput(input: unknown): boolean
    blurTextInput(input: unknown): void
  }
  export default TextInputState
}

declare module 'react-native/Libraries/Pressability/usePressability' {
  const usePressability: (config: object | null) => object | null
  export default usePressability
}

declare module 'react-native/Libraries/Interaction/PanResponder' {
  import { PanResponder } from 'react-native'
  export default PanResponder
}
declare module 'react-native/Libraries/Components/Touchable/TouchableOpacity' {
  import { TouchableOpacity } from 'react-native'
  export default TouchableOpacity
}
declare module 'react-native/Libraries/Components/Touchable/TouchableHighlight' {
  import { TouchableHighlight } from 'react-native'
  export default TouchableHighlight
}
declare module 'react-native/Libraries/Components/Touchable/TouchableWithoutFeedback' {
  import { TouchableWithoutFeedback } from 'react-native'
  export default TouchableWithoutFeedback
}
declare module 'react-native/Libraries/Components/Touchable/TouchableNativeFeedback' {
  import { TouchableNativeFeedback } from 'react-native'
  export default TouchableNativeFeedback
}
declare module 'react-native/Libraries/Components/Pressable/Pressable' {
  import { Pressable } from 'react-native'
  export default Pressable
}
declare module 'react-native/Libraries/Lists/FlatList' {
  import { FlatList } from 'react-native'
  export default FlatList
}
declare module 'react-native/Libraries/StyleSheet/processColor' {
  import { processColor } from 'react-native'
  export default processColor
}
declare module 'react-native/Libraries/Components/AccessibilityInfo/AccessibilityInfo' {
  import { AccessibilityInfo } from 'react-native'
  export default AccessibilityInfo
}
declare module 'react-native/Libraries/Utilities/useColorScheme' {
  import { useColorScheme } from 'react-native'
  export default useColorScheme
}
