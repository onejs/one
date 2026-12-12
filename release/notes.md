## What's changed

- perf: simplify pixel rounding during layout
- perf: speed up native layer snapshots for effects and 3d cards
- perf: share the 2 ms row capture budget with offscreen table rows
- fix: retain both simulation poses between fixed steps
- perf: reuse sibling ranks when ordering stacked views
- fix: capture filtered CPU surfaces and omit replayed text
- fix: measure empty iOS text inputs as text leaves
- perf: shorten cold shader stalls on Mac simulators
- perf: dispatch AOT render pass commands directly to Dawn
- perf: composite canvas rim masks directly in WebAssembly
- fix: preserve adopted Fabric stacking across the compositor
- fix: keep cold tile prewarm pending for missing live pixels
- fix: link physics when the app imports one/game/physics
- perf: restore first-use Sketch latency in Safari
- perf: smooth uneven arrivals in live canvas tiles
- fix: leave a swift package's test targets out of the app
- fix: restore repository-wide layout read checks
- perf: share contour samples across both Sketch gradients
- perf: observe webview clipping and developer tool geometry
- perf: use observed bounds for pointer and scroll input
- perf: load label symbols while SwiftUI starts
- fix: commit a safe-area inset change at once instead of in a transition
- fix: refresh the cache directory age when reusing native modules
- fix: carry wheel interpolation forward between camera samples

**Full changelog**: https://github.com/onejs/one/compare/v3.3.0...v3.3.1
