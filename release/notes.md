## What's changed

### Fixes

- Preserve anchored prepend/collapse rows in VirtualList and fixed-ancestor hosting in host_scroll
- Share desktop host calls and measure Windows views through the mount tree
- A native window is its own parent, so a Mac dialog opens
- Stage out-of-root Kotlin and Java sources inside Gradle's authored root #1644
- Recognize Windows keytool output when signing Android builds
- Route Android through the shared core call table
- Clamp VirtualList surviving anchor to full end window and reset disjoint switches to 0
- Reject Windows route output that differs only by case
- Match the scene wake callback contract on web
- Address review findings in VirtualList anchoring, fixed-in-scroller projection, and base class fields
- Keep position: fixed boxes inside their enclosing stacking context #1642
- Mark uninitialized override and definite class fields ambient #1643
- Resolve root font-size rem and rlh against initial metrics #1641 by @YevheniiKotyrlo

### Performance

- Batch Android events through the shared JavaScriptCore dispatcher
- Predict a full visible window and drop far offscreen rows on VirtualList filter changes

### Contributors

- @YevheniiKotyrlo

**Full changelog**: https://github.com/onejs/one/compare/v3.25.0...v3.25.1
