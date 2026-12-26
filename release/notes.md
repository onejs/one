## What's changed

### Features

- Resolve and build SwiftPM dependencies for imported Swift packages (onejs/one#1645)
- Discover Android Kotlin modules and one.android.json deps from imports (onejs/one#1645)

### Fixes

- Use one JDK for Android builds and pass jar inputs by file
- Preserve pending SSR glob edits across new imports
- Keep focus and suppress spurious blur when a commit moves elements #1652 by @YevheniiKotyrlo
- Enforce Android input limits only on user edits in DOM fields
- Share desktop control placement and clip native widgets to scrollports
- A Mac window's first screen can use its window
- Keep one recursive macOS watcher per root in dev engines
- Keep dev watchers live when a file replaces a glob directory
- Adapt macOS watcher sweep interval to last sweep duration
- Stop Android flings and lay out list resets at the requested origin
- Canonicalize native dev root and sweep macOS watched files
- Enforce UTF-16 edit limits without truncating controlled GTK values
- Honor keyboard and spelling preferences in native desktop fields
- Apply clip-path, mask-image, border-image and background-clip on mounted views #1546
- Distinguish disabled desktop text controls from read-only fields
- Share native text field events and honor desktop edit constraints
- Apply Android app directory exclusions only at the root
- Share desktop services and report the running bundle URL
- Step React Native scrolls before frame draw #1650 by @YevheniiKotyrlo
- Share desktop route setup and await Windows URI launches
- Pin rebuilt One AXe archive with iOS 27 timed touch delivery (onejs/one#1567)
- Back desktop clipboard text with WinRT and GTK
- Address #1645 Android/SwiftPM review findings and iOS SVG atlas refresh
- Render Windows bitmaps and read desktop image dimensions from metadata
- Include Android source trees below module manifests
- Resolve Android core and host tools from the host NDK on Windows
- Keep npm scopes for Swift packages at the package root
- Honor Windows wheel speed and page scrolling preferences
- Route Windows and Linux Ctrl+wheel to pinch recognizers
- Report missing optional typegpu peer clearly for one/game (onejs/one#1592)
- Count a scroll stepped during the frame host turn (onejs/one#1649) by @YevheniiKotyrlo
- Scroll engine-owned views from desktop wheels and keys
- Restore native scroll replays and advance the frame clock before lift
- Respect watch false when rechecking directory listings
- Link the native desktop ABI harness with standalone painting
- Translate Windows hardware keys and share physical key codes with Linux
- Dispatch native KeyboardEvents consistently to focused elements and documents
- Recheck watched files after opening macOS FSEvents watchers
- Deliver gesture pointers through a shared Windows and Linux bridge
- Select the Android JDK before looking up the signing alias
- Follow the WinUI theme across the surface and native controls
- Notify native media query listeners on scale-only display changes
- Expose plain text outside scrollers to TalkBack on Android 14 and older #1647 by @YevheniiKotyrlo
- Submit Windows password fields and preserve IME state for key events
- Report Android native scroll phases and animate both scroll axes
- Correct Windows horizontal wheel direction and shift scrolling
- Keep deferred clicks while a server suspense boundary hydrates
- Forward Windows navigation keys, repeat state and pointer exits
- Share native list prefetch and skip native Markdown calls on Windows
- Share desktop image loading and honor list prefetch requests
- Finish transitions overtaken by newer state and recover reconciler after errors #1646 by @YevheniiKotyrlo
- Share desktop bundling and resolve native assets by platform and scale
- Keep display-none Android subtrees out of layout
- Honor Windows animation frame ordering and cancellation
- Deliver native resize observations on Windows and Linux

### Performance

- Share desktop lifecycle events and stop polling Windows from JS
- Index VirtualList keys before remapping row identities
- Limit extra Android list rows to the requested overscan and projected viewport
- Cull offscreen native views and drain queued frames after late refreshes #1621 by @YevheniiKotyrlo
- Prepare two Android list rows per frame to keep up with flings

### Contributors

- @YevheniiKotyrlo

**Full changelog**: https://github.com/onejs/one/compare/v3.25.1...v3.26.0
