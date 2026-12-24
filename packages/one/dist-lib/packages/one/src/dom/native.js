import{useImperativeHandle as H,useLayoutEffect as L,useRef as O,useState as w}from"react";import{WebView as j}from"../platform/WebView.js";import{DOMNativeBridge as T,serializeProps as N}from"./nativeBridge.js";import{DOM_PROTOCOL_VERSION as P}from"./protocol.js";import{DOMBridgeError as d,serializeError as A}from"./serialize.js";import{jsx as q}from"react/jsx-runtime";function W(t,n){return`<script>(() => {
const bootstrap = ${t}
const listeners = new Set()
let queued = []
const flush = (bridge) => { for (const raw of queued) bridge.postMessage(raw); queued = undefined }
if (window.oneWebView) queued = undefined
else Object.defineProperty(window, 'oneWebView', { configurable: true, set(bridge) {
  Object.defineProperty(window, 'oneWebView', { value: bridge, writable: true, configurable: true })
  flush(bridge)
} })
const send = (raw) => queued ? queued.push(raw) : window.oneWebView.postMessage(raw)
// a module that throws while evaluating still reaches the host
const early = (error, fallback) => {
  let failure = { name: 'Error', message: fallback }
  if (error instanceof Error) {
    failure = { name: String(error.name || 'Error'), message: String(error.message) }
    if (typeof error.code === 'string') failure.code = error.code
    if (${n} && typeof error.stack === 'string') failure.stack = error.stack
  } else if (error !== undefined) failure.message = String(error)
  send(JSON.stringify({ version: ${P}, epoch: bootstrap.epoch, type: 'error', error: failure }))
}
const onError = (event) => {
  if (event instanceof ErrorEvent) early(event.error, event.message || 'Script error')
  else if (event.target instanceof HTMLScriptElement || event.target instanceof HTMLLinkElement)
    early(undefined, 'Failed to load ' + (event.target.src || event.target.href))
}
const onRejection = (event) => early(event.reason, 'Unhandled promise rejection')
addEventListener('error', onError, true)
addEventListener('unhandledrejection', onRejection)
Object.defineProperty(globalThis, '__oneDOMReceive', {
  value: (raw) => { for (const listener of [...listeners]) listener(raw) },
})
Object.defineProperty(globalThis, '__oneDOM', { value: Object.freeze({
  bootstrap,
  postMessage(raw) {
    if (typeof raw !== 'string') throw new TypeError('One DOM messages are strings')
    send(raw)
  },
  subscribe(listener) {
    removeEventListener('error', onError, true)
    removeEventListener('unhandledrejection', onRejection)
    listeners.add(listener)
    return () => { listeners.delete(listener) }
  },
}) })
})()</script>`}function $(t,n,l){let o=W(JSON.stringify(n).replaceAll("<","\\u003c"),__DEV__)+(l?"":"<style>html,body{overflow:hidden}</style>"),a=/^<!doctype html>/i.exec(t)?.[0]??"";return a+o+t.slice(a.length)}function f(t,n,l,o){let a={entryId:t,epoch:n,...A(o,__DEV__)};l?.onError?l.onError(a):console.error("[one/dom]",a)}function J(t,n){function l({dom:o,ref:a,...S}){let p=O(null),c=O(o),s=O(null),[u,k]=w(),[m,D]=w(null),[b,M]=w(),E=N(S),y=o?.scrollEnabled??!0,v=e=>f(t,s.current?.epoch,c.current,e);L(()=>{if(c.current=o,!s.current){let e=new T(E,r=>{if(!p.current)throw new d("One DOM host is unmounted","DOM_DISPOSED");p.current.evaluate(`globalThis.__oneDOMReceive?.(${JSON.stringify(r)})`)},r=>{r.type==="document"?(D(null),M(void 0)):r.type==="handle"?D(r.methods.length?e.createHandle(r.methods):null):r.type==="size"?M(r.height):r.type==="error"&&f(t,e.epoch,c.current,Object.assign(new Error(r.error.message),r.error))},r=>f(t,e.epoch,c.current,r),__DEV__);s.current=e}s.current.commit(s.current.prepare(E))}),L(()=>{let e=s.current,r=!0,_=(i,R)=>{if(!r)return;let g=crypto.randomUUID();e.startDocument(g);let V={version:P,entryId:t,epoch:g,...e.state};k({epoch:g,html:$(i,V,y),baseUrl:R})};return"html"in n?_(n.html):fetch(n.url).then(i=>{if(!i.ok)throw new d(`One DOM page responded ${i.status}`,"DOM_LOAD_FAILED");return i.text()}).then(i=>_(i,n.url),i=>f(t,e.epoch,c.current,i)),()=>{r=!1,e.dispose()}},[y]),H(a,()=>m,[m]);let h=e=>{s.current?.dispose(),v(e)};return u?q(j,{ref:p,source:{html:u.html,baseUrl:u.baseUrl},style:{width:"100%",...o?.style,...o?.matchContents&&b!==void 0?{height:b}:void 0},onMessage:e=>{try{s.current?.receive(e)}catch(r){v(r)}},onLoadEnd:()=>c.current?.onLoad?.({entryId:t,epoch:u.epoch}),onError:e=>h(new d(e,"DOM_LOAD_FAILED")),onHttpError:e=>h(new d(`One DOM page responded ${e}`,"DOM_LOAD_FAILED")),onProcessTerminate:()=>h(new d("One DOM browser process terminated","DOM_PROCESS_TERMINATED"))},u.epoch):null}return l.displayName=`OneDOM(${t})`,l}export{J as createDOMComponent};
