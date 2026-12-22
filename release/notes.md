## What's changed

### Fixes

- Draw the Android splash at its width (onejs/one#1580)
- Switch a system checkbox once per tap (onejs/one#1577)
- Lower render resolution while frames run slow
- Place the caret where a text field is first tapped
- Show keyboard toolbar items above One's text fields on iOS
- Keep every page of a web test painting on macOS (onejs/one#1579)
- Serve docs from the one binary's MCP server
- Give iOS radio and button inputs their accessibility role (onejs/one#1573)
- Drop removed NSLAYOUT*_H header-guard macros from UIKit JS facade
- Leave the presenter alone when an iOS sheet is already being dismissed
- Rebuild Android apps kept under /tmp on a Mac
- Name missing Android tools, locked phones and failed emulators in one dev
- Restore WebView export in iOS one/ui barrel
- Set minWidth and minHeight 0 on CSS SafeArea and Blur flex wrappers

### Performance

- Strip DevMenuOverlay from production iOS bundles
- Emit unused SDK style enums in controlTypes.ts as pure union types
- Split Containers.native into per-container modules and break greedyContainer cycle
- Split generated Controls.native into per-control modules
- Spread static pages evenly across render processes
- Reuse repeated native container records within a commit

### Docs

- Say every Android build on a Mac uses the build VM
- Cover Android setup, emulators, phones and WSL 2 in one guide

**Full changelog**: https://github.com/onejs/one/compare/v3.19.0...v3.19.1
