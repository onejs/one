import { jsonExpression } from '@one/route-manifest/loaders'
import { recoverSkew, skewRecoveryQuery } from './skewRecovery'

export type HydrateMode = 'load' | 'paint' | 'intent'

// hold a Link tap until the router connects, and release it if boot fails. with
// deferred hydration, also hold the latest other click until hydration settles
// (webMount sends it then) and load the client on the first contentful paint or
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
  // a page that never paints content still hydrates shortly after load
  return (
    boot +
    "try{new PerformanceObserver(function(l){if(l.getEntriesByName('first-contentful-paint').length)boot()}).observe({type:'paint',buffered:true})}catch(e){}" +
    "addEventListener('load',function(){setTimeout(boot,3000)})"
  )
}
