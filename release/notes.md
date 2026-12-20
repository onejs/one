## What's changed

### Features

- Report uncaught errors as error and unhandledrejection events on iOS and Android (onejs/one#1554)
- Download One's AXe for iOS test input (onejs/one#1550)
- Give Android app Kotlin modules One's host activity (onejs/one#1553)
- Consume Android one-time purchases with finishTransaction(id, { consume: true }) (onejs/one#1551)
- Build an app's Android APK from a source checkout with androidRelease.ts

### Fixes

- Dismiss an iOS sheet that presents a modal through its presenter (onejs/one#1562)
- Keep background workers in the headless iOS build
- Name the packager's native symbols input apart from aapt2's generated sources
- Write R8 mappings and native symbols for Android release builds (onejs/one#1555)
- Refresh native capabilities for promise rejection events
- Deliver an Android deep link that reopens a running app (onejs/one#1559)
- Write source maps for published OTA updates (onejs/one#1556)
- Run background workers and load embedded documents in headless iOS
- Read one branch of a Swift #if block in native sources (onejs/one#1558)
- Load test files whose imports reach CSS (onejs/one#1557)
- Send a derived value's change to a slot bound after it went unread
- Keep an Android app's own copy of a library the runtime leaves out (onejs/one#1552)
- Keep native app state when a compile error is fixed
- Stage only current android libraries and check the ndk early
- Show Gradle's output when an Android native build fails (onejs/one#1544)
- Restore parentController in OneNativeUIKitHostView for OneSDKRuntime
- Release forwarded scroll views when iOS hosts move
- Keep iOS host control sources in both builds
- Read Windows line endings in type checker and doc output (onejs/one#1440)

### Performance

- Reuse TextKit layout when measuring draft edits
- Reuse the initial exact list row measurements
- Avoid keyboard queue waits restoring textarea selection on focus
- Resolve Android service libraries when producing the runtime
- Reuse unchanged installed android kotlin builds
- Prepare iOS table pushes in their destination stack
- Batch native stylesheet updates during module loading
- Remove all of an emptied element's children in one host call
- Move only the rows that left their order in a keyed list

**Full changelog**: https://github.com/onejs/one/compare/v3.15.1...v3.16.0
