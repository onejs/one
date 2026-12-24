## What's changed

### Features

- Add opt-in VirtualList itemType row recycling

### Fixes

- Commit a transition whose store changed while it rendered
- Keep shader animations smooth on busy pages #1596 by @YevheniiKotyrlo
- Keep animations at display rate while React renders #1597 by @YevheniiKotyrlo
- Stop drawing frames behind another app and request 120 Hz while moving #1600 #1601 by @YevheniiKotyrlo
- Expose test ids on boxes inside a drawn scroller #1599 by @YevheniiKotyrlo
- Keep a border's clip in place as its box scrolls #1598 by @YevheniiKotyrlo
- Hit-test hoisted pseudo-elements and positioned children in subtree walk #1503
- Write draggable, contentEditable and spellCheck as true or false, like React
- Keep a dialog in an unfocused frame from taking focus
- Carry the row pool inside One so the compile catalog can build
- Remove native downloads unused for 30 days after an upgrade
- Handle action tabs when SwiftUI uses view controllers on newer iOS

### Performance

- Pack buttons and click-handled boxes, streamline SVG encoding
- Trim per-node mount and commit overhead in LLInt
- Speed up reconciler sameProps, child description, context bailout, and stateless hooks
- Skip commitUpdate work when DOM props are unchanged
- Pack plain HTML elements into createCssNode and cut mount/unmount JS overhead
- Fire haptics without a blocking prepare
- Skip pointer enter and leave events no listener hears

### Contributors

- @YevheniiKotyrlo

**Full changelog**: https://github.com/onejs/one/compare/v3.20.4...v3.21.0
