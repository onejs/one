import{existsSync as u}from"node:fs";import{readFile as l,writeFile as f}from"node:fs/promises";async function d(e,n,r){if(!u(e))return!1;let s=i=>(console.error(`Failed to inject route helpers into ${e}:`,i),!1),t=await l(e,"utf-8").catch(s);if(t===!1)return!1;let o;if(r==="runtime"&&!/^const\s+route\s*=/m.test(t))o=m(a(t),`const route = createRoute<'${n}'>()`);else if(r==="type"&&!/^type\s+Route\s*=/m.test(t))o=m(c(t),`type Route = RouteType<'${n}'>`);else return!1;return f(e,o,"utf-8").then(()=>!0,s)}function a(e){if(/import\s+[^'"]*createRoute[^'"]*from\s+['"]one['"]/m.test(e))return e;let n=/import\s+{([^}]*)}\s+from\s+['"]one['"]/m,r=e.match(n);if(r){let t=r[1].trim().replace(/,$/,""),o=t?`${t}, createRoute`:"createRoute";return e.replace(n,`import { ${o} } from 'one'`)}let s=p(e);if(s>=0){let t=e.split(`
`);return t.splice(s+1,0,"import { createRoute } from 'one'"),t.join(`
`)}return`import { createRoute } from 'one'
`+e}function c(e){if(/import\s+type\s+[^'"]*RouteType[^'"]*from\s+['"]one['"]/m.test(e))return e;let n=/import\s+type\s+{([^}]*)}\s+from\s+['"]one['"]/m,r=e.match(n);if(r){let t=r[1].trim().replace(/,$/,""),o=t?`${t}, RouteType`:"RouteType";return e.replace(n,`import type { ${o} } from 'one'`)}let s=p(e);if(s>=0){let t=e.split(`
`);return t.splice(s+1,0,"import type { RouteType } from 'one'"),t.join(`
`)}return`import type { RouteType } from 'one'
`+e}function p(e){let n=e.split(`
`),r=-1,s=!1;for(let t=0;t<n.length;t++){let o=n[t].trim();if(s||o.startsWith("import ")||r>=0&&(o.startsWith("from ")||o==="}")){r=t;let i=o.replace(/\/\/.*|\/\*.*?\*\//g,"");(i.includes("{")||i.includes("}"))&&(s=i.lastIndexOf("{")>i.lastIndexOf("}"))}else if(r>=0&&o&&!o.startsWith("//"))break}return r}function m(e,n){let r=e.split(`
`),s=p(e);return s>=0?(r[s+1]===""?r.splice(s+2,0,n,""):r.splice(s+1,0,"",n,""),r.join(`
`)):n+`

`+e}export{d as injectRouteHelpers};
