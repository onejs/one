## What's changed

### Fixes

- Resolve public images consistently for sizing, rendering and prefetch
- Keep preloaded assets alive when a live entity takes over
- Show a box once its mask's picture has loaded #1658 by @YevheniiKotyrlo
- Budget retained keys and native images in host caches

### Performance

- Stream Android build inputs and APK install digests
- Share Mach-O parsing and read only the AOT headers and payloads
- Leave unused Material Symbols out of Android release resources
- Bound memory when verifying Apple AOT programs and templates
- Bound file hashing memory across native runtime builds and verification
- Link the Android Compose controls only for apps that import them

### Contributors

- @YevheniiKotyrlo

**Full changelog**: https://github.com/onejs/one/compare/v3.26.2...v3.26.3
