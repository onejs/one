import{spawn as V}from"node:child_process";import C from"node:crypto";import u from"node:fs";import{rename as F}from"node:fs/promises";import h from"node:path";import{pipeline as W}from"node:stream/promises";import{Worker as j}from"node:worker_threads";import{errorCode as B,heldRenameCodes as Z,removeRetrying as L,removeRetryingSync as P,renameRetryingSync as T,retrying as H,storeLockOwner as D,storeLockOwnerLives as K,takeStoreLock as G}from"../../one-bundler/src/hostFiles.js";import{terminateProcessTree as X}from"./process-group.js";var Y="one-native";function ue(){return(process.env.ONE_NATIVE_ORIGIN||`https://r2.peachsim.com/${Y}`).replace(/\/$/,"")}async function I(e,r,t){u.mkdirSync(h.dirname(e),{recursive:!0});let o=`${e}.lock`;for(;;){t?.throwIfAborted();let n=D(o);if(n===void 0){if(G(o))break}else if(!K(n)){await I(o,async()=>{D(o)===n&&P(o,{force:!0})},t);continue}await new Promise(s=>setTimeout(s,250))}try{return await r()}finally{P(o,{force:!0})}}function A(e,...r){return r.includes(String(B(e)))}var $=class extends Error{status;retryable;constructor(r,t,o){super(`download failed: ${r} ${t} (${o})`),this.status=r,this.retryable=r<400||r>=500||r===408||r===429}},R=class extends Error{};function U(e,r){return t=>{if(r?.aborted)throw t;let o=t instanceof Error?t.message:String(t),n=new URL(e).host;throw new R(o.includes(n)?o:`download from ${n} failed: ${o}`,{cause:t})}}var J=3e4;async function Q(e,r={},t=J){let o=new AbortController,n=r.signal?AbortSignal.any([r.signal,o.signal]):o.signal,s=async c=>{let i=setTimeout(()=>o.abort(new R(`${new URL(e).host} sent nothing for ${t/1e3} seconds`)),t);try{return await c}finally{clearTimeout(i)}},a=await s(fetch(e,{...r,signal:n}));if(!a.body)return a;let w=a.body.getReader(),p=new ReadableStream({async pull(c){let{done:i,value:d}=await s(w.read());i?c.close():c.enqueue(d)},cancel:c=>w.cancel(c)},{highWaterMark:0});return new Response(p,a)}async function N(e,r){r?.throwIfAborted(),await new Promise((t,o)=>{let n=()=>{clearTimeout(s);let a=r?.reason;o(a instanceof Error?a:new Error("Download canceled",{cause:a}))},s=setTimeout(()=>{r?.removeEventListener("abort",n),t()},e);r?.addEventListener("abort",n,{once:!0})})}function _(e,r,t){return H(()=>(t?.throwIfAborted(),F(e,r)),o=>N(o,t),Z)}async function q(e,r,t,o,n){u.mkdirSync(h.dirname(r),{recursive:!0});let s=`${r}.partial`;for(let a=1;a<=4;a++){t?.throwIfAborted();let w,p,c=!1;try{let i=await Q(e,{signal:t,headers:o}).catch(U(e,t));if(!i.ok||!i.body)throw new $(i.status,i.statusText,e);w=i.body.getReader(),p=await u.promises.open(s,"w"),n?.started?.(s);let d=0,f=i.headers.get("content-encoding")?0:Number(i.headers.get("content-length")),m=Date.now();for(;;){await n?.pace?.(),t?.throwIfAborted();let{done:b,value:v}=await w.read().catch(U(e,t));if(b)break;let g=0;for(;g<v.byteLength;){let{bytesWritten:k}=await p.write(v,g,v.byteLength-g);g+=k}if(d+=v.byteLength,n?.wrote?.(d),n?.label&&f&&Date.now()-m>=1e4){m=Date.now();let k=S=>Math.round(S/1e6);process.stderr.write(`  ${n.label}: ${k(d)} of ${k(f)} MB downloaded
`)}}if(await p.close(),p=void 0,f&&d!==f)throw new Error(`incomplete download (${d}/${f} bytes): ${e}`);c=!0,await _(s,r,t);return}catch(i){if(p&&await p.close().catch(()=>{}),w&&!c&&await w.cancel().catch(()=>{}),await L(s,{force:!0}),c||t?.aborted)throw i;let d=i instanceof Error?i.message:String(i);if(/\bproxy\b.*403|proxy refused to open a tunnel|host is not on the allow\s*list/i.test(d)||i instanceof $&&!i.retryable||a===4)throw i;let b=i instanceof $?1e3*3**(a-1):250*a;await N(b,t)}}}async function me({url:e,destPath:r,sha256:t,label:o,signal:n}){await O(r,t,n)||await I(r,async()=>{if(await O(r,t,n))return;let s=`${r}.${C.randomUUID()}.download`;try{await q(e,s,n);let a=await z(s,"sha256","hex",n);if(a!==t)throw new Error(`sha256 mismatch for ${o}: expected ${t}, actual ${a}`);await _(s,r,n)}finally{await L(s,{force:!0})}},n)}async function O(e,r,t){return u.existsSync(e)&&await z(e,"sha256","hex",t)===r}async function z(e,r,t,o){let n=C.createHash(r);return await W(u.createReadStream(e),n,{signal:o}),n.digest(t)}async function ge(e){let{destDir:r,installedMarker:t,signal:o}=e,n=u.existsSync(h.join(r,t));await I(r,async()=>{if(!e.repair?.intact?.()){if(!n&&u.existsSync(h.join(r,t))){await e.verify?.(r);return}await ee(e,n)}},o)}async function ee(e,r){let{url:t,headers:o,digest:n,destDir:s,installedMarker:a,label:w,localPath:p,signal:c}=e;c?.throwIfAborted();let i=h.dirname(s),d=`.installing-${h.basename(s)}-`;for(let l of u.readdirSync(i))l.startsWith(d)&&l.length===d.length+6&&await L(h.join(i,l),{recursive:!0,force:!0});let f=u.mkdtempSync(h.join(i,d)),m=p??h.join(f,"archive"),{pathname:b}=new URL(t),v=e.extractZip!==void 0||b.endsWith(".zip"),g=[],k={started(l){g.at(-1)?.stop();let y=ne(l,{directory:u.mkdtempSync(h.join(f,"tree-")),zstd:b.endsWith(".tar.zst"),stripComponents:e.stripComponents??0});y.done.catch(()=>{}),g.push(y)},wrote:l=>g.at(-1)?.wrote(l),pace:e.pace,label:w},S=()=>{for(let l of g)l.stop()};c?.addEventListener("abort",S,{once:!0});try{for(let y=1;;y++){p||await q(t,m,c,o,v?{pace:e.pace,label:w}:k);let x=await z(m,n.algorithm,n.encoding,c);if(x===n.value)break;if(p||y>=2)throw new Error(`${n.algorithm} mismatch for ${w}: expected ${n.value}, actual ${x}`)}let l;if(v)l=u.mkdtempSync(h.join(f,"tree-")),await(e.extractZip??te)(m,l,c);else{p&&k.started(m);let y=g.at(-1);y.wrote(u.statSync(m).size,!0),await y.done.catch(x=>{throw c?.throwIfAborted(),x}),l=y.directory}if(await e.prepare?.(l),c?.throwIfAborted(),!u.existsSync(h.join(l,a)))throw new Error(`extracted tarball for ${w} is missing ${a}`);await e.verify?.(l),c?.throwIfAborted();try{T(l,s)}catch(y){if(!A(y,"ENOTEMPTY","EEXIST"))throw y;if(!r&&u.existsSync(h.join(s,a))){await e.verify?.(s);return}let{repair:x}=e;if(x&&(x.intact?.()||x.exchange(l)!==!1))return;let M=`${l}-replaced`;try{T(s,M)}catch(E){if(!A(E,"ENOENT"))throw E}try{T(l,s)}catch(E){if(!A(E,"ENOTEMPTY","EEXIST")||!u.existsSync(h.join(s,a)))throw E;await e.verify?.(s)}finally{P(M,{recursive:!0,force:!0})}}}finally{c?.removeEventListener("abort",S),await Promise.all(g.map(l=>l.stop())),P(f,{recursive:!0,force:!0})}}function te(e,r,t){return oe("ditto",["-x","-k",e,r],t)}var re=`
const { spawn } = require('node:child_process')
const fs = require('node:fs')
const { Readable } = require('node:stream')
const { pipeline } = require('node:stream/promises')
const { promisify } = require('node:util')
const { parentPort, workerData } = require('node:worker_threads')
const zlib = require('node:zlib')
const { fd, zstd, directory, stripComponents } = workerData
let written = 0
let complete = false
let wake = () => {}
parentPort.on('message', (grown) => {
  written = grown.written
  complete = grown.complete
  wake()
})
const read = promisify(fs.read)
async function* contents() {
  for (let at = 0; ; ) {
    if (at < written) {
      const chunk = Buffer.allocUnsafe(Math.min(written - at, 1 << 20))
      const { bytesRead } = await read(fd, chunk, 0, chunk.length, at)
      if (!bytesRead) throw new Error('the archive is shorter than its download')
      at += bytesRead
      yield chunk.subarray(0, bytesRead)
    } else if (complete) return
    else await new Promise((resolve) => (wake = resolve))
  }
}
// tar run as root restores each file's owner, which many containers refuse
const args = [zstd ? '-xf' : '-xzf', '-', '--no-same-owner']
if (stripComponents > 0) args.push('--strip-components=' + stripComponents)
// consume archive padding before closing the decoder's pipe
if (zstd) args.unshift('--ignore-zeros')
const tar = spawn('tar', args, { cwd: directory, stdio: ['pipe', 'ignore', 'pipe'], windowsHide: true })
let said = ''
tar.stderr.on('data', (chunk) => {
  said = (said + chunk).slice(-2000)
})
// not every system tar reads zstd (macOS bsdtar does not), and archives packed
// with a long-distance window need the decoder's window raised to match.
const decoder = zstd && zlib.createZstdDecompress({
  params: { [zlib.constants.ZSTD_d_windowLogMax]: 30 },
})
const fed = pipeline([Readable.from(contents()), decoder, tar.stdin].filter(Boolean)).then(
  () => {},
  (error) => error.message,
)
tar.on('error', (error) => parentPort.postMessage({ failure: error.message }))
tar.on('close', async (code, endedBy) => {
  const failure = code === 0 && zstd ? await fed : undefined
  parentPort.postMessage({ closed: { code, endedBy, said, failure } })
})
parentPort.postMessage({ pid: tar.pid })
`;function ne(e,r){let t=u.openSync(e,"r"),o=new j(re,{eval:!0,execArgv:[],workerData:{fd:t,...r}}),n,s=!1,a=()=>{if(n!==void 0)try{process.kill(n,"SIGKILL")}catch{n=void 0}},w=new Promise((i,d)=>{o.on("message",f=>{f.pid!==void 0&&(n=f.pid,s&&a());let{closed:m}=f;if(f.failure&&d(new Error(f.failure)),!m)return;n=void 0;let{code:b,endedBy:v,said:g,failure:k}=m;if(g&&process.stderr.write(g),b===0&&!k)i();else if(b===0)d(new Error(k));else{let S=v?`was stopped by ${v}`:`exited with code ${b}`,l=g.trim().split(/\r?\n/)[0];d(Object.assign(new Error(`tar ${S}${l?`: ${l}`:""}`),{cmd:"tar",status:b,signal:v}))}}),o.on("error",d),o.on("exit",()=>d(new Error(`unpacking ${e} ended early`)))}),c=w.then(()=>{},()=>{}).then(async()=>{await o.terminate(),u.closeSync(t)});return{directory:r.directory,wrote:(i,d=!1)=>o.postMessage({written:i,complete:d}),done:w,stop:()=>(s=!0,a(),c)}}async function oe(e,r,t){t?.throwIfAborted();let o=V(e,r,{stdio:["ignore","inherit","pipe"],detached:process.platform!=="win32",windowsHide:!0}),n="";o.stderr?.on("data",w=>{process.stderr.write(w),n=(n+w.toString()).slice(-2e3)});let s,a=()=>{s??=X(o),s.catch(()=>{})};try{await new Promise((w,p)=>{let c;o.on("error",i=>{c=i}),o.on("close",(i,d)=>{if(t?.aborted){let f=t.reason;p(f instanceof Error?f:new Error("Extraction canceled",{cause:f}))}else if(c)p(c);else if(i===0)w();else{let f=d?`was stopped by ${d}`:`exited with code ${i}`,m=n.trim().split(/\r?\n/)[0];p(Object.assign(new Error(`${e} ${f}${m?`: ${m}`:""}`),{cmd:e,status:i,signal:d}))}}),t?.addEventListener("abort",a,{once:!0}),t?.aborted&&a()})}finally{t?.removeEventListener("abort",a),await s}}export{R as DownloadConnectionError,$ as DownloadHttpError,z as digestFile,q as downloadToFile,me as downloadVerifiedFile,Q as fetchUnlessStalled,O as hasVerifiedFile,ge as installVerifiedTarball,A as isErrnoCode,ue as nativeReleaseOrigin,Y as nativeReleasePrefix,I as withRuntimeInstallLock};
