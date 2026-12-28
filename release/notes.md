## What's changed

### Features

- Render a component to pixels in Bun with renderToPixels #1406
- Take screenshots and recordings in one test, and settle when the screen rests
- Send headers with a native WebSocket #1715
- UI.Glass is clear without system glass, with a fallback #1707
- Add --sourcemap to one export #1709 #1343 by @aleclarson

### Fixes

- Keep a tapped Markdown picture from ending the app
- Open the dev menu only for a shake made in the app
- Tell Bun plugins the build mode, and build in production mode #1720
- Run a page's middleware for the public file that replaces it
- Use the engine whose built-in modules match One's host
- Run an app's middleware for its public html documents
- Stop an app from freezing when nested views trade places
- Keep page titles and meta tags in the document head #1718 by @YevheniiKotyrlo
- Five defects on pages One serves #1718 by @YevheniiKotyrlo
- Give labels, fields and forms their links to each other #1717
- Answer element.children, contains and parentElement as a browser does #1717
- Hide the native range track with appearance: none by @YevheniiKotyrlo
- Find any element by test ID in Mac tests
- Type the settle options in native test drivers
- Let an app name its shader functions anything
- Close the lit seams in point light shadows
- Find an element's text once in Linux tests
- Read an element's real box when a press starts on the web
- Inherit registered lengths in pixels and measure lh from the font #1714
- Keep a removed VirtualList row in place as it animates out
- Run transitions of registered custom properties #1702
- Draw masks, clip-path and mixed corner radii in Mac apps
- Animate everything that reads an @property value #1702
- Keep Mac scrollbars visible on the page's own background #1708 by @aleclarson
- Keep iPhone scroll areas in place when their top row moves
- Keep SVG proportions and clip covered images on Android #1711
- Declare the DOM members apps already answer #1710 by @YevheniiKotyrlo
- Stop iOS and Mac apps crashing on Temporal and legacy text encodings #1473
- Keep native lists in place when their top row moves
- Hide WebAssembly in iOS and Mac apps #1473
- Keep a native list in place when its top row moves
- Keep a list in place when its top row moves
- Keep a worker whose package has no side effects
- Leave touches to whatever covers a native control #1706
- Run a deleted element's cleanups before removing it #1704
- Keep focus that reached a menu item before the menu finished opening
- Resolve platform files for dotted module names #1701
- Type portable controls without the browser library

### Performance

- Keep the selectors an app looks up by #1716 by @YevheniiKotyrlo

### Docs

- Document the iPhone deceleration setting on UI.Scroll

### Contributors

- @YevheniiKotyrlo
- @aleclarson

**Full changelog**: https://github.com/onejs/one/compare/v3.26.5...v3.27.0
