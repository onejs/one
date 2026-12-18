## What's changed

### Features

- Tabs tabBar draws a layout's own bar in place of the platform tab bar
- TabBarHiddenTransition opts a returning tab bar into sliding with its screen

### Fixes

- Give Android React modules an AppCompat activity and install JSI before the frame scheduler
- Resolve development new URL(asset, import.meta.url) against the page
- Expose gesture-handler v3 hooks and manual activation on the native host
- Resolve explicit JavaScript imports in native TypeScript sources
- Refresh reserved regions when ancestors move
- Reconnect the dev client after its connection drops (onejs/one#1480)
- Call a header search bar's onChange on Android (onejs/one#1469)
- Drop expired one-time Android notifications after a reboot and restart repeats from now (onejs/one#1475)
- Keep menu actions active while their parent is attached
- Draw an update from a page's own key, press or click listener before the next event (onejs/one#1461)
- Take a dialog on a paused hidden screen out of the top layer (onejs/one#1478)
- Mount web list rows before scroll jumps paint
- Accept compactTabNames on iOS tabs (onejs/one#1476)
- Answer native passkeys with authenticatorAttachment, as the web does (onejs/one#1474)
- Write iOS JavaScript console lines to the unified log (onejs/one#1466)
- Render a Tabs tabBar as its own component so its hooks stay its own
- Declare element.getAnimations() for native targets (onejs/one#1462)
- Accept Standard Schema libraries under exactOptionalPropertyTypes (onejs/one#1471)
- Ship OneSwiftPackages and NitroModules interfaces in iOS runtimes again (onejs/one#1477)

### Docs

- Say what a failed One.Storage write leaves behind (onejs/one#1430)

**Full changelog**: https://github.com/onejs/one/compare/v3.11.1...v3.12.0
