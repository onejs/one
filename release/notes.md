## What's changed

### Features

- One check reports ordinary content placed in an iOS SwiftUI container

### Fixes

- Listen for document keys only in the browser scene
- Release disposed worlds while sharing the GPU device
- Release dev SSR graphs between edits
- Release Android popup input when a toast disappears
- Do not block paint-mode hydration on iframes holding window.load
- Deliver each key once on the web
- Light ocean whitecaps by the sky and sun so foam darkens at night
- Omit the Android video player with its libraries
- Wait for in-view images still loading before paint-mode hydration
- Finish loading paused scenes after synchronous asset requests
- An iOS stack route below an opaque header reports no top safe-area inset
- Keep plain iOS font URLs off the React Native asset resolver
- Forward iOS Fonts.load registrations to the host text engine
- Check only the app's own source in an exported project
- Load server .wasm imports as compiled modules in one dev
- Hydrate the not-found page for an ungenerated SSG url
- Prepare hosted bundle photos before the Quick Look zoom
- Accept native state ID 1 in Swift style decoding

### Performance

- Pace native scene draws with capped simulation ticks
- Bulk copy packed glTF accessors and reuse vec4 attributes
- Decode static world property names once per Wasm instance
- Skip scene uploads when registering unused assets
- Fetch scene effects while post pipelines compile
- Request the shared GPU device while loading the world
- Visit asset dependencies without per-frame lists
- Prepare referenced materials before their first draw
- Prepare scene effects alongside lighting and materials
- Hydrate the server page in a transition so its render yields to the browser
- Start paint-mode hydration after the largest content paints
- Pack vertex attributes without a view per vertex
- Read glTF accessors through typed views without per-vertex garbage
- Short-circuit empty OneNativeAccessibility before four conditional modifiers
- Keep bundled iOS bindings for opaque native handle callbacks
- Cut OneNativeStyle init/body overhead and avoid UUID row identity

**Full changelog**: https://github.com/onejs/one/compare/v3.9.2...v3.10.0
