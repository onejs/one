import { Stack, Tabs, useNavigation } from '.'

export function TabsLayout() {
  return (
    <Tabs>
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
    </Tabs>
  )
}

export function StackLayout() {
  return (
    <Stack
      screenOptions={{
        headerLargeTitleEnabled: true,
        contentStyle: { backgroundColor: 'white' },
      }}
    >
      {/* @ts-expect-error a name no navigator reads */}
      <Stack.Screen name="index" options={{ notAnOption: true }} />
    </Stack>
  )
}

// @ts-expect-error a name no navigator reads
export const stackDefaults = <Stack screenOptions={{ notAnOption: true }} />

export function useChatTitle(title: string) {
  const navigation = useNavigation()
  navigation.setOptions({ title, headerLargeTitleEnabled: false })
  // @ts-expect-error a name no navigator reads
  navigation.setOptions({ notAnOption: true })
  // @ts-expect-error headerLargeTitleEnabled is a boolean
  navigation.setOptions({ headerLargeTitleEnabled: 'yes' })
}
