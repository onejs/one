## What's changed

### Fixes

- Tell removal policy listeners only when the policy changes
- Size and center a dialog as a browser does on Android, macOS and Linux (onejs/one#1586)
- Keep a branded string's type in loader data
- Hide Android text inside a display: none box (onejs/one#1587)
- Use Android fragments for stack navigation and predictive back
- Deliver every timed touch on iOS 27 simulators
- Report a stopped browser run as stopped
- Clear a list's highlighted row when the app stops naming one
- Return to an open screen when a system link names it
- Drop native callbacks that outlive the runtime a reload destroyed

### Performance

- Keep Gradle running between Android builds (onejs/one#1585)
- Subscribe useSafeAreaFrame via external store to skip tree walks on resize
- Lower Linux browser memory budget from 10 GiB to 5 GiB

**Full changelog**: https://github.com/onejs/one/compare/v3.19.1...v3.19.2
