---
title: "Features"
description: "Overview of One capabilities across the Bun compiler, shared native core, One UI, One Markdown, graphics, and agent tooling."
---

See the [Status page](status.md) for target readiness across web, iOS, macOS, Android, Linux, and Stage.

## Toolchain and engine

| Feature | Details |
| --- | --- |
| Bun bundler and engine | Bundles web and native apps from one `one.config.ts`. On native it is also the JS engine, compiling release builds ahead of time to machine code, with React and dependencies built in. |
| One file or full project | Run `one dev` beside a single `index.tsx`, or scaffold a full app with `one create`. |
| Portability checks (`one check`) | Validates HTML elements, CSS properties, DOM globals, and platform imports against every target alongside TypeScript. |
| Route types | `one dev` and `one check` write `routes.d.ts`, typing `<Link>`, `useRouter()`, `createRoute()`, and `href()`. |
| Environment guards & secret scanning | `server-only`, `client-only`, `web-only`, and `native-only` fail the build in the wrong bundle, and `build.securityScan` flags secrets in client bundles. |
| `'use background'` workers | Top-level exported `async function` declarations starting with `'use background'` run in a worker on web and native with their imports split off the main bundle. |
| Platform files | Extensionless imports automatically pick `.ios`, `.android`, `.macos`, `.linux`, `.windows`, `.desktop`, `.native`, or `.web` variants per target. |

## Routing, rendering, and Markdown

| Feature | Details |
| --- | --- |
| Flexible route declarations | Declare routes with a folder (`routes/` or `app/`), a `routes.ts` file (`one/routes`), or flat files in the project root. |
| Per-route render modes | Mix `+ssg`, `+ssr`, `+spa`, and `+api` in one app, including SSR or SSG layouts around SPA pages. |
| Typed loaders & server JSX | Page and layout loaders run in parallel on the server and strip out of client/native bundles, with `watchFile()` reloads, `loaderCache`, `redirect()`, `setResponseHeaders()`, and schema-validated `useSearchParams()`. |
| Markdown with components | `one/markdown` renders Markdown files with server components (`renderMarkdownFile`) or streams component blocks into replies (`renderMarkdownBlock`, `Markdown`). |
| Swift and Kotlin routes | `.swift` (SwiftUI) and `.kt` (Compose) routes sit directly alongside TypeScript routes. |
| Middleware and API routes | Nested `_middleware.ts` chains and `+api.ts` endpoints on Web `Request`/`Response` with Cloudflare Workers `env` and `waitUntil`. |

## Styling, UI controls, and native platforms

| Feature | Details |
| --- | --- |
| Hybrid native and custom rendering | Semantic HTML, camelCase inline styles, custom properties, `light-dark()`, Tailwind v4, and `style()` classes render alongside platform-native controls in the same tree. |
| `one/ui` controls | Native-backed `Dialog`, `Sheet`, `AlertDialog`, `Popover`, `Menu`, `ContextMenu`, `Select`, `Tabs`, `Tooltip`, `Toast`, `VirtualList`, `Code`, `Diff`, `Presence`, `Button`, `CommandButton`, `Input`, `TextArea`, `DateField`, `Switch`, `Slider`, `Checkbox`, `RadioGroup`, `Toggle`, `ToggleGroup`, `Field`, `Fieldset`, `Form`, `Group`, `Toolbar`, `Menubar`, `List`, `ListItem`, `Scroll`, `Progress`, `Spinner`, `Accordion`, `Collapsible`, `Swipeable`, `MediaViewer`, and `Glass`. |
| `One.*` OS services | `Purchases`, `Passkeys`, `LocalAuthentication`, `Notifications`, `ImagePicker`, `DocumentPicker`, `Speech`, `SpeechSynthesis`, `LanguageModel`, `Haptics`, `Crypto`, `Database`, `SecureStore`, `Storage`, `Clipboard`, `Share`, `Location`, `Network`, `Audio`, and `Updates`. |
| Keyboard, focus, commands & windows | `One.Keyboard`, `Focus`, `routes/_commands.ts`, and `routes/_desktop.ts` with `one/desktop` for multi-window menus and persisted state. |
| Reactive values and gestures | `useValue` with `motion` updates styles without re-rendering, and `useGesture` recognizes continuous gestures. |

## Graphics, Stage, and skins

| Feature | Details |
| --- | --- |
| WGSL shaders over native UI | `Shader` for standalone fragment shaders and `ShaderEffect` with `sample_backdrop(uv)` and `sample_content(uv)` over native UI or camera previews. |
| Cross-platform 2D Canvas | `Canvas` and `Drawing` powered by Skia on native and Canvas 2D on web. |
| 3D and games (`one/game`) | `ModelViewer` for orbiting GLB and procedural meshes, plus `World` ECS and `Scene.View` for full 3D scenes. |
| Stage and skins | Run an entire app inside a web-worker Canvas with mirrored DOM accessibility (`one/stage`) and swap themes declaratively (`one/skin`). |

## Testing, profiling, and coding agents

| Feature | Details |
| --- | --- |
| Cross-target tests (`one/test`, `one test`) | Write `*.one.test.ts` suites with `getByRole`, `getByTestId`, `getByText`, controlled clock, and network stubs across headless, Chromium, iOS, macOS, Android, and Linux. |
| Production audit (`one verify`) | Builds for production, runs tests, and audits accessibility, overflow, 200% text size, and scroll frame budget at 390 px and 1024 px in light and dark. |
| Runtime profiler (`One.Profiler`) | Zero-cost-when-off JSC sampling, native phase breakdown, floating UIKit HUD, and native iOS render highlights. |
| MCP server (`one mcp`) | Gives coding agents local docs search, `one check`, `one verify`, route screenshots (`one capture`), and dev-menu feedback reports. |
