var $=`@Observable @MainActor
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

`,O=`#if arch(wasm64)
@_spi(Peach) import UIKit
#elseif canImport(UIKit)
import UIKit
#elseif os(macOS)
import AppKit
#endif`,w=`#if os(macOS) || canImport(UIKit)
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
#endif`;function V(o){return`${O}
#if canImport(UIKit)
${w}
typealias OneSlot = OneRoutePortal
${o?`@objc(OneNativeRouteSlots) @MainActor final class OneNativeRouteSlots: NSObject {
  @objc static func installSurfaceFactory(_ factory: @escaping (String) -> UIView) {
    OneRouteSurfaces.makeView = factory
  }
}`:""}
#endif
`}function k(o,s,m){let g=o.find(e=>e.language==="kotlin");if(g)throw new Error(`${g.file}: Kotlin route mounting needs the Android route host`);let i=o.filter(e=>!e.layout&&!e.path.includes("+")),h=i.find(e=>e.path==="/");if(!h)throw new Error("a native root needs an index route");let p=i.some(e=>e.language==="typescript"),u=e=>e.name[0].toLowerCase()+e.name.slice(1),v=e=>`.${u(e)}${e.params.length?`(${e.params.map(t=>`let ${t.name}`).join(", ")})`:""}`,f=e=>`${e.name}Params(${e.params.map(t=>`${t.name}: ${t.name}`).join(", ")})`,S=e=>`String(decoding: try! JSONEncoder().encode(${e}), as: UTF8.self)`,R=e=>{let t=[];for(let a=e.parentLayout;a&&a!==s.contextKey;){let r=o.find(l=>l.contextKey===a);if(!r)throw new Error(`missing layout ${a}`);t.push(r),a=r.parentLayout}return t};for(let e of o.filter(t=>t.layout&&t!==s))if(e.language!=="swift")throw new Error(`${e.file}: native navigation currently requires native layouts`);let b=e=>{let t=e.language==="typescript"?"OneRoutePortal(name: entry.id)":`${e.nativeView}().environment(${e.name}RouteContext(params: ${f(e)}, router: navigation.router))`;for(let a of R(e))t=`${a.nativeView}().environment(${a.name}RouteContext(params: ${f(a)}, router: navigation.router)).environment(OneSlotContent { AnyView(${t}) })`;return t};return`${$}
extension OneRoute {
  static var initial: OneRoute { .${u(h)} }
  var key: String {
    switch self {
${i.map(e=>`    case .${u(e)}: return ${JSON.stringify(e.contextKey)}`).join(`
`)}
    }
  }
  var paramsJSON: String {
    switch self {
${i.map(e=>`    case ${v(e)}: return ${S(f(e))}`).join(`
`)}
    }
  }
  var isTypeScript: Bool {
    switch self {
${i.map(e=>`    case .${u(e)}: return ${e.language==="typescript"?"true":"false"}`).join(`
`)}
    }
  }
  init?(path: String) {
    let parts = path.split(separator: "?", maxSplits: 1, omittingEmptySubsequences: false)[0].split(separator: "/").map(String.init)
${i.map(e=>{let t=e.path.split("/").filter(Boolean),a=e.params.some(n=>n.deep),r=t.findIndex(n=>n.startsWith("[...")),l=n=>r>=0&&n>r?`parts.count - ${t.length-n}`:n,d=[`parts.count ${a?">=":"=="} ${t.length}`];t.forEach((n,c)=>{n.startsWith("[")||d.push(`parts[${l(c)}] == ${JSON.stringify(n)}`)});let y=e.params.map(n=>{let c=t.indexOf(`[${n.deep?"...":""}${n.name}]`);return`${n.name}: ${n.deep?`parts.dropFirst(${c}).dropLast(${t.length-c-1}).map { $0.removingPercentEncoding! }`:`parts[${l(c)}].removingPercentEncoding!`}`}).join(", ");return`    if ${d.join(", ")} {
      guard parts.allSatisfy({ $0.removingPercentEncoding != nil }) else { return nil }
      self = .${u(e)}${y?`(${y})`:""}; return
    }`}).join(`
`)}
    return nil
  }
}

private struct OneRouteContent: View {
  let entry: OneRouteEntry
  private var navigation: OneNavigation { .shared }
  @ViewBuilder var body: some View {
    switch entry.route {
${i.map(e=>`    case ${v(e)}:
      ${b(e)}`).join(`
`)}
    }
  }
}

private struct OneNativeRoot: View {
  @State private var navigation = OneNavigation.shared
  var body: some View {
    ${s.nativeView}().environment(${s.name}RouteContext(params: ${s.name}Params(), router: navigation.router))
      .environment(OneSlotContent { AnyView(OneRouteStack(navigation: navigation)) })
  }
}

@MainActor public func makeOneNativeRoot() -> some View { OneNativeRoot() }

${O}

${m?"#if canImport(UIKit) || os(macOS)":"#if !arch(wasm64) && (canImport(UIKit) || os(macOS))"}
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
${p?`  @objc public func observe(_ callback: @escaping (String) -> Void) {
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
`:""}}
#endif
${p&&!m?`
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
`:""}${p?w:""}`}export{k as nativeRootSource,V as nativeSlotSource};
