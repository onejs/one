## What's changed

### Features

- Bring Windows one/ui and desktop nativeModuleProxy to parity
- Add CSS cursor, right-click contextmenu, and skinRipple guard on Windows
- Load multi-weight, italic, and generic FontConfig system fonts on Linux
- Bring Windows UIA accessibility to parity and fix passive checkables
- Use DirectWrite system fonts and fallback on Windows
- Render desktop DOM checkboxes and radios with native controls

### Fixes

- Keep non-digit input on numeric/decimal/tel inputMode fields #1666
- Expose Windows UIA RangeValue as read-only and reject nonfinite targets
- Compute scroll-into-view and reveal in local scrollport coordinates with RTL bounds
- Resolve DirectWrite text runs via platformFonts on Windows
- Release pressed toast state when a toast closes or unmounts
- Unify focus nodeReveal with nodeScrollIntoView using CenterIfNeeded and scroll-padding #1665
- Bound browser history scroll position maps to 256 LRU entries
- Load GPU features for assets referenced during Renderer.create
- Apply Web Camera constraints cleanly and fall back to wx locks without hardlinks
- Accept trailing commas in Kotlin and Swift native export parameter lists #1664
- Avoid assigning nil to UISlider.trackConfiguration on iOS 26+ #1663
- Reset native editor state when desktop input types change
- Keep wide web Markdown tables scrollable without overlapping text
- Resolve local SwiftPM package paths relative to Package.swift directory
- End web camera recordings and release the microphone on shutdown
- Keep Android test tool discovery in the web release sources
- Publish complete install locks and recover empty owner files
- Preserve root key-listening focus flag across outer listeners and body adoption #1662
- Share CSS media preferences across native matchMedia and stylesheets
- Retire instance and emitter assets with their source material
- Find adb through the Android SDK in native tests
- Release camera and light probe materials with their view
- Preserve buffer read and write order before the first upload
- Share desktop SVG property rendering with Windows
- Validate native operation codes before dispatch
- Reconcile controlled DOM inputs on compositionend
- Measure retained-row anchorShift from the surviving old index
- Fill the first VirtualList window when its starting row arrives
- Validate native value fields before narrowing them
- Preserve retained far rows across local VirtualList data edits
- Update controlled text fields in place with atomic selection #1661
- Share native value dispatch and reject invalid update buffers
- Allow bitmap uploads into writable color textures
- Match pending texture slots and wait for compute outputs
- Share native scroll commands and reach the actual content end
- Include Skia headers when building the Linux SVG bridge
- Exempt text spans before far check and ignore culled hoisted nodes without platform views (onejs/one#1660) #1660 by @YevheniiKotyrlo
- Report intrinsic SVG dimensions on cold and warm Android loads
- Distinguish zero from unlimited input length on Windows
- Deliver UI.Image events when the browser finishes before hydration
- Decode public image URL paths before looking up bundled files
- Register the WebView2 bridge before navigating on Windows
- Use the renderer for intrinsic SVG sizes on desktop

### Performance

- Compact string-keyed VirtualList ids across data swaps
- Stage only the Windows x64 shader compiler inputs
- Stream verified Android tool downloads and share Gradle installs
- Normalize Android asset paths on Windows without rewriting the APK
- Read Android archives by range and skip unused prefab payloads
- Extract Android libraries only for packaged architectures
- Resolve Android button palette attributes by resource ID
- Share native gesture pointer batches across Android and Apple
- Share native commit buffers across Android and Apple
- Dispatch Windows and Linux commits directly in the native host
- Write Windows and Linux commit replies directly into typed arrays

### Contributors

- @YevheniiKotyrlo

**Full changelog**: https://github.com/onejs/one/compare/v3.26.3...v3.26.4
