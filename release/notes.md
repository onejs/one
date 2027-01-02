## What's changed

### Features

- Add useTabBarHeight
- Draw header menus on Linux and leave the web header to the app
- Add One.SecureStore and One.Browser on Linux

### Fixes

- Style a dialog or popover where the document has it
- Draw `<select>` on Windows
- Center an inset box by its auto margins, and size it to its content
- Deliver mouse presses and hover in Mac apps again
- Give an iPhone blob picture one answer, not a second empty one
- Load blob: pictures on the iPhone
- Keep a picture's shape when its box limits both sides
- Keep a tap made while a page hydrates
- Tell an autofocused iOS input when its editing ends
- Let a package read a missing import before its import line #1874
- Show a cleared `<select>` as empty on Linux #1843
- Fade a disabled `<select>` and its disabled rows on Android
- Keep the pointer's events inside a Linux or Mac popup
- Draw `<select>` on Linux, and fit it to its longest option everywhere #1843
- Build packages that import a name their module does not export #1874
- Place the text of a Linux field by its padding and its middle
- Start a window's glide on its first frame
- Restore opacity and colours when a motion prop is removed
- Open a large title expanded, retry aliased imports and build Linux apps on One's Bun

### Performance

- Retire obsolete selector keys even when match plans are shared
- Trim cached SVG styles after their last user goes away
- Skip layout lookups for cached light bindings

### Docs

- Say a tab bar covers a bottom toolbar on iPhone

**Full changelog**: https://github.com/onejs/one/compare/v3.32.1...v3.33.0
