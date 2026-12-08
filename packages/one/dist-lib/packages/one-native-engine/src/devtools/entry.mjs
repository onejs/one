function n(){return{on(e,o){window.addEventListener("__one:hot",t=>{t.detail.event===e&&o(t.detail.data)})},send(e,o){window.dispatchEvent(new CustomEvent("__one:hot-send",{detail:{event:e,data:o}}))}}}var u=n("/__one_route_hmr");u.on("one:route-update",e=>{window.__oneRouteCache&&(e?.file?window.__oneRouteCache.clearFile(e.file):window.__oneRouteCache.clear()),window.dispatchEvent(new CustomEvent("one-hmr-update"))});var p=n("/__one_route_error"),a="one-route-error-overlay";function h(e){document.querySelector(a)?.remove();let o=document.createElement(a);o.style.cssText="position:fixed;inset:0;z-index:2147483647";let t=o.attachShadow({mode:"open"});t.innerHTML=`
    <style>
      .backdrop {
        position: fixed; inset: 0; overflow: auto;
        background: rgba(0,0,0,.66); backdrop-filter: blur(2px);
        font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
      }
      .panel {
        margin: 8vh auto; max-width: 900px; width: calc(100% - 48px);
        background: #18181b; color: #fafafa; border: 1px solid #f87171;
        border-radius: 10px; padding: 22px 24px; box-shadow: 0 24px 60px rgba(0,0,0,.5);
      }
      h1 { margin: 0 0 4px; font-size: 15px; color: #f87171; letter-spacing: .01em; }
      .id { margin: 0 0 14px; font-size: 13px; color: #a1a1aa; word-break: break-all; }
      .msg {
        margin: 0 0 14px; padding: 12px 14px; background: #0c0c0e; border-radius: 6px;
        font-size: 13px; line-height: 1.55; white-space: pre-wrap; word-break: break-word;
      }
      .why { margin: 0 0 16px; font-size: 12.5px; line-height: 1.6; color: #d4d4d8; }
      pre {
        margin: 0; padding: 12px 14px; background: #0c0c0e; border-radius: 6px;
        font-size: 11.5px; line-height: 1.5; color: #a1a1aa;
        white-space: pre-wrap; word-break: break-word; max-height: 34vh; overflow: auto;
      }
      button {
        position: absolute; top: 14px; right: 16px; background: none; border: 0;
        color: #a1a1aa; font-size: 20px; line-height: 1; cursor: pointer; padding: 4px 8px;
      }
      button:hover { color: #fafafa; }
      .wrap { position: relative; }
    </style>
    <div class="backdrop">
      <div class="panel wrap">
        <button title="dismiss">&times;</button>
        <h1>Route failed to load</h1>
        <p class="id"></p>
        <p class="msg"></p>
        <p class="why">
          The router rendered an empty component in its place, so nothing inside this
          route mounted \u2014 including any providers it wraps. Fix the import above and
          this overlay will clear on reload.
        </p>
        <pre></pre>
      </div>
    </div>
  `,t.querySelector(".id").textContent=e?.id||"unknown route",t.querySelector(".msg").textContent=e?.message||"unknown error";let r=t.querySelector("pre");e?.stack?r.textContent=e.stack:r.remove(),t.querySelector("button").addEventListener("click",l),document.documentElement.appendChild(o);let d=0,c=new MutationObserver(()=>{o.isConnected||d>=3||(d++,document.documentElement.appendChild(o))});c.observe(document.documentElement,{childList:!0}),setTimeout(()=>c.disconnect(),1e4)}var s="one:last-route-error";function l(){try{sessionStorage.removeItem(s)}catch{}document.querySelector(a)?.remove()}function i(e){try{h(e)}catch(o){console.error("[one] could not render the route error overlay:",o)}}window.__oneReportRouteLoadError=e=>{p.send("one:route-error",e);try{sessionStorage.setItem(s,JSON.stringify(e))}catch{}i(e)};p.on("vite:afterUpdate",l);try{let e=sessionStorage.getItem(s);e&&(document.body?i(JSON.parse(e)):document.addEventListener("DOMContentLoaded",()=>i(JSON.parse(e)),{once:!0}))}catch{}var w=n("/__one_loader_hmr");w.on("one:loader-data-update",async e=>{if(e?.routePaths&&window.__oneRefetchLoader){let o=window.location.pathname.replace(/\/$/,"")||"/";for(let t of e.routePaths)if(t===o)try{await window.__oneRefetchLoader(t)}catch(r){console.error("[one] Error refetching loader:",r)}}});var m=n("/__clear_ssr_css");m.on("vite:beforeUpdate",()=>{document.querySelectorAll("[data-ssr-css]").forEach(e=>{e.disabled=!0})});window.$RefreshReg$=()=>{};window.$RefreshSig$=()=>e=>e;
