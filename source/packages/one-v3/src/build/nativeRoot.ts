import type { FrameworkRoute } from './types'

const navigation = `@Observable @MainActor
final class OneRouteEntry: Identifiable, Hashable {
  nonisolated let id = UUID().uuidString
  let route: OneRoute
  let href: String

  init(_ route: OneRoute, href: String? = nil) { self.route = route; self.href = href ?? route.path }
  nonisolated static func == (lhs: OneRouteEntry, rhs: OneRouteEntry) -> Bool { lhs.id == rhs.id }
  nonisolated func hash(into hasher: inout Hasher) { hasher.combine(id) }
}

@Observable @MainActor
final class OneNavigation {
  static let shared = OneNavigation()
  var root = OneRouteEntry(OneRoute.initial)
  var path: [OneRouteEntry] = [] {
    didSet { publish() }
  }
  var requestsChanged: (([OneRouteRequest]) -> Void)?
  private var surfaces: [OneRouteEntry] = []

  var router: OneRouter { OneRouter(navigation: self) }
  func push(_ route: OneRoute) { path.append(OneRouteEntry(route)) }
  func replace(_ route: OneRoute) {
    if path.isEmpty { root = OneRouteEntry(route); publish() }
    else { path[path.count - 1] = OneRouteEntry(route) }
  }
  func back() { if !path.isEmpty { path.removeLast() } }

  var requests: [OneRouteRequest] {
    ([root] + path + surfaces).compactMap { entry in
      guard entry.route.isTypeScript else { return nil }
      return OneRouteRequest(id: entry.id, route: entry.route.key, path: entry.href,
        params: entry.route.paramsJSON,
        visible: entry == (path.last ?? root) || surfaces.contains(entry))
    }
  }

  func mount(_ entry: OneRouteEntry) {
    if !surfaces.contains(entry) { surfaces.append(entry); publish() }
  }

  func unmount(_ entry: OneRouteEntry) {
    surfaces.removeAll { $0 == entry }
    publish()
  }

  func navigate(_ operation: String, _ path: String) throws {
    if operation == "back" { back(); return }
    guard let route = OneRoute(path: path), operation == "push" || operation == "replace" else {
      throw NSError(domain: "OneRoute", code: 1, userInfo: [NSLocalizedDescriptionKey: "invalid route navigation"])
    }
    let entry = OneRouteEntry(route, href: path)
    if operation == "push" { self.path.append(entry) }
    else if self.path.isEmpty { root = entry; publish() }
    else { self.path[self.path.count - 1] = entry }
  }

  private func publish() { requestsChanged?(requests) }
}

struct OneRouteRequest: Codable {
  let id: String
  let route: String
  let path: String
  let params: String
  let visible: Bool
}

@Observable @MainActor
private final class OneSlotContent {
  let view: () -> AnyView
  init(_ view: @escaping () -> AnyView) { self.view = view }
}

struct OneSlot: View {
  @Environment(OneSlotContent.self) private var content
  var body: some View { content.view() }
}

private struct OneRouteStack: View {
  @Bindable var navigation: OneNavigation
  var body: some View {
    NavigationStack(path: $navigation.path) {
      OneRouteContent(entry: navigation.root)
        .navigationDestination(for: OneRouteEntry.self) { entry in
          OneRouteContent(entry: entry)
        }
    }
  }
}

struct OneSurface: View {
  @State private var entry: OneRouteEntry
  init(_ route: OneRoute) { _entry = State(initialValue: OneRouteEntry(route)) }
  var body: some View {
    OneRouteContent(entry: entry)
      .onAppear { OneNavigation.shared.mount(entry) }
      .onDisappear { OneNavigation.shared.unmount(entry) }
  }
}

`

const appleViewImport = `#if arch(wasm64)
@_spi(Peach) import UIKit
#elseif canImport(UIKit)
import UIKit
#elseif os(macOS)
import AppKit
#endif`

const routePortal = `#if os(macOS) || canImport(UIKit)
#if os(macOS)
typealias OneRoutePlatformView = NSView
#else
typealias OneRoutePlatformView = UIView
#endif

@MainActor enum OneRouteSurfaces {
  static var makeView: ((String) -> OneRoutePlatformView)?
}

#if os(macOS)
struct OneRoutePortal: NSViewRepresentable {
  let name: String
  func makeNSView(context: Context) -> NSView {
    guard let makeView = OneRouteSurfaces.makeView else { preconditionFailure("register the TypeScript surface host before opening a TypeScript route") }
    return makeView(name)
  }
  func updateNSView(_ view: NSView, context: Context) {}
}
#else
struct OneRoutePortal: UIViewRepresentable {
  let name: String
  func makeUIView(context: Context) -> UIView {
    #if arch(wasm64)
    let view = UIView()
    view._peachReactContentHost = name
    return view
    #else
    guard let makeView = OneRouteSurfaces.makeView else { preconditionFailure("register the TypeScript surface host before opening a TypeScript route") }
    return makeView(name)
    #endif
  }
  func updateUIView(_ view: UIView, context: Context) {
    #if arch(wasm64)
    view._peachReactContentHost = name
    #endif
  }
}
#endif
#endif`

export function nativeSlotSource(linked: boolean) {
  return `${appleViewImport}
#if canImport(UIKit)
${routePortal}
typealias OneSlot = OneRoutePortal
${
  linked
    ? `@objc(OneNativeRouteSlots) @MainActor final class OneNativeRouteSlots: NSObject {
  @objc static func installSurfaceFactory(_ factory: @escaping (String) -> UIView) {
    OneRouteSurfaces.makeView = factory
  }
}`
    : ''
}
#endif
`
}

export function nativeRootSource(
  routes: FrameworkRoute[],
  root: FrameworkRoute,
  linked: boolean,
): string {
  const kotlin = routes.find((route) => route.language === 'kotlin')
  if (kotlin)
    throw new Error(`${kotlin.file}: Kotlin route mounting needs the Android route host`)
  const pages = routes.filter((route) => !route.layout && !route.path.includes('+'))
  const initial = pages.find((route) => route.path === '/')
  if (!initial) throw new Error('a native root needs an index route')
  const needsJS = pages.some((route) => route.language === 'typescript')
  const caseName = (route: FrameworkRoute) =>
    route.name[0].toLowerCase() + route.name.slice(1)
  const pattern = (route: FrameworkRoute) =>
    `.${caseName(route)}${route.params.length ? `(${route.params.map((param) => `let ${param.name}`).join(', ')})` : ''}`
  const params = (route: FrameworkRoute) =>
    `${route.name}Params(${route.params.map((param) => `${param.name}: ${param.name}`).join(', ')})`
  const encode = (value: string) =>
    `String(decoding: try! JSONEncoder().encode(${value}), as: UTF8.self)`
  const layouts = (route: FrameworkRoute) => {
    const result: FrameworkRoute[] = []
    for (let key = route.parentLayout; key && key !== root.contextKey; ) {
      const layout = routes.find((candidate) => candidate.contextKey === key)
      if (!layout) throw new Error(`missing layout ${key}`)
      result.push(layout)
      key = layout.parentLayout
    }
    return result
  }
  for (const route of routes.filter((route) => route.layout && route !== root)) {
    if (route.language !== 'swift')
      throw new Error(
        `${route.file}: native navigation currently requires native layouts`,
      )
  }
  const content = (route: FrameworkRoute) => {
    let view =
      route.language === 'typescript'
        ? 'OneRoutePortal(name: entry.id)'
        : `${route.nativeView}().environment(${route.name}RouteContext(params: ${params(route)}, router: navigation.router))`
    for (const layout of layouts(route)) {
      view = `${layout.nativeView}().environment(${layout.name}RouteContext(params: ${params(layout)}, router: navigation.router)).environment(OneSlotContent { AnyView(${view}) })`
    }
    return view
  }
  return `${navigation}
extension OneRoute {
  static var initial: OneRoute { .${caseName(initial)} }
  var key: String {
    switch self {
${pages.map((route) => `    case .${caseName(route)}: return ${JSON.stringify(route.contextKey)}`).join('\n')}
    }
  }
  var paramsJSON: String {
    switch self {
${pages.map((route) => `    case ${pattern(route)}: return ${encode(params(route))}`).join('\n')}
    }
  }
  var isTypeScript: Bool {
    switch self {
${pages.map((route) => `    case .${caseName(route)}: return ${route.language === 'typescript' ? 'true' : 'false'}`).join('\n')}
    }
  }
  init?(path: String) {
    let parts = path.split(separator: "?", maxSplits: 1, omittingEmptySubsequences: false)[0].split(separator: "/").map(String.init)
${pages
  .map((route) => {
    const segments = route.path.split('/').filter(Boolean)
    const deep = route.params.some((param) => param.deep)
    const deepIndex = segments.findIndex((segment) => segment.startsWith('[...'))
    const position = (index: number) =>
      deepIndex >= 0 && index > deepIndex
        ? `parts.count - ${segments.length - index}`
        : index
    const checks = [`parts.count ${deep ? '>=' : '=='} ${segments.length}`]
    segments.forEach((segment, index) => {
      if (!segment.startsWith('['))
        checks.push(`parts[${position(index)}] == ${JSON.stringify(segment)}`)
    })
    const args = route.params
      .map((param) => {
        const index = segments.indexOf(`[${param.deep ? '...' : ''}${param.name}]`)
        return `${param.name}: ${param.deep ? `parts.dropFirst(${index}).dropLast(${segments.length - index - 1}).map { $0.removingPercentEncoding! }` : `parts[${position(index)}].removingPercentEncoding!`}`
      })
      .join(', ')
    return `    if ${checks.join(', ')} {\n      guard parts.allSatisfy({ $0.removingPercentEncoding != nil }) else { return nil }\n      self = .${caseName(route)}${args ? `(${args})` : ''}; return\n    }`
  })
  .join('\n')}
    return nil
  }
}

private struct OneRouteContent: View {
  let entry: OneRouteEntry
  private var navigation: OneNavigation { .shared }
  @ViewBuilder var body: some View {
    switch entry.route {
${pages.map((route) => `    case ${pattern(route)}:\n      ${content(route)}`).join('\n')}
    }
  }
}

private struct OneNativeRoot: View {
  @State private var navigation = OneNavigation.shared
  var body: some View {
    ${root.nativeView}().environment(${root.name}RouteContext(params: ${root.name}Params(), router: navigation.router))
      .environment(OneSlotContent { AnyView(OneRouteStack(navigation: navigation)) })
  }
}

@MainActor public func makeOneNativeRoot() -> some View { OneNativeRoot() }

${appleViewImport}

${linked ? '#if canImport(UIKit) || os(macOS)' : '#if !arch(wasm64) && (canImport(UIKit) || os(macOS))'}
@objc(OneNativeRouteBridge) @MainActor public final class OneRouteDeviceBridge: NSObject {
  @objc public static let shared = OneRouteDeviceBridge()
  #if os(macOS)
  @objc public func makeRootViewController() -> NSViewController {
    NSHostingController(rootView: makeOneNativeRoot())
  }
  #else
  @objc public func makeRootViewController() -> UIViewController {
    UIHostingController(rootView: makeOneNativeRoot())
  }
  #endif
${
  needsJS
    ? `  @objc public func observe(_ callback: @escaping (String) -> Void) {
    let publish: ([OneRouteRequest]) -> Void = { requests in
      callback(String(decoding: try! JSONEncoder().encode(requests), as: UTF8.self))
    }
    OneNavigation.shared.requestsChanged = publish
    publish(OneNavigation.shared.requests)
  }
  @objc public func navigate(_ operation: String, path: String) throws {
    try OneNavigation.shared.navigate(operation, path)
  }
  #if os(macOS)
  @objc func installSurfaceFactory(_ factory: @escaping (String) -> NSView) {
    OneRouteSurfaces.makeView = factory
  }
  #elseif !arch(wasm64)
  @objc public func installSurfaceFactory(_ factory: @escaping (String) -> UIView) {
    OneRouteSurfaces.makeView = factory
  }
  #endif
`
    : ''
}}
#endif
${
  needsJS && !linked
    ? `
#if arch(wasm64)
@MainActor final class OneRouteBridge: PeachModule {
  init() {}
  func observe(_ callback: @escaping ([OneRouteRequest]) -> Void) {
    OneNavigation.shared.requestsChanged = callback
    callback(OneNavigation.shared.requests)
  }
  func navigate(_ operation: String, _ path: String) throws {
    try OneNavigation.shared.navigate(operation, path)
  }
}
#endif
`
    : ''
}${needsJS ? routePortal : ''}`
}
