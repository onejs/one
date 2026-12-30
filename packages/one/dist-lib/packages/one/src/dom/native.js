import{useImperativeHandle as T,useLayoutEffect as H,useRef as g,useState as m}from"react";import{WebView as V}from"../platform/WebView.js";import{focusDOMInput as j}from"../platform/webViewTypes.js";import{DOMNativeBridge as N,serializeProps as A}from"./nativeBridge.js";import{DOM_PROTOCOL_VERSION as w}from"./protocol.js";import{DOMBridgeError as d,serializeError as $}from"./serialize.js";import{jsx as z}from"react/jsx-runtime";function W(t,n){return`<script>(() => {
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
// android can keep the same activeElement while another native view owns focus.
if (${process.env.ONE_PLATFORM==="android"}) {
  const focus = HTMLElement.prototype.focus
  HTMLElement.prototype.focus = function(...args) {
    focus.apply(this, args)
    if (listeners.size && this.matches(':read-write') && this.getRootNode().activeElement === this && !document.hasFocus())
      send(JSON.stringify({ version: ${w}, epoch: bootstrap.epoch, type: 'focus' }))
  }
}
// a module that throws while evaluating still reaches the host
const early = (error, fallback) => {
  let failure = { name: 'Error', message: fallback }
  if (error instanceof Error) {
    failure = { name: String(error.name || 'Error'), message: String(error.message) }
    if (typeof error.code === 'string') failure.code = error.code
    if (${n} && typeof error.stack === 'string') failure.stack = error.stack
  } else if (error !== undefined) failure.message = String(error)
  send(JSON.stringify({ version: ${w}, epoch: bootstrap.epoch, type: 'error', error: failure }))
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
})()</script>`}function q(t,n,l){let o=W(JSON.stringify(n).replaceAll("<","\\u003c"),__DEV__)+(l?"":"<style>html,body{overflow:hidden}</style>"),c=/^<!doctype html>/i.exec(t)?.[0]??"";return c+o+t.slice(c.length)}function p(t,n,l,o){let c={entryId:t,epoch:n,...$(o,__DEV__)};l?.onError?l.onError(c):console.error("[one/dom]",c)}function x(t,n){function l({dom:o,ref:c,...P}){let f=g(null),a=g(o),s=g(null),[u,R]=m(),[D,b]=m(null),[M,E]=m(),v=A(P),y=o?.scrollEnabled??!0,_=e=>p(t,s.current?.epoch,a.current,e);H(()=>{if(a.current=o,!s.current){let e=new N(v,r=>{if(!f.current)throw new d("One DOM host is unmounted","DOM_DISPOSED");f.current.evaluate(`globalThis.__oneDOMReceive?.(${JSON.stringify(r)})`)},r=>{r.type==="document"?(b(null),E(void 0)):r.type==="handle"?b(r.methods.length?e.createHandle(r.methods):null):r.type==="size"?E(r.height):r.type==="focus"?f.current?.[j]?.():r.type==="error"&&p(t,e.epoch,a.current,Object.assign(new Error(r.error.message),r.error))},r=>p(t,e.epoch,a.current,r),__DEV__);s.current=e}s.current.commit(s.current.prepare(v))}),H(()=>{let e=s.current,r=!0,L=(i,S)=>{if(!r)return;let O=crypto.randomUUID();e.startDocument(O);let k={version:w,entryId:t,epoch:O,...e.state};R({epoch:O,html:q(i,k,y),baseUrl:S})};return"html"in n?L(n.html):fetch(n.url).then(i=>{if(!i.ok)throw new d(`One DOM page responded ${i.status}`,"DOM_LOAD_FAILED");return i.text()}).then(i=>L(i,n.url),i=>p(t,e.epoch,a.current,i)),()=>{r=!1,e.dispose()}},[y]),T(c,()=>D,[D]);let h=e=>{s.current?.dispose(),_(e)};return u?z(V,{ref:f,source:{html:u.html,baseUrl:u.baseUrl},style:{width:"100%",...o?.style,...o?.matchContents&&M!==void 0?{height:M}:void 0},onMessage:e=>{try{s.current?.receive(e)}catch(r){_(r)}},onLoadEnd:()=>a.current?.onLoad?.({entryId:t,epoch:u.epoch}),onError:e=>h(new d(e,"DOM_LOAD_FAILED")),onHttpError:e=>h(new d(`One DOM page responded ${e}`,"DOM_LOAD_FAILED")),onProcessTerminate:()=>h(new d("One DOM browser process terminated","DOM_PROCESS_TERMINATED"))},u.epoch):null}return l.displayName=`OneDOM(${t})`,l}export{x as createDOMComponent};
