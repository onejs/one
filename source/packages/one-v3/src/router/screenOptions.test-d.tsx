import { Split, Stack, Tabs, useNavigation, useScreen } from '.'
import { Drawer } from './Drawer'
import { Navigator } from './Navigator'

declare module './Stack' {
  interface CustomScreenOptions {
    drawerIcon?: string
  }
}

export function TabsLayout() {
  return (
    <Tabs
      screenOptions={{
        headerShown: true,
        contentStyle: { backgroundColor: 'white' },
        header: ({ options }) => options.tabBarLabel,
      }}
    >
      <Tabs.Screen
        name="index"
        options={{
          title: 'Home',
          href: null,
          tabBarIcon: ({ focused }) => (focused ? null : null),
        }}
      />
      {/* @ts-expect-error a name no navigator reads */}
      <Tabs.Screen name="settings" options={{ title: 'Settings', notAnOption: true }} />
      {/* @ts-expect-error a stack option the tab's own stack does not take */}
      <Tabs.Screen name="compose" options={{ presentation: 'modal' }} />
    </Tabs>
  )
}

export function StackLayout() {
  return (
    <Stack
      screenOptions={{
        headerLargeTitleEnabled: true,
        contentStyle: { backgroundColor: 'white' },
        header: ({ options }) => options.title,
      }}
    >
      {/* @ts-expect-error a name no navigator reads */}
      <Stack.Screen name="index" options={{ notAnOption: true }} />
      {/* @ts-expect-error a tab option, which the iOS native stack throws for */}
      <Stack.Screen
        name="feed"
        options={{ tabBarIcon: { type: 'sfSymbol', name: 'house' } }}
      />
      {/* @ts-expect-error an app's own option, which the iOS native stack throws for */}
      <Stack.Screen name="inbox" options={{ drawerIcon: 'tray' }} />
      <Stack.Screen
        name="details"
        options={{
          animation: 'slide_from_left',
          headerBlurEffect: 'systemChromeMaterial',
          sheetBackgroundEffect: { 0: 'systemThinMaterial', 1: { type: 'glass' } },
        }}
      />
      {/* @ts-expect-error an animation the iOS native stack throws for */}
      <Stack.Screen name="photo" options={{ animation: 'slide_from_top' }} />
      {/* @ts-expect-error a blur UIKit has no style for */}
      <Stack.Screen name="search" options={{ headerBlurEffect: 'frosted' }} />
      {/* @ts-expect-error a blur UIKit has no style for */}
      <Stack.Screen
        name="filters"
        options={{ sheetBackgroundEffect: { 0: 'frosted' } }}
      />
    </Stack>
  )
}

// @ts-expect-error a name no navigator reads
export const stackDefaults = <Stack screenOptions={{ notAnOption: true }} />

// @ts-expect-error a tab option, which the iOS native stack throws for
export const stackSceneStyle = <Stack screenOptions={{ sceneStyle: { flex: 1 } }} />

export function SplitLayout() {
  return (
    <Split screenOptions={{ headerShown: false }}>
      <Split.Screen name="index" options={{ title: 'Inbox' }} />
      {/* @ts-expect-error a tab option, which the iOS native stack throws for */}
      <Split.Screen name="[id]" options={{ tabBarLabel: 'Message' }} />
    </Split>
  )
}

export function DrawerLayout() {
  return (
    <Drawer screenOptions={{ drawerIcon: 'circle' }}>
      <Drawer.Screen name="index" options={{ title: 'Inbox', drawerIcon: 'tray' }} />
      {/* @ts-expect-error a name neither One nor the app declares */}
      <Drawer.Screen name="settings" options={{ notAnOption: true }} />
    </Drawer>
  )
}

export function NavigatorLayout() {
  return (
    <Navigator>
      <Navigator.Screen name="index" options={{ drawerIcon: 'tray' }} />
      {/* @ts-expect-error a name neither One nor the app declares */}
      <Navigator.Screen name="settings" options={{ notAnOption: true }} />
    </Navigator>
  )
}

export function useDrawerIcons(): (string | undefined)[] {
  return useScreen().screens.map((screen) => screen.options.drawerIcon)
}

export function useChatTitle(title: string) {
  const navigation = useNavigation()
  navigation.setOptions({ title, headerLargeTitleEnabled: false })
  navigation.setOptions({ tabBarBadge: 3 })
  // @ts-expect-error a name no navigator reads
  navigation.setOptions({ notAnOption: true })
  // @ts-expect-error headerLargeTitleEnabled is a boolean
  navigation.setOptions({ headerLargeTitleEnabled: 'yes' })
}
