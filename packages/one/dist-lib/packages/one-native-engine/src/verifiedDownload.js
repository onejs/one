import{spawn as D}from"node:child_process";import N from"node:crypto";import w from"node:fs";import g from"node:path";import{pipeline as q}from"node:stream/promises";import{Worker as C}from"node:worker_threads";import{removeRetryingSync as P,renameRetryingSync as T,storeLockOwner as z,storeLockOwnerLives as _,takeStoreLock as F}from"../../one-bundler/src/hostFiles.js";import{terminateProcessTree as V}from"./process-group.js";var W="one-native";function se(){return(process.env.ONE_NATIVE_ORIGIN||`https://r2.peachsim.com/${W}`).replace(/\/$/,"")}async function L(e,r,t){w.mkdirSync(g.dirname(e),{recursive:!0});let o=`${e}.lock`;for(;;){t?.throwIfAborted();let n=z(o);if(n===void 0){if(F(o))break}else if(!_(n)){await L(o,async()=>{z(o)===n&&P(o,{force:!0})},t);continue}await new Promise(i=>setTimeout(i,250))}try{return await r()}finally{P(o,{force:!0})}}function A(e,...r){return e instanceof Error&&"code"in e&&r.includes(String(e.code))}var E=class extends Error{status;retryable;constructor(r,t,o){super(`download failed: ${r} ${t} (${o})`),this.status=r,this.retryable=r<400||r>=500||r===408||r===429}},R=class extends Error{};function U(e,r){return t=>{if(r?.aborted)throw t;let o=t instanceof Error?t.message:String(t),n=new URL(e).host;throw new R(o.includes(n)?o:`download from ${n} failed: ${o}`,{cause:t})}}var j=3e4;async function B(e,r={},t=j){let o=new AbortController,n=r.signal?AbortSignal.any([r.signal,o.signal]):o.signal,i=async c=>{let s=setTimeout(()=>o.abort(new R(`${new URL(e).host} sent nothing for ${t/1e3} seconds`)),t);try{return await c}finally{clearTimeout(s)}},a=await i(fetch(e,{...r,signal:n}));if(!a.body)return a;let u=a.body.getReader(),m=new ReadableStream({async pull(c){let{done:s,value:d}=await i(u.read());s?c.close():c.enqueue(d)},cancel:c=>u.cancel(c)},{highWaterMark:0});return new Response(m,a)}async function Z(e,r){r?.throwIfAborted(),await new Promise((t,o)=>{let n=()=>{clearTimeout(i);let a=r?.reason;o(a instanceof Error?a:new Error("Download canceled",{cause:a}))},i=setTimeout(()=>{r?.removeEventListener("abort",n),t()},e);r?.addEventListener("abort",n,{once:!0})})}async function O(e,r,t,o,n){w.mkdirSync(g.dirname(r),{recursive:!0});let i=`${r}.partial`;for(let a=1;a<=4;a++){t?.throwIfAborted();let u,m,c=!1;try{let s=await B(e,{signal:t,headers:o}).catch(U(e,t));if(!s.ok||!s.body)throw new E(s.status,s.statusText,e);u=s.body.getReader(),m=await w.promises.open(i,"w"),n?.started?.(i);let d=0;for(;;){await n?.pace?.(),t?.throwIfAborted();let{done:p,value:f}=await u.read().catch(U(e,t));if(p)break;let h=0;for(;h<f.byteLength;){let{bytesWritten:v}=await m.write(f,h,f.byteLength-h);h+=v}d+=f.byteLength,n?.wrote?.(d)}if(await m.close(),m=void 0,!s.headers.get("content-encoding")){let p=s.headers.get("content-length"),f=p?Number(p):Number.NaN;if(Number.isFinite(f)&&f>0&&d!==f)throw new Error(`incomplete download (${d}/${f} bytes): ${e}`)}t?.throwIfAborted(),w.renameSync(i,r),c=!0;return}catch(s){m&&await m.close().catch(()=>{}),u&&!c&&await u.cancel().catch(()=>{});try{w.unlinkSync(i)}catch{}let d=s instanceof Error?s.message:String(s),f=/\bproxy\b.*403|proxy refused to open a tunnel|host is not on the allow\s*list/i.test(d)||s instanceof E&&!s.retryable;if(t?.aborted||f||a===4)throw s;let h=s instanceof E?1e3*3**(a-1):250*a;await Z(h,t)}}}async function ae({url:e,destPath:r,sha256:t,label:o,signal:n}){await M(r,t,n)||await L(r,async()=>{if(await M(r,t,n))return;let i=`${r}.${N.randomUUID()}.download`;try{await O(e,i,n);let a=await I(i,"sha256","hex",n);if(a!==t)throw new Error(`sha256 mismatch for ${o}: expected ${t}, actual ${a}`);w.renameSync(i,r)}finally{w.rmSync(i,{force:!0})}},n)}async function M(e,r,t){return w.existsSync(e)&&await I(e,"sha256","hex",t)===r}async function I(e,r,t,o){let n=N.createHash(r);return await q(w.createReadStream(e),n,{signal:o}),n.digest(t)}async function ce(e){let{destDir:r,installedMarker:t,signal:o}=e,n=w.existsSync(g.join(r,t));await L(r,async()=>{if(!n&&w.existsSync(g.join(r,t))){await e.verify?.(r);return}await H(e,n)},o)}async function H(e,r){let{url:t,headers:o,digest:n,destDir:i,installedMarker:a,label:u,localPath:m,signal:c}=e;c?.throwIfAborted();let s=g.dirname(i),d=`.installing-${g.basename(i)}-`;for(let l of w.readdirSync(s))l.startsWith(d)&&l.length===d.length+6&&w.rmSync(g.join(s,l),{recursive:!0,force:!0,maxRetries:3});let p=w.mkdtempSync(g.join(s,d)),f=m??g.join(p,"archive"),{pathname:h}=new URL(t),v=h.endsWith(".zip"),b=[],S={started(l){b.at(-1)?.stop();let y=X(l,{directory:w.mkdtempSync(g.join(p,"tree-")),zstd:h.endsWith(".tar.zst"),stripComponents:e.stripComponents??0});y.done.catch(()=>{}),b.push(y)},wrote:l=>b.at(-1)?.wrote(l),pace:e.pace},$=()=>{for(let l of b)l.stop()};c?.addEventListener("abort",$,{once:!0});try{for(let y=1;;y++){m||await O(t,f,c,o,v?{pace:e.pace}:S);let k=await I(f,n.algorithm,n.encoding,c);if(k===n.value)break;if(m||y>=2)throw new Error(`${n.algorithm} mismatch for ${u}: expected ${n.value}, actual ${k}`)}let l;if(v)l=w.mkdtempSync(g.join(p,"tree-")),await(e.extractZip??K)(f,l,c);else{m&&S.started(f);let y=b.at(-1);y.wrote(w.statSync(f).size,!0),await y.done.catch(k=>{throw c?.throwIfAborted(),k}),l=y.directory}if(await e.prepare?.(l),c?.throwIfAborted(),!w.existsSync(g.join(l,a)))throw new Error(`extracted tarball for ${u} is missing ${a}`);await e.verify?.(l),c?.throwIfAborted();try{T(l,i)}catch(y){if(!A(y,"ENOTEMPTY","EEXIST"))throw y;if(!r&&w.existsSync(g.join(i,a))){await e.verify?.(i);return}let k=`${l}-replaced`;try{T(i,k)}catch(x){if(!A(x,"ENOENT"))throw x}try{T(l,i)}catch(x){if(!A(x,"ENOTEMPTY","EEXIST")||!w.existsSync(g.join(i,a)))throw x;await e.verify?.(i)}finally{P(k,{recursive:!0,force:!0})}}}finally{c?.removeEventListener("abort",$),await Promise.all(b.map(l=>l.stop())),P(p,{recursive:!0,force:!0})}}function K(e,r,t){return Y("ditto",["-x","-k",e,r],t)}var G=`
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
`;function X(e,r){let t=w.openSync(e,"r"),o=new C(G,{eval:!0,execArgv:[],workerData:{fd:t,...r}}),n,i=!1,a=()=>{if(n!==void 0)try{process.kill(n,"SIGKILL")}catch{n=void 0}},u=new Promise((s,d)=>{o.on("message",p=>{p.pid!==void 0&&(n=p.pid,i&&a());let{closed:f}=p;if(p.failure&&d(new Error(p.failure)),!f)return;n=void 0;let{code:h,endedBy:v,said:b,failure:S}=f;if(b&&process.stderr.write(b),h===0&&!S)s();else if(h===0)d(new Error(S));else{let $=v?`was stopped by ${v}`:`exited with code ${h}`,l=b.trim().split(`
`)[0];d(Object.assign(new Error(`tar ${$}${l?`: ${l}`:""}`),{cmd:"tar",status:h,signal:v}))}}),o.on("error",d),o.on("exit",()=>d(new Error(`unpacking ${e} ended early`)))}),c=u.then(()=>{},()=>{}).then(async()=>{await o.terminate(),w.closeSync(t)});return{directory:r.directory,wrote:(s,d=!1)=>o.postMessage({written:s,complete:d}),done:u,stop:()=>(i=!0,a(),c)}}async function Y(e,r,t){t?.throwIfAborted();let o=D(e,r,{stdio:["ignore","inherit","pipe"],detached:process.platform!=="win32",windowsHide:!0}),n="";o.stderr?.on("data",u=>{process.stderr.write(u),n=(n+u.toString()).slice(-2e3)});let i,a=()=>{i??=V(o),i.catch(()=>{})};try{await new Promise((u,m)=>{let c;o.on("error",s=>{c=s}),o.on("close",(s,d)=>{if(t?.aborted){let p=t.reason;m(p instanceof Error?p:new Error("Extraction canceled",{cause:p}))}else if(c)m(c);else if(s===0)u();else{let p=d?`was stopped by ${d}`:`exited with code ${s}`,f=n.trim().split(/\r?\n/)[0];m(Object.assign(new Error(`${e} ${p}${f?`: ${f}`:""}`),{cmd:e,status:s,signal:d}))}}),t?.addEventListener("abort",a,{once:!0}),t?.aborted&&a()})}finally{t?.removeEventListener("abort",a),await i}}export{R as DownloadConnectionError,E as DownloadHttpError,I as digestFile,O as downloadToFile,ae as downloadVerifiedFile,B as fetchUnlessStalled,M as hasVerifiedFile,ce as installVerifiedTarball,A as isErrnoCode,se as nativeReleaseOrigin,W as nativeReleasePrefix,L as withRuntimeInstallLock};
