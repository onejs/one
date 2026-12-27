import{spawn as _}from"node:child_process";import D from"node:crypto";import m from"node:fs";import{rename as F}from"node:fs/promises";import g from"node:path";import{pipeline as V}from"node:stream/promises";import{Worker as W}from"node:worker_threads";import{heldRenameCodes as j,removeRetrying as L,removeRetryingSync as P,renameRetryingSync as T,retrying as B,storeLockOwner as U,storeLockOwnerLives as Z,takeStoreLock as H}from"../../one-bundler/src/hostFiles.js";import{terminateProcessTree as K}from"./process-group.js";var G="one-native";function we(){return(process.env.ONE_NATIVE_ORIGIN||`https://r2.peachsim.com/${G}`).replace(/\/$/,"")}async function I(t,r,e){m.mkdirSync(g.dirname(t),{recursive:!0});let o=`${t}.lock`;for(;;){e?.throwIfAborted();let n=U(o);if(n===void 0){if(H(o))break}else if(!Z(n)){await I(o,async()=>{U(o)===n&&P(o,{force:!0})},e);continue}await new Promise(s=>setTimeout(s,250))}try{return await r()}finally{P(o,{force:!0})}}function A(t,...r){return t instanceof Error&&"code"in t&&r.includes(String(t.code))}var E=class extends Error{status;retryable;constructor(r,e,o){super(`download failed: ${r} ${e} (${o})`),this.status=r,this.retryable=r<400||r>=500||r===408||r===429}},R=class extends Error{};function M(t,r){return e=>{if(r?.aborted)throw e;let o=e instanceof Error?e.message:String(e),n=new URL(t).host;throw new R(o.includes(n)?o:`download from ${n} failed: ${o}`,{cause:e})}}var X=3e4;async function Y(t,r={},e=X){let o=new AbortController,n=r.signal?AbortSignal.any([r.signal,o.signal]):o.signal,s=async c=>{let i=setTimeout(()=>o.abort(new R(`${new URL(t).host} sent nothing for ${e/1e3} seconds`)),e);try{return await c}finally{clearTimeout(i)}},a=await s(fetch(t,{...r,signal:n}));if(!a.body)return a;let p=a.body.getReader(),u=new ReadableStream({async pull(c){let{done:i,value:d}=await s(p.read());i?c.close():c.enqueue(d)},cancel:c=>p.cancel(c)},{highWaterMark:0});return new Response(u,a)}async function O(t,r){r?.throwIfAborted(),await new Promise((e,o)=>{let n=()=>{clearTimeout(s);let a=r?.reason;o(a instanceof Error?a:new Error("Download canceled",{cause:a}))},s=setTimeout(()=>{r?.removeEventListener("abort",n),e()},t);r?.addEventListener("abort",n,{once:!0})})}function C(t,r,e){return B(()=>(e?.throwIfAborted(),F(t,r)),o=>O(o,e),j)}async function q(t,r,e,o,n){m.mkdirSync(g.dirname(r),{recursive:!0});let s=`${r}.partial`;for(let a=1;a<=4;a++){e?.throwIfAborted();let p,u,c=!1;try{let i=await Y(t,{signal:e,headers:o}).catch(M(t,e));if(!i.ok||!i.body)throw new E(i.status,i.statusText,t);p=i.body.getReader(),u=await m.promises.open(s,"w"),n?.started?.(s);let d=0;for(;;){await n?.pace?.(),e?.throwIfAborted();let{done:f,value:w}=await p.read().catch(M(t,e));if(f)break;let h=0;for(;h<w.byteLength;){let{bytesWritten:v}=await u.write(w,h,w.byteLength-h);h+=v}d+=w.byteLength,n?.wrote?.(d)}if(await u.close(),u=void 0,!i.headers.get("content-encoding")){let f=i.headers.get("content-length"),w=f?Number(f):Number.NaN;if(Number.isFinite(w)&&w>0&&d!==w)throw new Error(`incomplete download (${d}/${w} bytes): ${t}`)}c=!0,await C(s,r,e);return}catch(i){if(u&&await u.close().catch(()=>{}),p&&!c&&await p.cancel().catch(()=>{}),await L(s,{force:!0}),c||e?.aborted)throw i;let d=i instanceof Error?i.message:String(i);if(/\bproxy\b.*403|proxy refused to open a tunnel|host is not on the allow\s*list/i.test(d)||i instanceof E&&!i.retryable||a===4)throw i;let h=i instanceof E?1e3*3**(a-1):250*a;await O(h,e)}}}async function pe({url:t,destPath:r,sha256:e,label:o,signal:n}){await N(r,e,n)||await I(r,async()=>{if(await N(r,e,n))return;let s=`${r}.${D.randomUUID()}.download`;try{await q(t,s,n);let a=await z(s,"sha256","hex",n);if(a!==e)throw new Error(`sha256 mismatch for ${o}: expected ${e}, actual ${a}`);await C(s,r,n)}finally{await L(s,{force:!0})}},n)}async function N(t,r,e){return m.existsSync(t)&&await z(t,"sha256","hex",e)===r}async function z(t,r,e,o){let n=D.createHash(r);return await V(m.createReadStream(t),n,{signal:o}),n.digest(e)}async function ue(t){let{destDir:r,installedMarker:e,signal:o}=t,n=m.existsSync(g.join(r,e));await I(r,async()=>{if(!n&&m.existsSync(g.join(r,e))){await t.verify?.(r);return}await J(t,n)},o)}async function J(t,r){let{url:e,headers:o,digest:n,destDir:s,installedMarker:a,label:p,localPath:u,signal:c}=t;c?.throwIfAborted();let i=g.dirname(s),d=`.installing-${g.basename(s)}-`;for(let l of m.readdirSync(i))l.startsWith(d)&&l.length===d.length+6&&await L(g.join(i,l),{recursive:!0,force:!0});let f=m.mkdtempSync(g.join(i,d)),w=u??g.join(f,"archive"),{pathname:h}=new URL(e),v=h.endsWith(".zip"),b=[],x={started(l){b.at(-1)?.stop();let y=te(l,{directory:m.mkdtempSync(g.join(f,"tree-")),zstd:h.endsWith(".tar.zst"),stripComponents:t.stripComponents??0});y.done.catch(()=>{}),b.push(y)},wrote:l=>b.at(-1)?.wrote(l),pace:t.pace},$=()=>{for(let l of b)l.stop()};c?.addEventListener("abort",$,{once:!0});try{for(let y=1;;y++){u||await q(e,w,c,o,v?{pace:t.pace}:x);let k=await z(w,n.algorithm,n.encoding,c);if(k===n.value)break;if(u||y>=2)throw new Error(`${n.algorithm} mismatch for ${p}: expected ${n.value}, actual ${k}`)}let l;if(v)l=m.mkdtempSync(g.join(f,"tree-")),await(t.extractZip??Q)(w,l,c);else{u&&x.started(w);let y=b.at(-1);y.wrote(m.statSync(w).size,!0),await y.done.catch(k=>{throw c?.throwIfAborted(),k}),l=y.directory}if(await t.prepare?.(l),c?.throwIfAborted(),!m.existsSync(g.join(l,a)))throw new Error(`extracted tarball for ${p} is missing ${a}`);await t.verify?.(l),c?.throwIfAborted();try{T(l,s)}catch(y){if(!A(y,"ENOTEMPTY","EEXIST"))throw y;if(!r&&m.existsSync(g.join(s,a))){await t.verify?.(s);return}let k=`${l}-replaced`;try{T(s,k)}catch(S){if(!A(S,"ENOENT"))throw S}try{T(l,s)}catch(S){if(!A(S,"ENOTEMPTY","EEXIST")||!m.existsSync(g.join(s,a)))throw S;await t.verify?.(s)}finally{P(k,{recursive:!0,force:!0})}}}finally{c?.removeEventListener("abort",$),await Promise.all(b.map(l=>l.stop())),P(f,{recursive:!0,force:!0})}}function Q(t,r,e){return re("ditto",["-x","-k",t,r],e)}var ee=`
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
`;function te(t,r){let e=m.openSync(t,"r"),o=new W(ee,{eval:!0,execArgv:[],workerData:{fd:e,...r}}),n,s=!1,a=()=>{if(n!==void 0)try{process.kill(n,"SIGKILL")}catch{n=void 0}},p=new Promise((i,d)=>{o.on("message",f=>{f.pid!==void 0&&(n=f.pid,s&&a());let{closed:w}=f;if(f.failure&&d(new Error(f.failure)),!w)return;n=void 0;let{code:h,endedBy:v,said:b,failure:x}=w;if(b&&process.stderr.write(b),h===0&&!x)i();else if(h===0)d(new Error(x));else{let $=v?`was stopped by ${v}`:`exited with code ${h}`,l=b.trim().split(/\r?\n/)[0];d(Object.assign(new Error(`tar ${$}${l?`: ${l}`:""}`),{cmd:"tar",status:h,signal:v}))}}),o.on("error",d),o.on("exit",()=>d(new Error(`unpacking ${t} ended early`)))}),c=p.then(()=>{},()=>{}).then(async()=>{await o.terminate(),m.closeSync(e)});return{directory:r.directory,wrote:(i,d=!1)=>o.postMessage({written:i,complete:d}),done:p,stop:()=>(s=!0,a(),c)}}async function re(t,r,e){e?.throwIfAborted();let o=_(t,r,{stdio:["ignore","inherit","pipe"],detached:process.platform!=="win32",windowsHide:!0}),n="";o.stderr?.on("data",p=>{process.stderr.write(p),n=(n+p.toString()).slice(-2e3)});let s,a=()=>{s??=K(o),s.catch(()=>{})};try{await new Promise((p,u)=>{let c;o.on("error",i=>{c=i}),o.on("close",(i,d)=>{if(e?.aborted){let f=e.reason;u(f instanceof Error?f:new Error("Extraction canceled",{cause:f}))}else if(c)u(c);else if(i===0)p();else{let f=d?`was stopped by ${d}`:`exited with code ${i}`,w=n.trim().split(/\r?\n/)[0];u(Object.assign(new Error(`${t} ${f}${w?`: ${w}`:""}`),{cmd:t,status:i,signal:d}))}}),e?.addEventListener("abort",a,{once:!0}),e?.aborted&&a()})}finally{e?.removeEventListener("abort",a),await s}}export{R as DownloadConnectionError,E as DownloadHttpError,z as digestFile,q as downloadToFile,pe as downloadVerifiedFile,Y as fetchUnlessStalled,N as hasVerifiedFile,ue as installVerifiedTarball,A as isErrnoCode,we as nativeReleaseOrigin,G as nativeReleasePrefix,I as withRuntimeInstallLock};
