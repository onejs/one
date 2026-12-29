import{projectRouteKey as L}from"../../one-route-manifest/src/manifest.js";import{environmentAliases as Q}from"./environmentAliases.js";import{frameworkModule as s}from"./frameworkFiles.js";import{isAbsolute as V,relative as X,resolve as n}from"./hostPaths.js";import{resolvePath as M}from"./resolvePath.js";import{createRouteDiscovery as Y}from"./routeDiscovery.js";import{resolveStageRuntime as Z,stageRuntimeDirectory as ee}from"./webStage.js";function te(e,o=s("packages/one-v3/src/router/web")){let c=V(o)||o.startsWith(".")?n(e,o):o;return M(c,e)}var re="globalThis.__ONE_BUN_ROUTES__";function A({segments:e,...o}){return JSON.stringify(o)}async function me(e){let{routerRoot:o,directory:c}=e.projectRoutes,h=Y(e),N=e.development?void 0:h(),u=()=>N??h(),R=!e.headlessRuntime&&!e.renderer&&e.oneOptions.web?.renderer!=="canvas"?N?.renderPaths:void 0,w=e.oneOptions.devtools,k=e.development&&typeof w=="object"?w.plugins??[]:[],x=k.length?Q(e.root,e.oneOptions.alias):void 0,C=k.flatMap(r=>{let a=r.startsWith(".")?n(e.root,r):r;try{let l=x?.resolve?.(a,n(e.root,"index.html"),{name:"client",consumer:"client",mode:"development",platform:"web"},"import");return l?.kind==="virtual"?(console.warn(`[one] Devtools plugin "${r}" resolved to a virtual module`),[]):[[r,l?.path??M(a,e.root)]]}catch{return console.warn(`[one] Could not resolve devtools plugin "${r}"`),[]}}),m=e.development?"client":"c",J=te(e.root,e.renderer),T=e.renderer?`import {createApp} from ${JSON.stringify(J)};`:`import {mountManifestApp as createApp} from ${JSON.stringify(s("packages/one-v3/src/router/webMount"))};`,g=e.oneOptions.setupFile,b=typeof g=="string"?g:g?.client,p=b&&n(e.root,b),D=s("packages/one-route-manifest/src/manifest"),E={name:"one:client-entry",resolve(r){if(r===`virtual:${m}`)return{kind:"virtual",id:m}},load:{filter:new RegExp(`^${m}$`),run(){let{renderPaths:r,info:a,commands:l}=u(),{layouts:d,pages:K,document:B}=a.manifest,F=new Map(d.map(({file:t},i)=>[t,i])),I=K.map(({layouts:t,middlewares:i,...S})=>{let $=t.map(({file:v})=>`layouts[${F.get(v)}]`).join(",");return`${A(S).slice(0,-1)},layouts:[${$}],middlewares:[]}`}),f=`import {parseRoutePattern} from ${JSON.stringify(D)};
const withSegments=(route)=>{route.segments=parseRoutePattern(route.pattern);return route;};
const layouts=[${d.map(A).join(",")}].map(withSegments);
const manifest={pages:[${I.join(",")}].map(withSegments),api:[],layouts,middleware:[],document:${JSON.stringify(B)}};`,y=r.map(t=>`${JSON.stringify(e.headlessRuntime||e.renderer||e.oneOptions.web?.renderer==="canvas"?L(o,t):t)}:()=>import(${JSON.stringify(n(c,t))})`).join(","),P=p?`()=>import(${JSON.stringify(p)})`:"undefined";if(e.headlessRuntime){let t=s("packages/one-v3/src/testing/headlessPage");return{loader:"js",contents:`import {headlessPage} from ${JSON.stringify(t)};
import {mountHeadless} from ${JSON.stringify(e.headlessRuntime)};
const routes={${y}};
${f}
const routerRoot=${JSON.stringify(o)};
export const mount=(host,styles)=>headlessPage(mountHeadless,{routes,manifest,routerRoot},${P},host,styles);`}}if(e.oneOptions.web?.renderer==="canvas"){if(a.manifest.pages.some(({mode:O,layouts:z})=>O!=="spa"||z.some(({mode:W})=>W==="ssr"||W==="ssg")))throw new Error("The canvas renderer requires SPA page routes.");let t=Z(n(e.root,ee),e.development),i=O=>"/"+X(e.root,O)+"?url&no-inline",S=s("packages/one-v3/src/stage/webWorkerApp"),$=s("packages/one-v3/src/stage/webPage"),v=e.registerWorker(n(e.root,"one.stage"),`
import stage from ${JSON.stringify(t.worker)};
import wasm from ${JSON.stringify(i(t.wasm))};
import font from ${JSON.stringify(i(t.font))};
import {stageWebApp} from ${JSON.stringify(S)};
const routerRoot=${JSON.stringify(o)};
${f}
const routes={${y}};
stage.runStage(()=>stageWebApp({routes,manifest,routerRoot}),{wasm,fonts:[{src:font}]});`);return{loader:"js",contents:`import {startStagePage} from ${JSON.stringify($)}; startStagePage(${JSON.stringify(v)});`}}let H=!e.renderer&&e.flags?.warmStart!==void 0?`import {getWarmState} from ${JSON.stringify(s("packages/one-v3/src/router/warmState"))};getWarmState();`:"",_=!e.renderer&&d.length>0,j=l&&n(c,l),U=C.map(([t,i])=>`import(${JSON.stringify(i)}).then(module=>{(globalThis.__oneDevtoolsPlugins??=[]).push(module.default??module)}).catch(error=>console.error('[One DevTools] Failed to load plugin '+${JSON.stringify(t)},error));`).join(`
`),q=e.development||e.renderer?JSON.stringify(e.cacheKey):"globalThis.__one_server_context__?.cacheKey",G=e.development?"":`import {loadClientStyles} from ${JSON.stringify(s("packages/one-bundler/src/clientStyles"))};
const routeStyles=${re};
const initialCss=globalThis.__one_server_context__?.css?.flatMap(path=>routeStyles?.includes[path]??[path]);
const loadRouteStyles=(path,park)=>loadClientStyles(routeStyles?.files[path],initialCss,park);`;return{loader:"js",contents:`${T}
${H}
${_?`import {seedInitialBackStack as seedBackStack} from ${JSON.stringify(s("packages/one-v3/src/router/initialRoute"))};`:""}
${G}
${U}
const routerRoot=${JSON.stringify(o)};
const routes=${R?"routeStyles.modules":"{"+y+"}"};
${f}
createApp({routes,manifest,routerRoot,${_?"seedBackStack,":""}flags:${JSON.stringify(e.flags)},linking:${JSON.stringify(e.oneOptions.router?.linking)},cacheKey:${q},development:${e.development},getSetupPromise:${P}${j?`,commands:()=>import(${JSON.stringify(j)})`:""}${e.development?"":",loadRouteStyles"}});`}}}};return{id:m,plugin:E,renderer:J,setupModule:p,pageEntries:R,manifest:()=>u().info.manifest,signature(){let{info:r,commands:a}=u();return JSON.stringify([r.manifest,a])}}}export{re as clientRoutesGlobal,me as createWebEntry,te as resolveWebRenderer};
