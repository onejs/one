import { jsonExpression } from '@one/route-manifest/loaders'
import { recoverSkew, skewRecoveryQuery } from './skewRecovery'

export type HydrateMode = 'load' | 'paint' | 'intent'

// hold a Link tap until the router connects, and release it if boot fails. with
// deferred hydration, also hold the latest other click until hydration settles
// (webMount sends it then) and load the client once the page has painted or on
// the first sign of input.
export function earlyLinkTaps(
  reloadOnMissingAssets: boolean,
  deferred?: { mode: Exclude<HydrateMode, 'load'>; preloads: string[]; entry: string },
) {
  const reload = reloadOnMissingAssets
    ? `if(missing&&(${recoverSkew.toString()})(q,a&&a.href))return;`
    : ''
  const stylesheet = reloadOnMissingAssets ? "||t.rel==='stylesheet'" : ''
  // a click before react exists is held whole. after, react stops one on content
  // it has not hydrated, which the root container (webMount's __oneRootReady) shows
  // to a listener added after react's; holding cancels what the click would do
  // natively, such as toggling a popover, so it acts only when sent again
  const hold = deferred
    ? "addEventListener('click',function(e){var c=e.target,r=globalThis.__oneRootReady;" +
      'if(!e.isTrusted||failed||globalThis.__oneHydrated)return;delete globalThis.__onePendingClick;' +
      "if(!c||!c.closest||c.closest('a[href],input,textarea,select,label,[contenteditable]'))return;" +
      'function hold(){e.preventDefault();globalThis.__onePendingClick=e}' +
      'if(!r){hold();e.stopPropagation();return}' +
      "r.addEventListener('click',function(x){if(x===e&&e.cancelBubble)hold()},{capture:true,once:true})},true);"
    : ''
  return (
    `(function(){var failed,q=${JSON.stringify(skewRecoveryQuery)};` +
    'function release(missing){if(globalThis.__oneFollowLink)return;failed=1;' +
    'var a=globalThis.__onePendingLink;delete globalThis.__onePendingLink;' +
    'delete globalThis.__onePendingClick;' +
    reload +
    "if(a){try{var t=new URL(a.href,location.href);if(t.protocol==='http:'||t.protocol==='https:')location.assign(t)}catch(e){}}}" +
    "addEventListener('error',function(e){var t=e.target;if(t===window)release();" +
    `else if(t.tagName==='SCRIPT'||t.rel==='modulepreload'${stylesheet})release(1)},true);` +
    "addEventListener('unhandledrejection',function(){release()});" +
    hold +
    "addEventListener('click',function(e){" +
    "var a=e.target&&e.target.closest&&e.target.closest('a[data-one-link]');" +
    'if(failed||!a||e.defaultPrevented||e.button||e.metaKey||e.ctrlKey||e.shiftKey||e.altKey||' +
    "a.hasAttribute('download')||(a.target&&a.target!=='_self'))return;" +
    'e.preventDefault();var go=globalThis.__oneFollowLink;' +
    'if(go)go(a);else globalThis.__onePendingLink=a});' +
    'if(location.search.includes(q)){var u=new URL(location.href);' +
    "u.search=u.search.slice(1).split('&').filter(function(p){return !p.startsWith(q)}).join('&');" +
    "history.replaceState(history.state,'',u)}" +
    (deferred ? deferredBoot(deferred) : '') +
    // leave the head as the app rendered it: react hydrates head scripts in order
    ';document.currentScript.remove()})()'
  )
}

function deferredBoot({
  mode,
  preloads,
  entry,
}: NonNullable<Parameters<typeof earlyLinkTaps>[1]>) {
  const boot =
    'var booted;function boot(){if(booted)return;booted=1;var d=document;' +
    `${jsonExpression(preloads, true)}.forEach(function(u){var l=d.createElement('link');l.rel='modulepreload';l.href=u;d.head.append(l)});` +
    `var s=d.createElement('script');s.type='module';s.src=${jsonExpression(entry, true)};d.head.append(s)}` +
    "['pointerdown','touchstart','keydown','focusin','wheel','pointermove'].forEach(function(t){addEventListener(t,boot,{once:true,passive:true,capture:true})});"
  if (mode === 'intent') return boot
  // start once the document is parsed and its largest content has painted, so
  // the client's chunks neither compete with that paint nor wait on iframes or
  // offscreen subresources that delay the load event. an in-view image that
  // outweighs the last largest-contentful-paint entry is still loading or has
  // yet to paint: wait for it to load, then at most a second for its entry.
  return (
    boot +
    "var lcp='largest-contentful-paint',o,last,ready,fallback,seen=new WeakSet();" +
    'function pending(){var w=innerWidth,h=innerHeight,s=last?last.size:0,m=document.images,wait=0;' +
    'for(var i=0;i<m.length;i++){var g=m[i],n=g.naturalWidth,r;if((g.complete&&!n)||(last&&g===last.element))continue;' +
    'r=g.getBoundingClientRect();' +
    'var area=Math.max(0,Math.min(r.right,w)-Math.max(r.left,0))*Math.max(0,Math.min(r.bottom,h)-Math.max(r.top,0));' +
    'if(!g.complete){var unsized=(!r.width||!r.height)&&g.getClientRects().length&&r.right>=0&&r.left<w&&r.bottom>=0&&r.top<h;' +
    "if(unsized||area>s){if(!seen.has(g)){seen.add(g);g.addEventListener('load',settle,{once:true});g.addEventListener('error',settle,{once:true})}return 2}continue}" +
    'if(area*Math.min(1,n*g.naturalHeight/(r.width*r.height||1))>s)wait=1}return wait}' +
    'function settle(){if(booted)return;if(o){var e=o.takeRecords();if(e.length)last=e[e.length-1]}if(!ready)return;' +
    'var p=pending();if(p===2)return;if(!o||(last&&!p))return boot();if(!fallback)fallback=setTimeout(boot,1000)}' +
    'try{if(PerformanceObserver.supportedEntryTypes.indexOf(lcp)>=0){' +
    'o=new PerformanceObserver(function(l){var e=l.getEntries();last=e[e.length-1];settle()});' +
    'o.observe({type:lcp,buffered:true})}}catch(e){}' +
    'function onReady(){ready=1;settle()}' +
    "if(document.readyState==='loading')addEventListener('DOMContentLoaded',onReady,{once:true});else onReady();" +
    "addEventListener('load',function(){ready=1;settle();if(!fallback)fallback=setTimeout(boot,1000)})"
  )
}
