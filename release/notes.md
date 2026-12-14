## What's changed

### Features

- Capture a route as a PNG or simulator recording with one capture and one_capture

### Fixes

- Serve Android previews with the Android compiler
- Stretch MenuSlot to fill sized iOS.Menu and iOS.ContextMenu hosts
- Harden one capture path validation, simctl timeouts, and iOS target lookup
- Restore subprocesses in packaged macos apps

### Performance

- Warm the Metal pipeline before the first layer snapshot
- Retire iOS SVG branches and Markdown with their host nodes
- Index portal and placement ownership by native node handle
- Reuse contiguous storage for view ancestor checks

**Full changelog**: https://github.com/onejs/one/compare/v3.8.0...v3.9.0
