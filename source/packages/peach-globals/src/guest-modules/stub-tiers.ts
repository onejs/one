// stub-tiers
//
// canonical list of stub specifiers that ship in compat-runtime (the "core"
// tier). everything else lives in lazyPackageLoaders inside stub-registry.ts
// and ships as a separate per-stub chunk that loads on demand via the bundle
// pre-scan path.
//
// see plans/archive/2026-shipped-features/compat-lazy-load.md (removed; see git history) for the full policy. summary:
//
//   - CORE = statically imported, bundled into compat-runtime, always loaded.
//     the set is the union of native-shimmed specifiers required by canonical
//     demos (bluesky / 3pc / uniswap / takeout / expensify / artsy). plus a
//     few transitively-pulled expo internals that every expo bundle hits.
//
//   - LAZY = dynamic import in stub-registry.ts. each loader becomes its own
//     vite chunk. typical tenant fetches 0–5 of these.
//
//   - PURE-JS PACKAGES are NOT stubbed at all. per the second golden rule we
//     trust sootsim's RN primitives to handle them.
//
// BUILD-TIME RESOLVABLE package stubs live in stub-manifest.ts and are spread
// into this set by runtime tier. runtime-only stubs that do not participate in
// build-time package resolution remain listed here.
//
// THIS LIST MUST STAY IN SYNC WITH THE STATIC IMPORTS IN stub-registry.ts.

import { reactNativeDeepStubSpecifiersByRuntimeTier } from './stub-manifest.ts'

export const CORE_STUBS: ReadonlySet<string> = new Set([
  // ─── react + react-native runtime ─────────────────────────────────
  // ship the React copy + jsx runtimes + RN shim. every tenant needs them.
  // not "stubs" in the user-facing sense but they ride in compat-runtime
  // because they back the rest of the registry.
  'react',
  'react-dom',
  'react/jsx-runtime',
  'react/jsx-dev-runtime',
  'react-native',
  'react-native-web',
  ...reactNativeDeepStubSpecifiersByRuntimeTier('core'),

  // expo metro async-require helper. modern expo bundles call this directly
  // for split-chunk loading; missing it crashes boot.
  'expo/internal/async-require-module',
  // expo winter patches are deep paths reached through the bare expo module.
  // bundle pre-scan cannot identify them before their module-scope code runs.
  'expo/build/winter/FormData',
  'expo/src/winter/FormData',

  // workspace package, not really a "stub" but routed through the registry
  'peach-swipeable',
])
