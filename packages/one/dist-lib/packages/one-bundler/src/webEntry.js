import{isAbsolute as U,relative as q,resolve as n,sep as G}from"node:path";import{projectRouteKey as L}from"../../one-route-manifest/src/manifest.js";import{environmentAliases as Y}from"./environmentAliases.js";import{frameworkModule as s}from"./frameworkFiles.js";import{resolvePath as _}from"./resolvePath.js";import{createRouteDiscovery as z}from"./routeDiscovery.js";import{resolveStageRuntime as Q,stageRuntimeDirectory as V}from"./webStage.js";function X(e,o=s("packages/one-v3/src/router/web")){let c=U(o)||o.startsWith(".")?n(e,o):o;return _(c,e)}var Z="globalThis.__ONE_BUN_ROUTE_STYLES__";function j({segments:e,...o}){return JSON.stringify(o)}async function ie(e){let{routerRoot:o,directory:c}=e.projectRoutes,u=z(e),h=e.oneOptions.devtools,N=e.development&&typeof h=="object"?h.plugins??[]:[],W=N.length?Y(e.root,e.oneOptions.alias):void 0,A=N.flatMap(r=>{let a=r.startsWith(".")?n(e.root,r):r;try{let l=W?.resolve?.(a,n(e.root,"index.html"),{name:"client",consumer:"client",mode:"development",platform:"web"},"import");return l?.kind==="virtual"?(console.warn(`[one] Devtools plugin "${r}" resolved to a virtual module`),[]):[[r,l?.path??_(a,e.root)]]}catch{return console.warn(`[one] Could not resolve devtools plugin "${r}"`),[]}}),m=e.development?"client":"c",k=X(e.root,e.renderer),M=e.renderer?`import {createApp} from ${JSON.stringify(k)};`:`import {mountManifestApp as createApp} from ${JSON.stringify(s("packages/one-v3/src/router/webMount"))};`,g=e.oneOptions.setupFile,w=typeof g=="string"?g:g?.client,p=w&&n(e.root,w),x=s("packages/one-route-manifest/src/manifest"),C={name:"one:client-entry",resolve(r){if(r===`virtual:${m}`)return{kind:"virtual",id:m}},load:{filter:new RegExp(`^${m}$`),run(){let{renderPaths:r,info:a,commands:l}=u(),{layouts:f,pages:T,document:D}=a.manifest,E=new Map(f.map(({file:t},i)=>[t,i])),B=T.map(({layouts:t,middlewares:i,...S})=>{let $=t.map(({file:v})=>`layouts[${E.get(v)}]`).join(",");return`${j(S).slice(0,-1)},layouts:[${$}],middlewares:[]}`}),d=`import {parseRoutePattern} from ${JSON.stringify(x)};
const withSegments=(route)=>{route.segments=parseRoutePattern(route.pattern);return route;};
const layouts=[${f.map(j).join(",")}].map(withSegments);
const manifest={pages:[${B.join(",")}].map(withSegments),api:[],layouts,middleware:[],document:${JSON.stringify(D)}};`,y=r.map(t=>`${JSON.stringify(e.headlessRuntime||e.renderer||e.oneOptions.web?.renderer==="canvas"?L(o,t):t)}:()=>import(${JSON.stringify(n(c,t))})`).join(","),J=p?`()=>import(${JSON.stringify(p)})`:"undefined";if(e.headlessRuntime){let t=s("packages/one-v3/src/testing/headlessPage");return{loader:"js",contents:`import {headlessPage} from ${JSON.stringify(t)};
import {mountHeadless} from ${JSON.stringify(e.headlessRuntime)};
const routes={${y}};
${d}
const routerRoot=${JSON.stringify(o)};
export const mount=(host,styles)=>headlessPage(mountHeadless,{routes,manifest,routerRoot},${J},host,styles);`}}if(e.oneOptions.web?.renderer==="canvas"){if(a.manifest.pages.some(({mode:O,layouts:H})=>O!=="spa"||H.some(({mode:P})=>P==="ssr"||P==="ssg")))throw new Error("The canvas renderer requires SPA page routes.");let t=Q(n(e.root,V),e.development),i=O=>"/"+q(e.root,O).split(G).join("/")+"?url&no-inline",S=s("packages/one-v3/src/stage/webWorkerApp"),$=s("packages/one-v3/src/stage/webPage"),v=e.registerWorker(n(e.root,"one.stage"),`
import stage from ${JSON.stringify(t.worker)};
import wasm from ${JSON.stringify(i(t.wasm))};
import font from ${JSON.stringify(i(t.font))};
import {stageWebApp} from ${JSON.stringify(S)};
const routerRoot=${JSON.stringify(o)};
${d}
const routes={${y}};
stage.runStage(()=>stageWebApp({routes,manifest,routerRoot}),{wasm,fonts:[{src:font}]});`);return{loader:"js",contents:`import {startStagePage} from ${JSON.stringify($)}; startStagePage(${JSON.stringify(v)});`}}let F=!e.renderer&&e.flags?.warmStart!==void 0?`import {getWarmState} from ${JSON.stringify(s("packages/one-v3/src/router/warmState"))};getWarmState();`:"",R=!e.renderer&&f.length>0,b=l&&n(c,l),K=A.map(([t,i])=>`import(${JSON.stringify(i)}).then(module=>{(globalThis.__oneDevtoolsPlugins??=[]).push(module.default??module)}).catch(error=>console.error('[One DevTools] Failed to load plugin '+${JSON.stringify(t)},error));`).join(`
`),I=e.development?"":`import {loadClientStyles} from ${JSON.stringify(s("packages/one-bundler/src/clientStyles"))};
const routeStyles=${Z};
const initialCss=globalThis.__one_server_context__?.css?.flatMap(path=>routeStyles?.includes[path]??[path]);
const loadRouteStyles=(path,park)=>loadClientStyles(routeStyles?.files[path],initialCss,park);`;return{loader:"js",contents:`${M}
${F}
${R?`import {seedInitialBackStack as seedBackStack} from ${JSON.stringify(s("packages/one-v3/src/router/initialRoute"))};`:""}
${I}
${K}
const routerRoot=${JSON.stringify(o)};
const routes={${y}};
${d}
createApp({routes,manifest,routerRoot,${R?"seedBackStack,":""}flags:${JSON.stringify(e.flags)},linking:${JSON.stringify(e.oneOptions.router?.linking)},cacheKey:${JSON.stringify(e.cacheKey)},development:${e.development},getSetupPromise:${J}${b?`,commands:()=>import(${JSON.stringify(b)})`:""}${e.development?"":",loadRouteStyles"}});`}}}};return{id:m,plugin:C,renderer:k,setupModule:p,manifest:()=>u().info.manifest,signature(){let{info:r,commands:a}=u();return JSON.stringify([r.manifest,a])}}}export{Z as clientStylesGlobal,ie as createWebEntry,X as resolveWebRenderer};
