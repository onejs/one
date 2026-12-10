function y(s){let r=[""];for(let n of s.split("/").filter(Boolean))r=r.flatMap(i=>n.startsWith("(")&&n.endsWith(")")?[i,`${i}/${n}`]:[`${i}/${n}`]);return r.map(n=>n||"/")}function g(s){return"`"+s.replaceAll("\\","\\\\").replaceAll("`","\\x60").replaceAll("${","\\${")+"`"}function f(s){let r=[...s].sort();return r.length<2?` ${r[0]??"never"}`:`
        | `+r.join(`
        | `)}function h(s,r){let n=new Map,i=[];for(let t of r){if(t.kind!=="param"&&t.kind!=="catchAll")continue;let p=t.kind==="catchAll"?`...${t.name}`:t.name,u=t.optional?`[[${p}]]`:`[${p}]`;n.set(u,t.kind==="catchAll"?"${string}":"${OneRouter.SingleRoutePart<T>}");let e=t.kind==="catchAll"?"string[]":"string";i.push(`${JSON.stringify(t.name)}${t.optional?"?":""}: ${e}`)}let l=s.split("/").slice(1),c=[""];for(let t of l){let p=n.get(t)??g(t).slice(1,-1);c=c.flatMap(u=>t.startsWith("[[")&&n.has(t)?[u,`${u}/${p}`]:[`${u}/${p}`])}return{patterns:c.map(t=>"`"+(t||"/")+"`"),properties:i}}function R(s,r){let n=new Set,i=new Set,l=new Map,c=new Map,t=[...s.pages,...s.layouts];for(let e of t){if("slot"in e&&e.slot||e.segments.some(o=>o.kind==="notFound"))continue;let a="layouts"in e&&r?.(e.file,e.layouts.map(o=>o.file));for(let o of y(e.pattern)){a&&a.length&&!c.has(o)&&c.set(o,a);let{patterns:m,properties:d}=h(o,e.segments);if(d.length){for(let $ of m)i.add($);l.set(o,`{ ${d.join("; ")} }`)}else n.add(g(o))}}let p=e=>[...c].sort(([a],[o])=>a.localeCompare(o)).map(([a,o])=>`        ${JSON.stringify(a)}: ${o.map(m=>`OneRouter.${e}<${m}>`).join(" & ")}`).join(`
`),u=[...l].sort(([e],[a])=>e.localeCompare(a)).map(([e,a])=>`        ${JSON.stringify(e)}: RouteInfo<${a}, ${JSON.stringify(e)}>`).join(`
`);return`// deno-lint-ignore-file
/* eslint-disable */
// biome-ignore: needed import
import type { OneRouter } from 'one'

declare module 'one' {
  export namespace OneRouter {
    export interface __routes<T extends string = string> extends Record<string, unknown> {
      StaticRoutes:${f(n)}
      DynamicRoutes:${f(i)}
      DynamicRouteTemplate:${f(new Set([...l.keys()].map(g)))}
      IsTyped: true${c.size?`
      SearchParamTypes: {
${p("SearchParamsOf")}
      }
      SearchParamOutputs: {
${p("SearchOutputOf")}
      }`:""}${l.size?`
      RouteTypes: {
${u}
      }`:""}
    }
  }
}${l.size?`

type RouteInfo<Params extends object, Path extends string> = {
  Params: Params
  LoaderProps: import('one').LoaderProps<Params, OneRouter.LoaderSearchParams<Path>>
}`:""}`}function S(s){return`
type OneConfigAppMeta<T> = T extends { app: { meta: infer Meta extends object } }
  ? Meta
  : {}

declare module 'one' {
  interface AppMeta extends OneConfigAppMeta<typeof import(${JSON.stringify(s)})['default']> {}
}
`}export{S as appMetaDeclaration,R as routeDeclarations};
