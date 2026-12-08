import{existsSync as u}from"node:fs";import{readFile as f,writeFile as l}from"node:fs/promises";async function R(t,n,r){if(!u(t))return!1;let s=m=>(console.error(`Failed to inject route helpers into ${t}:`,m),!1),e=await f(t,"utf-8").catch(s);if(e===!1)return!1;let o;if(r==="runtime"&&!/^const\s+route\s*=/m.test(e))o=p(a(e),`const route = createRoute<'${n}'>()`);else if(r==="type"&&!/^type\s+Route\s*=/m.test(e))o=p(c(e),`type Route = RouteType<'${n}'>`);else return!1;return l(t,o,"utf-8").then(()=>!0,s)}function a(t){if(/import\s+[^'"]*createRoute[^'"]*from\s+['"]one['"]/m.test(t))return t;let n=/import\s+{([^}]*)}\s+from\s+['"]one['"]/m,r=t.match(n);if(r){let e=r[1].trim(),o=e?`${e}, createRoute`:"createRoute";return t.replace(n,`import { ${o} } from 'one'`)}let s=i(t);if(s>=0){let e=t.split(`
`);return e.splice(s+1,0,"import { createRoute } from 'one'"),e.join(`
`)}return`import { createRoute } from 'one'
`+t}function c(t){if(/import\s+type\s+[^'"]*RouteType[^'"]*from\s+['"]one['"]/m.test(t))return t;let n=/import\s+type\s+{([^}]*)}\s+from\s+['"]one['"]/m,r=t.match(n);if(r){let e=r[1].trim(),o=e?`${e}, RouteType`:"RouteType";return t.replace(n,`import type { ${o} } from 'one'`)}let s=i(t);if(s>=0){let e=t.split(`
`);return e.splice(s+1,0,"import type { RouteType } from 'one'"),e.join(`
`)}return`import type { RouteType } from 'one'
`+t}function i(t){let n=t.split(`
`),r=-1;for(let s=0;s<n.length;s++){let e=n[s].trim();if(e.startsWith("import ")||r>=0&&(e.startsWith("from ")||e==="}"))r=s;else if(r>=0&&e&&!e.startsWith("//"))break}return r}function p(t,n){let r=t.split(`
`),s=i(t);return s>=0?(r[s+1]===""?r.splice(s+2,0,n,""):r.splice(s+1,0,"",n,""),r.join(`
`)):n+`

`+t}export{R as injectRouteHelpers};
