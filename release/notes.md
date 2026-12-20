## What's changed

### Fixes

- Carry follow-ups to router, templates, media, radio and font fixes (onejs/one#1511 #1517 #1518 #1522 #1537)
- Bridge UIKit edge insets as their fields (onejs/one#1529)
- Name native selects and progress bars from their labels (onejs/one#1509)
- Name the expected signature when a material hook is refused
- Deliver iOS drag positions to React Native and animated listeners
- Deliver React Native layout measurements and in-place shared value updates

### Performance

- Reuse post pipelines across scene changes
- Reuse paired shaders for streamed materials
- Send Android only the mounted nodes whose records changed
- Republish the Android device only when its metrics change
- Skip Android view tree updates for native scroll offsets

**Full changelog**: https://github.com/onejs/one/compare/v3.14.0...v3.14.1
