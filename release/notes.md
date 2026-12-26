## What's changed

### Fixes

- Use Compose Image and the shared Android decoder for native images and tab icons
- Reconcile controlled WinUI toggles after native changes
- Align WebGPU uploads and subrange reads for half floats
- Accept whitespace around the Android image data URL base64 marker
- Release the meshes and materials owned by a GLB prefab
- Link ContactsUI and VisionKit services from their source imports
- Free asset records and their captured data on release
- Advance a shared world once per display frame
- Include launch metadata in Windows checkout bundles
- Report native layout direction to Android and macOS apps
- Copy JPEG images through the web clipboard as PNG
- Decode Android image data URLs as bytes without a stream copy
- Publish public and imported assets with checkout desktop bundles
- Normalize base64 clipboard image URLs once across native and web
- Cancel unused AppKit images and let URLSession decode data URLs
- Keep Android's text fields in the page's ::placeholder and ::selection colors #1655 by @YevheniiKotyrlo
- Ship public and imported assets in installed desktop builds
- Keep spaces and slashes inside CSS functions in font shorthand (onejs/one#1656) by @huytdps13400
- Replay early taps while an eager route loads
- Cancel desktop image transfers after the last consumer leaves
- Bind React Native feature flags in the Android host without Expo
- Start every asset loader a scene awaits
- Forget exported asset ids on eviction
- Keep Android route preparation on the app side of the hosted boundary
- Count live meshes before releasing their last hold
- Deliver pager scroll events in the frame that shows the move (onejs/one#1654) by @YevheniiKotyrlo
- Route Windows command shortcuts through the shared keyboard listener
- Prepare Android routes inside the mounted native window

### Performance

- Encode clipboard blobs without a per-byte JavaScript string
- Reverse-trace :has() invalidation routes from the changed node #1657 by @benschac
- Share pending Android image decodes across prefetch and display

### Contributors

- @benschac
- @YevheniiKotyrlo
- @huytdps13400

**Full changelog**: https://github.com/onejs/one/compare/v3.26.1...v3.26.2
