import type { TextInputChangeEvent } from '../../../one-v3/src/platform/universal/TextInput/textInputTypes'
import type { InactiveMode } from '../../../one-v3/src/router/inactive'
import type { MenuEntry } from '../../../one-v3/src/router/uikitStackTypes'
import type { UIKitStack } from '@one/runtime/ios/uikit-stack'
import type {
  NativeStackHeaderItem,
  NativeStackHeaderItemMenuAction,
  NativeStackHeaderItemMenuSubmenu,
  NativeStackHeaderItemProps,
  NativeStackNavigationOptions,
} from '@react-navigation/native-stack'
import type { ComponentProps } from 'react'
import type { SearchBarProps } from 'react-native-screens'

// react-native-screens names what a covered screen does 'none', 'pause' or 'unmount'
const inactiveModes: Record<'none' | 'pause' | 'unmount', InactiveMode> = {
  none: 'keep',
  pause: 'pause',
  unmount: 'unmount',
}

type StackOptions = ComponentProps<typeof UIKitStack>['descriptors'][string]['options']
type StackHeaderItem = ReturnType<
  NonNullable<StackOptions['unstable_headerRightItems']>
>[number]

function menuEntry(
  entry: NativeStackHeaderItemMenuAction | NativeStackHeaderItemMenuSubmenu,
): MenuEntry {
  if (entry.type === 'submenu') return { ...entry, items: entry.items.map(menuEntry) }
  const { onPress, ...action } = entry
  return { ...action, onClick: onPress }
}

function headerItem(item: NativeStackHeaderItem): StackHeaderItem {
  if (item.type === 'spacing' || item.type === 'custom') return item
  const { accessibilityLabel, accessibilityHint, ...rest } = item
  const named = {
    ...rest,
    'aria-label': accessibilityLabel,
    'aria-description': accessibilityHint,
  }
  if (named.type === 'menu')
    return { ...named, menu: { ...named.menu, items: named.menu.items.map(menuEntry) } }
  const { onPress, ...button } = named
  return { ...button, onClick: onPress }
}

function headerItems(
  items: ((props: NativeStackHeaderItemProps) => NativeStackHeaderItem[]) | undefined,
) {
  return items && ((props: NativeStackHeaderItemProps) => items(props).map(headerItem))
}

function headerSearch(
  search?: NativeStackNavigationOptions['headerSearchBarOptions'] & SearchBarProps,
) {
  if (!search) return search
  // native-stack 7 passes the screens prop through, 8 renames it to onChange.
  const { onChangeText, onChange = onChangeText, ...rest } = search
  return {
    ...rest,
    onChange:
      onChange &&
      ((event: TextInputChangeEvent) =>
        // RNSSearchBar's events carry only the text, as React Native delivers them
        Reflect.apply(onChange, undefined, [
          { nativeEvent: { text: event.target.value } },
        ])),
  }
}

export function nativeStackOptions({
  inactiveBehavior,
  headerSearchBarOptions,
  // native-stack 7 still takes the earlier name.
  headerLargeTitle,
  headerLargeTitleEnabled = headerLargeTitle,
  ...options
}: NativeStackNavigationOptions & { headerLargeTitle?: boolean }): StackOptions {
  return {
    ...options,
    headerLargeTitleEnabled,
    headerSearchBarOptions: headerSearch(headerSearchBarOptions),
    unstable_headerLeftItems: headerItems(options.unstable_headerLeftItems),
    unstable_headerRightItems: headerItems(options.unstable_headerRightItems),
    inactive: inactiveModes[inactiveBehavior ?? 'pause'],
  }
}
