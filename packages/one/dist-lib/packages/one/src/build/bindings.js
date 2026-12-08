function g(s){let r=s.replace(/\[\.\.\./g," ").replace(/[^A-Za-z0-9_]+/g," ").trim().split(/\s+/).filter(Boolean).map(c=>c[0].toUpperCase()+c.slice(1)).join("")||"Index";return/^\d/.test(r)?`Route${r}`:r}function $(s,u,r=!1,c=!1){let l=u==="swift",i=[];for(let n of s){let e=n.params.map(a=>l?`  let ${a.name}: ${a.deep?"[String]":"String"}`:`  val ${a.name}: ${a.deep?"List<String>":"String"}`);i.push(l?`struct ${n.name}Params: Codable {
${e.join(`
`)}
}`:e.length?`data class ${n.name}Params(
${e.join(`,
`)}
)`:`class ${n.name}Params`)}let p=s.filter(n=>!n.layout&&!n.path.includes("+"));if(l){i.push(`enum OneRoute: Hashable {
${p.map(n=>{let e=n.params.map(a=>`${a.name}: ${a.deep?"[String]":"String"}`).join(", ");return`  case ${n.name[0].toLowerCase()+n.name.slice(1)}${e?`(${e})`:""}`}).join(`
`)}

  var path: String {
    switch self {
${p.map(n=>{let e=n.name[0].toLowerCase()+n.name.slice(1),a=n.params.map(o=>`let ${o.name}`).join(", "),t=n.path;for(let o of n.params){let m=o.deep?`${o.name}.map { Self.segment($0) }.joined(separator: "/")`:`Self.segment(${o.name})`;t=t.replace(`[${o.deep?"...":""}${o.name}]`,`\\(${m})`)}return`    case .${e}${a?`(${a})`:""}: return "${t}"`}).join(`
`)}
    }
  }

  private static func segment(_ value: String) -> String {
    value.addingPercentEncoding(withAllowedCharacters: CharacterSet.alphanumerics.union(CharacterSet(charactersIn: "-._~")))!
  }
}`),i.push(r?`@MainActor struct OneRouter {
  let navigation: OneNavigation
  func push(_ route: OneRoute) { navigation.push(route) }
  func replace(_ route: OneRoute) { navigation.replace(route) }
  func back() { navigation.back() }
}`:`struct OneRouter {
  let navigate: (String, String) -> Void
  func push(_ route: OneRoute) { navigate("push", route.path) }
  func replace(_ route: OneRoute) { navigate("replace", route.path) }
  func back() { navigate("back", "") }
}`);for(let n of s.filter(e=>e.language==="swift")){let e=n.layout?`  let slotName: String${r?"?":""}
`:"",a=r?"router: OneRouter":"onNavigate: @escaping (String, String) -> Void";i.push(`@Observable final class ${n.name}RouteContext {
  let params: ${n.name}Params
${e}  let router: OneRouter
  init(params: ${n.name}Params, ${n.layout?`slotName: String${r?"? = nil":""}, `:""}${a}) {
    self.params = params
${n.layout?`    self.slotName = slotName
`:""}    self.router = ${r?"router":"OneRouter(navigate: onNavigate)"}
  }
}`),!r&&!(c&&n.nativeViewProps?.length)&&i.push(`public struct OneRouteView${n.name}: View {
  let params: ${n.name}Params
${e}  let onNavigate: (String, String) -> Void
  public var body: some View {
    ${n.nativeView}().environment(${n.name}RouteContext(params: params, ${n.layout?"slotName: slotName, ":""}onNavigate: onNavigate))
  }
}`)}}else i.push(`sealed class OneRoute {
  abstract val path: String
${p.map(n=>{let e=n.params.map(t=>`val ${t.name}: ${t.deep?"List<String>":"String"}`).join(", "),a=n.path;for(let t of n.params)a=a.replace(`[${t.deep?"...":""}${t.name}]`,t.deep?`\${${t.name}.joinToString("/") { segment(it) }}`:`\${segment(${t.name})}`);return`  ${e?`data class ${n.name}(${e})`:`data object ${n.name}`} : OneRoute() {
    override val path: String = "${a}"
  }`}).join(`
`)}
  companion object {
    private fun segment(value: String): String = value.encodeToByteArray().joinToString("") { byte ->
      val code = byte.toInt() and 255
      if (code in 65..90 || code in 97..122 || code in 48..57 || code.toChar() in "-._~") code.toChar().toString()
      else "%" + code.toString(16).uppercase().padStart(2, '0')
    }
  }
}`),i.push(`class OneRouter(private val navigate: (String, String) -> Unit) {
  fun push(route: OneRoute) = navigate("push", route.path)
  fun replace(route: OneRoute) = navigate("replace", route.path)
  fun back() = navigate("back", "")
}`);return i.join(`

`)+`
`}export{g as identifier,$ as routeBindings};
