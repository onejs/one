## What's changed

### Features

- Pick a folder on macOS with DocumentPicker.getDirectory #1401

### Fixes

- Build React Native apps that do not install react-native-worklets
- Compile op-sqlite from a React Native app's own package #1382
- Sign Mac releases with the selected CI keychain
- Prefer Swift async imports over completion handlers

### Performance

- Reuse prepared expression kernels across values of the same shape
- Copy a constant blank Yoga layout on node creation and reset
- Avoid temporary container strings and unused menu toggle arrays
- Reuse SVG attribute token storage during style resolution
- Collect retiring views during the mount ancestor walk
- Recycle view children in one pass and clear stale UIKit color
- Defer OneNativeContainerView list host attach until bounds are non-empty

### Docs

- Say how native host changes get tested in the public repo #1402

**Full changelog**: https://github.com/onejs/one/compare/v3.7.0...v3.8.0
