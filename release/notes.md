## What's changed

### Features

- Make `event.preventOneHandler()` public on every `one/ui` part #1829
- Let a see-through material read the scene behind it

### Fixes

- Show the page beneath a `transparentModal` on Android #1844
- Hide a Linux scroll bar whose box is hidden or covered #1851
- Make `one check` read `style()` conditions and early returns #1852 #1853
- Share only the folders an Android build on a Mac needs with its Linux VM #1849 by @YevheniiKotyrlo
- Use the font of `tabBarLabelStyle` on Android #1821
- Run an Android sheet's content to the bottom of the screen #1814
- Animate `transform`, `opacity` and `color` on the parts of a native SVG #1831
- Move the text along with an animated or transitioned `color` on native #1832
- Follow percentage corners with an `outline` on Linux #1845
- Run pages with toasts in headless tests
- Let a native portal render into any element, and give an open dialog its `open` attribute #1848
- Show Android tab images from a web address, and in their own colors with `tinted: false` #1842
- Draw `<img>` tab icons on Android instead of closing the app #1840
- Keep the functions of an Android `extend()` for as long as its object lives #1841
- Keep a build's output out of `one check` whatever its folder is called #1835
- Keep the text of Android form fields at its CSS size #1838
- Measure an SVG's dashes by its `pathLength` on native #1833
- Lay out native grid columns that use `min()`, `max()` or `clamp()` with a percentage #1837
- Let an Android scroll snap reach its page while JavaScript is busy #1830 by @YevheniiKotyrlo
- Keep the Linux scroll bar with a box that code scrolls #1828
- Scroll a native `UI.VirtualList` to a focused row #1827
- Move an open Linux popover when its place changes #1826
- Show an Android toast or popover as soon as its content arrives #1825
- Allow `mask` and `clipPath` on shared SVG elements #1822 #1823
- Apply `font-family: inherit` and `all: unset` over a tag's default style #1819
- Use the page's own fonts in text fields on Android and Linux #1818
- Draw a clipped Android box's outline, and clip boxes with uneven corners before Android 13 #1820 #1824
- Keep drawing after Android recreates the activity #1817
- Leave out a missing Android push subtitle instead of showing "null" #1816
- Show the page behind a rounded popover's corners on Linux #1813
- Let an app's layered CSS win over One's colors in iPhone release builds #1815
- Let Escape close an open popover or sheet before it runs a web command #1812
- Parse pnpm-workspace.yaml without Bun global and drop duplicate RunLoop.Mode aliases
- Read pnpm-workspace.yaml packages in workspaceMemberPatterns
- Build Nitro packages on an Xcode newer than the release's #1811
- Keep 60 fps cadence on 90 Hz displays
- Keep WebGPU and WebGL alive in Chromium on Linux without a GPU
- Keep Safari's pipeline workers out of the simulator and the phone app
- Free a stopped iPhone world's buffers at once
- Stop ambient shading from smudging walls beside nearer objects
- Show Android stack navigation headers by default

### Performance

- Unpack glTF attributes into the final vertex buffer
- Share light capture programs between materials in WebKit
- Share a lit program between eight materials in WebKit
- Pace preview simulation to available frames
- Leave the light textures off unlit programs
- Keep queued frames visible during native resolution changes
- Show the scene before its light probes are ready
- Trim plain shadow draws and reuse scene texture bindings
- Resolve only the globals a material template uses
- Carry model offsets in indirect draws when supported
- Keep pooled sampled textures across views on one device
- Send just the changed tail of an inline style
- Share pooled static mesh buffers across scene views
- Keep a hot phone smooth by holding a lower resolution
- Avoid WebKit texture collections on wire proxies
- Release a decoded texture's image as soon as the texture is dropped
- Send Safari only the code and bindings each program uses
- Build Safari's scene programs on several workers at once
- Average the sky over a cone in closed form
- Tighten local light frustum clusters and spot-cone rejection
- Evaluate diffuse sky rings with a continuous degree-5 polynomial
- Elide dead environmentSky/skyFaces, split slim survey shaders, and track asset refcounts incrementally
- Restore early survey bounds for buffer/sampleLevel surfaces and streamline hierarchy/VecCursor
- Analyze custom light hooks to skip dead shadows, and batch TAA survey/resolve

### Docs

- Say how Keep Awake works on Android #1847
- Explain why sampling a completed frame needs an unconditional wake

### Contributors

- @YevheniiKotyrlo

**Full changelog**: https://github.com/onejs/one/compare/v3.30.2...v3.31.0
