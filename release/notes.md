## What's changed

### Fixes

- Build App Intents in packaged iOS apps, as the source build does (onejs/one#1458)
- Give Android range inputs a native slider, as iOS has, so a drag changes their value (onejs/one#1457)
- Keep one Surface per Android scroller texture, so a resize redraws at the new size (onejs/one#1456)
- Set Android notification alarms again when the app starts, as a force stop cancels them (onejs/one#1454)
- Forward native scene pointers on the scene's own signal, with no layout read (onejs/one#1447)
- Android 3D scenes, focus, keyboard, scroller accessibility and touch listeners; build error places and tab icon types #1447
- Log uncaught errors from timers, microtasks and promises on Android (onejs/one#1446)

### Performance

- Track app state from lifecycle notifications instead of asking uikit every turn

**Full changelog**: https://github.com/onejs/one/compare/v3.11.0...v3.11.1
