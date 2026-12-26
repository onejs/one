## What's changed

### Fixes

- Set the native target before reading project configuration
- Settle buffer reads on release and failed GPU copies
- Mount the desktop DOM before loading Linux routes
- Release shared GPU buffers after the last view closes
- Select installed native runtimes by target and project configuration
- Send React Native accessibility events after Android mounts
- Resolve default page and button colors in the active scheme
- Distinguish plain and React Native runtime archives during install
- Roll back failed desktop builds with shared output staging
- Keep boxes to the width of their content (onejs/one#1653) by @YevheniiKotyrlo
- Share the desktop canvas color through compiled CSS
- Install the native scheduler only when the host supplies its policy
- Stop submitting released compute assets
- Let abandoned and server-rendered worlds release assets
- Discard stale asset loads after eviction
- Keep shared world assets until the last view unmounts
- Preserve style values read from mutable palettes
- Validate the actual Android SDK tools before dev and build

### Performance

- Reuse Android mount child lists and track retained views by pass
- Tree-shake Windows and Linux release bundles as ES modules
- Read selection caret only when a moved node holds editable focus #1652 by @YevheniiKotyrlo
- Share host controls and drop unused native encoders from AOT apps
- Precompile static styles on all plain native hosts

### Contributors

- @YevheniiKotyrlo

**Full changelog**: https://github.com/onejs/one/compare/v3.26.0...v3.26.1
