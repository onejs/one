import{spawn as D}from"node:child_process";import U from"node:crypto";import c from"node:fs";import h from"node:path";import{pipeline as F}from"node:stream/promises";import{Worker as q}from"node:worker_threads";import{removeRetryingSync as L,renameRetryingSync as R}from"../../one-bundler/src/hostFiles.js";import{terminateProcessTree as C}from"./process-group.js";var _="one-native";function oe(){return(process.env.ONE_NATIVE_ORIGIN||`https://r2.peachsim.com/${_}`).replace(/\/$/,"")}async function A(e,t,r){c.mkdirSync(h.dirname(e),{recursive:!0});let o=`${e}.lock`;for(;;){r?.throwIfAborted();try{c.writeFileSync(o,String(process.pid),{flag:"wx"});break}catch(n){if(!E(n,"EEXIST"))throw n;z(o)?await A(o,async()=>{z(o)&&c.rmSync(o,{force:!0})},r):await new Promise(i=>setTimeout(i,250))}}try{return await t()}finally{c.rmSync(o,{force:!0})}}function z(e){try{return process.kill(Number(c.readFileSync(e,"utf8")),0),!1}catch(t){return!E(t,"EPERM","ENOENT")}}function E(e,...t){return e instanceof Error&&"code"in e&&t.includes(String(e.code))}var P=class extends Error{status;retryable;constructor(t,r,o){super(`download failed: ${t} ${r} (${o})`),this.status=t,this.retryable=t<400||t>=500||t===408||t===429}},T=class extends Error{};function N(e,t){return r=>{if(t?.aborted)throw r;let o=r instanceof Error?r.message:String(r),n=new URL(e).host;throw new T(o.includes(n)?o:`download from ${n} failed: ${o}`,{cause:r})}}var V=3e4;async function W(e,t={},r=V){let o=new AbortController,n=t.signal?AbortSignal.any([t.signal,o.signal]):o.signal,i=async d=>{let s=setTimeout(()=>o.abort(new T(`${new URL(e).host} sent nothing for ${r/1e3} seconds`)),r);try{return await d}finally{clearTimeout(s)}},a=await i(fetch(e,{...t,signal:n}));if(!a.body)return a;let w=a.body.getReader(),m=new ReadableStream({async pull(d){let{done:s,value:l}=await i(w.read());s?d.close():d.enqueue(l)},cancel:d=>w.cancel(d)},{highWaterMark:0});return new Response(m,a)}async function j(e,t){t?.throwIfAborted(),await new Promise((r,o)=>{let n=()=>{clearTimeout(i);let a=t?.reason;o(a instanceof Error?a:new Error("Download canceled",{cause:a}))},i=setTimeout(()=>{t?.removeEventListener("abort",n),r()},e);t?.addEventListener("abort",n,{once:!0})})}async function O(e,t,r,o,n){c.mkdirSync(h.dirname(t),{recursive:!0});let i=`${t}.partial`;for(let a=1;a<=4;a++){r?.throwIfAborted();let w,m,d=!1;try{let s=await W(e,{signal:r,headers:o}).catch(N(e,r));if(!s.ok||!s.body)throw new P(s.status,s.statusText,e);w=s.body.getReader(),m=await c.promises.open(i,"w"),n?.started?.(i);let l=0;for(;;){await n?.pace?.(),r?.throwIfAborted();let{done:u,value:p}=await w.read().catch(N(e,r));if(u)break;let y=0;for(;y<p.byteLength;){let{bytesWritten:v}=await m.write(p,y,p.byteLength-y);y+=v}l+=p.byteLength,n?.wrote?.(l)}if(await m.close(),m=void 0,!s.headers.get("content-encoding")){let u=s.headers.get("content-length"),p=u?Number(u):Number.NaN;if(Number.isFinite(p)&&p>0&&l!==p)throw new Error(`incomplete download (${l}/${p} bytes): ${e}`)}r?.throwIfAborted(),c.renameSync(i,t),d=!0;return}catch(s){m&&await m.close().catch(()=>{}),w&&!d&&await w.cancel().catch(()=>{});try{c.unlinkSync(i)}catch{}let l=s instanceof Error?s.message:String(s),p=/\bproxy\b.*403|proxy refused to open a tunnel|host is not on the allow\s*list/i.test(l)||s instanceof P&&!s.retryable;if(r?.aborted||p||a===4)throw s;await j(250*a,r)}}}async function ie({url:e,destPath:t,sha256:r,label:o,signal:n}){await M(t,r,n)||await A(t,async()=>{if(await M(t,r,n))return;let i=`${t}.${U.randomUUID()}.download`;try{await O(e,i,n);let a=await I(i,"sha256","hex",n);if(a!==r)throw new Error(`sha256 mismatch for ${o}: expected ${r}, actual ${a}`);c.renameSync(i,t)}finally{c.rmSync(i,{force:!0})}},n)}async function M(e,t,r){return c.existsSync(e)&&await I(e,"sha256","hex",r)===t}async function I(e,t,r,o){let n=U.createHash(t);return await F(c.createReadStream(e),n,{signal:o}),n.digest(r)}async function se(e){let{destDir:t,installedMarker:r,signal:o}=e,n=c.existsSync(h.join(t,r));await A(t,async()=>{if(!n&&c.existsSync(h.join(t,r))){await e.verify?.(t);return}await B(e,n)},o)}async function B(e,t){let{url:r,headers:o,digest:n,destDir:i,installedMarker:a,label:w,localPath:m,signal:d}=e;d?.throwIfAborted();let s=h.dirname(i),l=`.installing-${h.basename(i)}-`;for(let f of c.readdirSync(s))f.startsWith(l)&&f.length===l.length+6&&c.rmSync(h.join(s,f),{recursive:!0,force:!0,maxRetries:3});let u=c.mkdtempSync(h.join(s,l)),p=m??h.join(u,"archive"),{pathname:y}=new URL(r),v=y.endsWith(".zip"),b=[],k={started(f){b.at(-1)?.stop();let g=H(f,{directory:c.mkdtempSync(h.join(u,"tree-")),zstd:y.endsWith(".tar.zst"),stripComponents:e.stripComponents??0});g.done.catch(()=>{}),b.push(g)},wrote:f=>b.at(-1)?.wrote(f),pace:e.pace},$=()=>{for(let f of b)f.stop()};d?.addEventListener("abort",$,{once:!0});try{for(let g=1;;g++){m||await O(r,p,d,o,v?{pace:e.pace}:k);let S=await I(p,n.algorithm,n.encoding,d);if(S===n.value)break;if(m||g>=2)throw new Error(`${n.algorithm} mismatch for ${w}: expected ${n.value}, actual ${S}`)}let f;if(v)f=c.mkdtempSync(h.join(u,"tree-")),await(e.extractZip??Z)(p,f,d);else{m&&k.started(p);let g=b.at(-1);g.wrote(c.statSync(p).size,!0),await g.done.catch(S=>{throw d?.throwIfAborted(),S}),f=g.directory}if(await e.prepare?.(f),d?.throwIfAborted(),!c.existsSync(h.join(f,a)))throw new Error(`extracted tarball for ${w} is missing ${a}`);await e.verify?.(f),d?.throwIfAborted();try{R(f,i)}catch(g){if(!E(g,"ENOTEMPTY","EEXIST"))throw g;if(!t&&c.existsSync(h.join(i,a))){await e.verify?.(i);return}let S=`${f}-replaced`;try{R(i,S)}catch(x){if(!E(x,"ENOENT"))throw x}try{R(f,i)}catch(x){if(!E(x,"ENOTEMPTY","EEXIST")||!c.existsSync(h.join(i,a)))throw x;await e.verify?.(i)}finally{L(S,{recursive:!0,force:!0})}}}finally{d?.removeEventListener("abort",$),await Promise.all(b.map(f=>f.stop())),L(u,{recursive:!0,force:!0})}}function Z(e,t,r){return K("ditto",["-x","-k",e,t],r)}var G=`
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
`;function H(e,t){let r=c.openSync(e,"r"),o=new q(G,{eval:!0,execArgv:[],workerData:{fd:r,...t}}),n,i=!1,a=()=>{if(n!==void 0)try{process.kill(n,"SIGKILL")}catch{n=void 0}},w=new Promise((s,l)=>{o.on("message",u=>{u.pid!==void 0&&(n=u.pid,i&&a());let{closed:p}=u;if(u.failure&&l(new Error(u.failure)),!p)return;n=void 0;let{code:y,endedBy:v,said:b,failure:k}=p;if(b&&process.stderr.write(b),y===0&&!k)s();else if(y===0)l(new Error(k));else{let $=v?`was stopped by ${v}`:`exited with code ${y}`,f=b.trim().split(`
`)[0];l(Object.assign(new Error(`tar ${$}${f?`: ${f}`:""}`),{cmd:"tar",status:y,signal:v}))}}),o.on("error",l),o.on("exit",()=>l(new Error(`unpacking ${e} ended early`)))}),d=w.then(()=>{},()=>{}).then(async()=>{await o.terminate(),c.closeSync(r)});return{directory:t.directory,wrote:(s,l=!1)=>o.postMessage({written:s,complete:l}),done:w,stop:()=>(i=!0,a(),d)}}async function K(e,t,r){r?.throwIfAborted();let o=D(e,t,{stdio:["ignore","inherit","pipe"],detached:process.platform!=="win32",windowsHide:!0}),n="";o.stderr?.on("data",w=>{process.stderr.write(w),n=(n+w.toString()).slice(-2e3)});let i,a=()=>{i??=C(o),i.catch(()=>{})};try{await new Promise((w,m)=>{let d;o.on("error",s=>{d=s}),o.on("close",(s,l)=>{if(r?.aborted){let u=r.reason;m(u instanceof Error?u:new Error("Extraction canceled",{cause:u}))}else if(d)m(d);else if(s===0)w();else{let u=l?`was stopped by ${l}`:`exited with code ${s}`,p=n.trim().split(/\r?\n/)[0];m(Object.assign(new Error(`${e} ${u}${p?`: ${p}`:""}`),{cmd:e,status:s,signal:l}))}}),r?.addEventListener("abort",a,{once:!0}),r?.aborted&&a()})}finally{r?.removeEventListener("abort",a),await i}}export{T as DownloadConnectionError,P as DownloadHttpError,I as digestFile,O as downloadToFile,ie as downloadVerifiedFile,W as fetchUnlessStalled,M as hasVerifiedFile,se as installVerifiedTarball,E as isErrnoCode,oe as nativeReleaseOrigin,_ as nativeReleasePrefix,A as withRuntimeInstallLock};
