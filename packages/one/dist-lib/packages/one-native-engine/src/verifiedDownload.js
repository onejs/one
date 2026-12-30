import{spawn as _}from"node:child_process";import D from"node:crypto";import m from"node:fs";import{rename as F}from"node:fs/promises";import g from"node:path";import{pipeline as V}from"node:stream/promises";import{Worker as W}from"node:worker_threads";import{heldRenameCodes as j,removeRetrying as L,removeRetryingSync as P,renameRetryingSync as T,retrying as Z,storeLockOwner as U,storeLockOwnerLives as B,takeStoreLock as H}from"../../one-bundler/src/hostFiles.js";import{terminateProcessTree as K}from"./process-group.js";var G="one-native";function pe(){return(process.env.ONE_NATIVE_ORIGIN||`https://r2.peachsim.com/${G}`).replace(/\/$/,"")}async function I(e,r,t){m.mkdirSync(g.dirname(e),{recursive:!0});let o=`${e}.lock`;for(;;){t?.throwIfAborted();let n=U(o);if(n===void 0){if(H(o))break}else if(!B(n)){await I(o,async()=>{U(o)===n&&P(o,{force:!0})},t);continue}await new Promise(s=>setTimeout(s,250))}try{return await r()}finally{P(o,{force:!0})}}function A(e,...r){return e instanceof Error&&"code"in e&&r.includes(String(e.code))}var E=class extends Error{status;retryable;constructor(r,t,o){super(`download failed: ${r} ${t} (${o})`),this.status=r,this.retryable=r<400||r>=500||r===408||r===429}},R=class extends Error{};function M(e,r){return t=>{if(r?.aborted)throw t;let o=t instanceof Error?t.message:String(t),n=new URL(e).host;throw new R(o.includes(n)?o:`download from ${n} failed: ${o}`,{cause:t})}}var X=3e4;async function Y(e,r={},t=X){let o=new AbortController,n=r.signal?AbortSignal.any([r.signal,o.signal]):o.signal,s=async c=>{let i=setTimeout(()=>o.abort(new R(`${new URL(e).host} sent nothing for ${t/1e3} seconds`)),t);try{return await c}finally{clearTimeout(i)}},a=await s(fetch(e,{...r,signal:n}));if(!a.body)return a;let w=a.body.getReader(),u=new ReadableStream({async pull(c){let{done:i,value:l}=await s(w.read());i?c.close():c.enqueue(l)},cancel:c=>w.cancel(c)},{highWaterMark:0});return new Response(u,a)}async function O(e,r){r?.throwIfAborted(),await new Promise((t,o)=>{let n=()=>{clearTimeout(s);let a=r?.reason;o(a instanceof Error?a:new Error("Download canceled",{cause:a}))},s=setTimeout(()=>{r?.removeEventListener("abort",n),t()},e);r?.addEventListener("abort",n,{once:!0})})}function C(e,r,t){return Z(()=>(t?.throwIfAborted(),F(e,r)),o=>O(o,t),j)}async function q(e,r,t,o,n){m.mkdirSync(g.dirname(r),{recursive:!0});let s=`${r}.partial`;for(let a=1;a<=4;a++){t?.throwIfAborted();let w,u,c=!1;try{let i=await Y(e,{signal:t,headers:o}).catch(M(e,t));if(!i.ok||!i.body)throw new E(i.status,i.statusText,e);w=i.body.getReader(),u=await m.promises.open(s,"w"),n?.started?.(s);let l=0;for(;;){await n?.pace?.(),t?.throwIfAborted();let{done:f,value:p}=await w.read().catch(M(e,t));if(f)break;let h=0;for(;h<p.byteLength;){let{bytesWritten:v}=await u.write(p,h,p.byteLength-h);h+=v}l+=p.byteLength,n?.wrote?.(l)}if(await u.close(),u=void 0,!i.headers.get("content-encoding")){let f=i.headers.get("content-length"),p=f?Number(f):Number.NaN;if(Number.isFinite(p)&&p>0&&l!==p)throw new Error(`incomplete download (${l}/${p} bytes): ${e}`)}c=!0,await C(s,r,t);return}catch(i){if(u&&await u.close().catch(()=>{}),w&&!c&&await w.cancel().catch(()=>{}),await L(s,{force:!0}),c||t?.aborted)throw i;let l=i instanceof Error?i.message:String(i);if(/\bproxy\b.*403|proxy refused to open a tunnel|host is not on the allow\s*list/i.test(l)||i instanceof E&&!i.retryable||a===4)throw i;let h=i instanceof E?1e3*3**(a-1):250*a;await O(h,t)}}}async function we({url:e,destPath:r,sha256:t,label:o,signal:n}){await N(r,t,n)||await I(r,async()=>{if(await N(r,t,n))return;let s=`${r}.${D.randomUUID()}.download`;try{await q(e,s,n);let a=await z(s,"sha256","hex",n);if(a!==t)throw new Error(`sha256 mismatch for ${o}: expected ${t}, actual ${a}`);await C(s,r,n)}finally{await L(s,{force:!0})}},n)}async function N(e,r,t){return m.existsSync(e)&&await z(e,"sha256","hex",t)===r}async function z(e,r,t,o){let n=D.createHash(r);return await V(m.createReadStream(e),n,{signal:o}),n.digest(t)}async function ue(e){let{destDir:r,installedMarker:t,signal:o}=e,n=m.existsSync(g.join(r,t));await I(r,async()=>{if(!e.repair?.intact()){if(!n&&m.existsSync(g.join(r,t))){await e.verify?.(r);return}await J(e,n)}},o)}async function J(e,r){let{url:t,headers:o,digest:n,destDir:s,installedMarker:a,label:w,localPath:u,signal:c}=e;c?.throwIfAborted();let i=g.dirname(s),l=`.installing-${g.basename(s)}-`;for(let d of m.readdirSync(i))d.startsWith(l)&&d.length===l.length+6&&await L(g.join(i,d),{recursive:!0,force:!0});let f=m.mkdtempSync(g.join(i,l)),p=u??g.join(f,"archive"),{pathname:h}=new URL(t),v=e.extractZip!==void 0||h.endsWith(".zip"),b=[],x={started(d){b.at(-1)?.stop();let y=te(d,{directory:m.mkdtempSync(g.join(f,"tree-")),zstd:h.endsWith(".tar.zst"),stripComponents:e.stripComponents??0});y.done.catch(()=>{}),b.push(y)},wrote:d=>b.at(-1)?.wrote(d),pace:e.pace},$=()=>{for(let d of b)d.stop()};c?.addEventListener("abort",$,{once:!0});try{for(let y=1;;y++){u||await q(t,p,c,o,v?{pace:e.pace}:x);let k=await z(p,n.algorithm,n.encoding,c);if(k===n.value)break;if(u||y>=2)throw new Error(`${n.algorithm} mismatch for ${w}: expected ${n.value}, actual ${k}`)}let d;if(v)d=m.mkdtempSync(g.join(f,"tree-")),await(e.extractZip??Q)(p,d,c);else{u&&x.started(p);let y=b.at(-1);y.wrote(m.statSync(p).size,!0),await y.done.catch(k=>{throw c?.throwIfAborted(),k}),d=y.directory}if(await e.prepare?.(d),c?.throwIfAborted(),!m.existsSync(g.join(d,a)))throw new Error(`extracted tarball for ${w} is missing ${a}`);await e.verify?.(d),c?.throwIfAborted();try{T(d,s)}catch(y){if(!A(y,"ENOTEMPTY","EEXIST"))throw y;if(!r&&m.existsSync(g.join(s,a))){await e.verify?.(s);return}if(e.repair){e.repair.intact()||e.repair.exchange(d);return}let k=`${d}-replaced`;try{T(s,k)}catch(S){if(!A(S,"ENOENT"))throw S}try{T(d,s)}catch(S){if(!A(S,"ENOTEMPTY","EEXIST")||!m.existsSync(g.join(s,a)))throw S;await e.verify?.(s)}finally{P(k,{recursive:!0,force:!0})}}}finally{c?.removeEventListener("abort",$),await Promise.all(b.map(d=>d.stop())),P(f,{recursive:!0,force:!0})}}function Q(e,r,t){return re("ditto",["-x","-k",e,r],t)}var ee=`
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
`;function te(e,r){let t=m.openSync(e,"r"),o=new W(ee,{eval:!0,execArgv:[],workerData:{fd:t,...r}}),n,s=!1,a=()=>{if(n!==void 0)try{process.kill(n,"SIGKILL")}catch{n=void 0}},w=new Promise((i,l)=>{o.on("message",f=>{f.pid!==void 0&&(n=f.pid,s&&a());let{closed:p}=f;if(f.failure&&l(new Error(f.failure)),!p)return;n=void 0;let{code:h,endedBy:v,said:b,failure:x}=p;if(b&&process.stderr.write(b),h===0&&!x)i();else if(h===0)l(new Error(x));else{let $=v?`was stopped by ${v}`:`exited with code ${h}`,d=b.trim().split(/\r?\n/)[0];l(Object.assign(new Error(`tar ${$}${d?`: ${d}`:""}`),{cmd:"tar",status:h,signal:v}))}}),o.on("error",l),o.on("exit",()=>l(new Error(`unpacking ${e} ended early`)))}),c=w.then(()=>{},()=>{}).then(async()=>{await o.terminate(),m.closeSync(t)});return{directory:r.directory,wrote:(i,l=!1)=>o.postMessage({written:i,complete:l}),done:w,stop:()=>(s=!0,a(),c)}}async function re(e,r,t){t?.throwIfAborted();let o=_(e,r,{stdio:["ignore","inherit","pipe"],detached:process.platform!=="win32",windowsHide:!0}),n="";o.stderr?.on("data",w=>{process.stderr.write(w),n=(n+w.toString()).slice(-2e3)});let s,a=()=>{s??=K(o),s.catch(()=>{})};try{await new Promise((w,u)=>{let c;o.on("error",i=>{c=i}),o.on("close",(i,l)=>{if(t?.aborted){let f=t.reason;u(f instanceof Error?f:new Error("Extraction canceled",{cause:f}))}else if(c)u(c);else if(i===0)w();else{let f=l?`was stopped by ${l}`:`exited with code ${i}`,p=n.trim().split(/\r?\n/)[0];u(Object.assign(new Error(`${e} ${f}${p?`: ${p}`:""}`),{cmd:e,status:i,signal:l}))}}),t?.addEventListener("abort",a,{once:!0}),t?.aborted&&a()})}finally{t?.removeEventListener("abort",a),await s}}export{R as DownloadConnectionError,E as DownloadHttpError,z as digestFile,q as downloadToFile,we as downloadVerifiedFile,Y as fetchUnlessStalled,N as hasVerifiedFile,ue as installVerifiedTarball,A as isErrnoCode,pe as nativeReleaseOrigin,G as nativeReleasePrefix,I as withRuntimeInstallLock};
