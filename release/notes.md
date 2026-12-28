## What's changed

### Fixes

- Keep Android tab icon views for the native bar to draw
- Keep checking loader calls when the page shares an import
- Distinguish loader component references from client calls in one check
- Honor web-only projects in one check
- Render interactive Markdown blocks without losing JSX metadata to JSON
- Measure inline flex children together on their flex line
- Send events through a web portal’s React parents
- Keep a fieldset's rendered legend out of its flex and grid items
- Keep the first Mac toolbar menu action visible
- Dispatch Mac title bar presses to the hit view
- Expose native form properties on the elements that own them
- Link Quick Look for Markdown images on iOS
- Honor native DOM text writes and event handlers
- Resolve bundled service exports after minification
- Read the window's size on a later mount, join dictation as browsers send it, and ask for a 720p camera #1721
- Draw into iframes with createPortal, and answer React DOM's preload and form reset calls #1721
- Lay out held absolute boxes, nested grids and overfull auto margins as browsers do #1719

### Performance

- Precompress gltf and webassembly assets
- Share prism rims and smooth side vertices
- Reduce mesh decoding and transform work
- Share motion and shadow pipelines across finishes

**Full changelog**: https://github.com/onejs/one/compare/v3.27.0...v3.27.1
