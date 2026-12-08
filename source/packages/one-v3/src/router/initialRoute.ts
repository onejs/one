import { loadRuntime, sessionFor, type AppRuntime, type Runtime } from './routeRoot'
import { layoutScreens } from './stackState'
import type { Location } from './navigation'
import type { NavigationSession } from './navigationSession'

async function resolveInitialDestinations({
  navigation,
  modules,
}: {
  navigation: Pick<NavigationSession, 'entry' | 'getSnapshot' | 'resolve'>
  modules: AppRuntime['modules']
}): Promise<Location[]> {
  const { location } = navigation.entry()
  const match = location.match
  if (!match) return []
  const { routes } = navigation.getSnapshot()
  const destinations: Location[] = []
  for (const layout of match.route.layouts) {
    const { unstable_settings: settings } = await modules.load(layout.file)
    if (!settings) continue
    const group = layout.segments.findLast((segment) => segment.kind === 'group')
    const specific = group && settings[group.value]
    const name =
      specific && typeof specific === 'object' && 'initialRouteName' in specific
        ? specific.initialRouteName
        : settings.initialRouteName
    if (typeof name !== 'string') continue
    const href = layoutScreens(routes, layout, match.params).get(name)
    if (
      !href ||
      href === location.href ||
      destinations.some((entry) => entry.href === href)
    )
      continue
    const initial = navigation.resolve(href)
    if (
      initial?.match &&
      (initial.match.route !== match.route || initial.pathname !== location.pathname)
    )
      destinations.push(initial)
  }
  return destinations
}

export async function seedInitialBackStack(
  runtime: Runtime,
  prepareRoute?: (location: Location) => Promise<unknown> | undefined,
) {
  const destinations = await resolveInitialDestinations({
    navigation: sessionFor(runtime),
    modules: runtime.modules,
  })
  if (!destinations.length) return
  await prepareBackStack(runtime, destinations, prepareRoute)
}

async function prepareBackStack(
  runtime: Runtime,
  destinations: readonly Location[],
  prepareRoute?: (location: Location) => Promise<unknown> | undefined,
) {
  const { loaders } = runtime
  const releases = destinations.map((destination) => loaders.retain(destination))
  try {
    const prepared = await Promise.all(
      destinations.map(async (destination) => {
        const [redirect] = await Promise.all([
          loaders.prepare(destination),
          prepareRoute?.(destination),
        ])
        return redirect ? undefined : destination
      }),
    )
    const entries = prepared.filter((destination) => destination !== undefined)
    if (entries.length) {
      const navigation =
        sessionFor(runtime).active ?? (await loadRuntime(runtime)).navigation
      navigation.seedBackStack(entries)
    }
  } finally {
    for (const release of releases) release()
  }
}

export async function prepareNativeInitialRoute(
  runtime: AppRuntime,
  history?: readonly string[],
) {
  const { navigation, loaders } = runtime
  const { location } = navigation.entry()
  const destinations: Location[] = []
  for (const href of history ?? []) {
    if (!href.startsWith('/')) continue
    const saved = navigation.resolve(href)
    if (saved?.match && saved.match.route.segments.at(-1)?.kind !== 'notFound')
      destinations.push(saved)
  }
  if (!destinations.length) {
    destinations.push(...(await resolveInitialDestinations(runtime)))
  }
  const redirect = await loaders.prepare(location, false, 'initial')
  if (redirect) {
    await navigation.replace(redirect)
    return
  }
  await prepareBackStack(runtime, destinations)
  if (history !== undefined) navigation.markRestoredLaunch()
}
