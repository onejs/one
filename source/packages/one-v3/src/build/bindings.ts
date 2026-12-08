import type { FrameworkRoute } from './types'

export function identifier(value: string): string {
  const parts = value
    .replace(/\[\.\.\./g, ' ')
    .replace(/[^A-Za-z0-9_]+/g, ' ')
    .trim()
    .split(/\s+/)
    .filter(Boolean)
  const name =
    parts.map((part) => part[0].toUpperCase() + part.slice(1)).join('') || 'Index'
  return /^\d/.test(name) ? `Route${name}` : name
}

export function routeBindings(
  routes: FrameworkRoute[],
  language: 'swift' | 'kotlin',
  nativeRoot = false,
  linked = false,
): string {
  const swift = language === 'swift'
  const declarations: string[] = []
  for (const route of routes) {
    const fields = route.params.map((param) =>
      swift
        ? `  let ${param.name}: ${param.deep ? '[String]' : 'String'}`
        : `  val ${param.name}: ${param.deep ? 'List<String>' : 'String'}`,
    )
    declarations.push(
      swift
        ? `struct ${route.name}Params: Codable {\n${fields.join('\n')}\n}`
        : fields.length
          ? `data class ${route.name}Params(\n${fields.join(',\n')}\n)`
          : `class ${route.name}Params`,
    )
  }

  const pages = routes.filter((route) => !route.layout && !route.path.includes('+'))
  if (swift) {
    declarations.push(
      `enum OneRoute: Hashable {\n${pages
        .map((route) => {
          const args = route.params
            .map((p) => `${p.name}: ${p.deep ? '[String]' : 'String'}`)
            .join(', ')
          return `  case ${route.name[0].toLowerCase() + route.name.slice(1)}${args ? `(${args})` : ''}`
        })
        .join('\n')}\n\n  var path: String {\n    switch self {\n${pages
        .map((route) => {
          const name = route.name[0].toLowerCase() + route.name.slice(1)
          const bindings = route.params.map((p) => `let ${p.name}`).join(', ')
          let path = route.path
          for (const param of route.params) {
            const value = param.deep
              ? `${param.name}.map { Self.segment($0) }.joined(separator: "/")`
              : `Self.segment(${param.name})`
            path = path.replace(
              `[${param.deep ? '...' : ''}${param.name}]`,
              `\\(${value})`,
            )
          }
          return `    case .${name}${bindings ? `(${bindings})` : ''}: return "${path}"`
        })
        .join(
          '\n',
        )}\n    }\n  }\n\n  private static func segment(_ value: String) -> String {\n    value.addingPercentEncoding(withAllowedCharacters: CharacterSet.alphanumerics.union(CharacterSet(charactersIn: "-._~")))!\n  }\n}`,
    )
    declarations.push(
      nativeRoot
        ? `@MainActor struct OneRouter {\n  let navigation: OneNavigation\n  func push(_ route: OneRoute) { navigation.push(route) }\n  func replace(_ route: OneRoute) { navigation.replace(route) }\n  func back() { navigation.back() }\n}`
        : `struct OneRouter {\n  let navigate: (String, String) -> Void\n  func push(_ route: OneRoute) { navigate("push", route.path) }\n  func replace(_ route: OneRoute) { navigate("replace", route.path) }\n  func back() { navigate("back", "") }\n}`,
    )
    for (const route of routes.filter((value) => value.language === 'swift')) {
      const slot = route.layout ? `  let slotName: String${nativeRoot ? '?' : ''}\n` : ''
      const navigationArgument = nativeRoot
        ? 'router: OneRouter'
        : 'onNavigate: @escaping (String, String) -> Void'
      declarations.push(
        `@Observable final class ${route.name}RouteContext {\n  let params: ${route.name}Params\n${slot}  let router: OneRouter\n  init(params: ${route.name}Params, ${route.layout ? `slotName: String${nativeRoot ? '? = nil' : ''}, ` : ''}${navigationArgument}) {\n    self.params = params\n${route.layout ? '    self.slotName = slotName\n' : ''}    self.router = ${nativeRoot ? 'router' : 'OneRouter(navigate: onNavigate)'}\n  }\n}`,
      )
      if (!nativeRoot && !(linked && route.nativeViewProps?.length))
        declarations.push(
          `public struct OneRouteView${route.name}: View {\n  let params: ${route.name}Params\n${slot}  let onNavigate: (String, String) -> Void\n  public var body: some View {\n    ${route.nativeView}().environment(${route.name}RouteContext(params: params, ${route.layout ? 'slotName: slotName, ' : ''}onNavigate: onNavigate))\n  }\n}`,
        )
    }
  } else {
    declarations.push(
      `sealed class OneRoute {\n  abstract val path: String\n${pages
        .map((route) => {
          const args = route.params
            .map((p) => `val ${p.name}: ${p.deep ? 'List<String>' : 'String'}`)
            .join(', ')
          let path = route.path
          for (const param of route.params) {
            path = path.replace(
              `[${param.deep ? '...' : ''}${param.name}]`,
              param.deep
                ? `\${${param.name}.joinToString("/") { segment(it) }}`
                : `\${segment(${param.name})}`,
            )
          }
          return `  ${args ? `data class ${route.name}(${args})` : `data object ${route.name}`} : OneRoute() {\n    override val path: String = "${path}"\n  }`
        })
        .join(
          '\n',
        )}\n  companion object {\n    private fun segment(value: String): String = value.encodeToByteArray().joinToString("") { byte ->\n      val code = byte.toInt() and 255\n      if (code in 65..90 || code in 97..122 || code in 48..57 || code.toChar() in "-._~") code.toChar().toString()\n      else "%" + code.toString(16).uppercase().padStart(2, '0')\n    }\n  }\n}`,
    )
    declarations.push(
      `class OneRouter(private val navigate: (String, String) -> Unit) {\n  fun push(route: OneRoute) = navigate("push", route.path)\n  fun replace(route: OneRoute) = navigate("replace", route.path)\n  fun back() = navigate("back", "")\n}`,
    )
  }
  return declarations.join('\n\n') + '\n'
}
