## What's changed

### Features

- Give useScreen() the screen's own key (onejs/one#1464)
- Type each navigator's screen options strictly, with CustomScreenOptions for app-read names (onejs/one#1469, onejs/one#1472, onejs/one#1476)

### Fixes

- Subscribe class components to their declared React context
- Leave Android native crashes to the system crash reporter, with Bun's report in the log (onejs/one#1483)
- Paint a scroll box's background, border and shadow on its first frame (onejs/one#1481)
- Share React Native environment setup with Expo in compatibility mode

**Full changelog**: https://github.com/onejs/one/compare/v3.12.0...v3.13.0
