declare global {
  function __peachCall(
    op: 'diagnosticsRoute',
    name: string,
    href: string,
    committed?: true,
    reloadUrl?: string,
  ): void
  function __peachCall(op: 'firstRouteRendered' | 'startupFailed'): void
}

// names the screen for stall, bridge and interaction records; native keeps the latest
export function reportAppleRoute(
  name: string,
  href: string,
  committed?: true,
  reloadUrl?: string,
) {
  __peachCall('diagnosticsRoute', name, href, committed, reloadUrl)
}

// the router rendered its first route: an over-the-air update on trial is proven
export function reportAppleFirstRouteRendered() {
  __peachCall('firstRouteRendered')
}
