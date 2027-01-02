## What's changed

### Fixes

- Define SVGElement and NodeList, and search a rendered <html> #1873
- Show a page pushed from a tab whose split is open
- Keep a sidebar over the page when an edge swipe slides it in
- Ship a pinned app's Android library without its debug data
- Line a standalone Label's title up with its symbol as SwiftUI does
- Recompile the callers of a changed `some` type in cached Swift builds
- Show a React Navigation screen's large title
- Validate mesh attributes before allocating GPU buffers
- Open React Native apps on React Navigation 7 in the native host
- Keep a list's grey ground in a full-height sheet
- Load React Native's style table only for text with font variations
- Use the app’s React Native installation for images and host imports
- Forward React Native scroll view accessibility to the native host
- Match the simulator's notification delegate so its controls compile
- Update Linux control hit targets when the field resizes
- End the light tracing loop when a ray's position is invalid
- Draw the whole shadow of a Linux popover or toast #1813
- Keep Linux fields and switches under what covers them #1834
- Let `World` from `one/game` be used as a type #1870 by @YevheniiKotyrlo
- Retain UTF-8 encoding for focus key events

### Performance

- Skip shadow casters beyond projected camera edges
- Build light probe surveys without the scene's light textures
- Compare scalar writes at float column precision
- Check only boxes near a move for being in sight #1872 by @YevheniiKotyrlo
- Keep Unicode shader boundaries compact in preview bundles
- Check shader boundaries only at generated names
- Build material pipeline requests once per lookup
- Build no lamp shadow programs for a scene without one
- Wake a deferred preview pose when its frame slot opens
- Trim vertex uploads at the last referenced row
- Skip directional shadows that cannot reach the camera
- Keep React Native's style table out of the simulator's startup
- Share programs between materials in an app run in the simulator
- Validate animated CSS transforms without computing a style

### Contributors

- @YevheniiKotyrlo

**Full changelog**: https://github.com/onejs/one/compare/v3.32.0...v3.32.1
