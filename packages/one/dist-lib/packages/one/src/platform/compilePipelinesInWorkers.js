import{isWebKit as B}from"./webkit.js";import{wgslFor as v}from"./wgslFor.js";var D=`
let ready
const make = async (requiredFeatures) =>
  (await navigator.gpu.requestAdapter()).requestDevice({ requiredFeatures })
onmessage = async ({ data }) => {
  if (data.requiredFeatures) {
    ready = make(data.requiredFeatures)
    await ready
    return postMessage('ready')
  }
  try {
    const device = await ready
    const modules = data.modules.map((code) => device.createShaderModule({ code }))
    const descriptor = data.descriptor
    for (const stage of ['vertex', 'fragment', 'compute'])
      if (descriptor[stage]) descriptor[stage].module = modules[descriptor[stage].module]
    descriptor.layout =
      data.layouts === 'auto'
        ? 'auto'
        : device.createPipelineLayout({
            bindGroupLayouts: data.layouts.map((l) => l && device.createBindGroupLayout(l)),
          })
    await device[data.kind](descriptor)
  } catch {}
  postMessage(data.id)
}
`,x=new WeakSet,z=()=>B()?32:8;function K(a){if(!B()||x.has(a))return;x.add(a);let g=new WeakMap,P=new WeakMap,w=new WeakMap,L=new WeakMap,u=new Map,p=new Map,c=[],y=[],W=0,m,k=!1,b=()=>{for(let{worker:e}of c)e.terminate();c=[],y=[],p.clear();for(let e of u.values())e();u.clear()},G=e=>{clearTimeout(m),m=setTimeout(b,e)},M=e=>{let t=y.shift();e.busy=!!t,t&&e.worker.postMessage(t)},U=()=>{let e=URL.createObjectURL(new Blob([D],{type:"text/javascript"}));c=Array.from({length:Math.min(8,navigator.hardwareConcurrency)},()=>{let t={worker:new Worker(e),ready:!1,busy:!1};return t.worker.onmessage=({data:o})=>{if(M(t),o==="ready")return void(t.ready=!0);u.get(o)?.(),u.delete(o),u.size||G(3e3)},t.worker.onerror=()=>{k=!0,b()},t.worker.postMessage({requiredFeatures:[...a.features]}),t}),URL.revokeObjectURL(e),G(3e4)},q=e=>new Promise(t=>{if(k||(c.length||U(),!c.some(n=>n.ready)))return t();clearTimeout(m);let o=W++;u.set(o,t),y.push({...e,id:o});let r=c.find(n=>n.ready&&!n.busy);r&&M(r)});U();let{createBindGroupLayout:T,createPipelineLayout:h,createShaderModule:R}=a;a.createBindGroupLayout=e=>{let t=T.call(a,e);return g.set(t,{entries:[...e.entries]}),t},a.createPipelineLayout=e=>{let t=[...e.bindGroupLayouts],o=h.call(a,{...e,bindGroupLayouts:t});return P.set(o,t.map(r=>r??null)),o},a.createShaderModule=e=>{let t=R.call(a,e);return L.set(t,e.code),t};let f=e=>{let t=L.get(e.module);if(t===void 0||!e.entryPoint)return{stage:e,code:void 0};let o=[e.entryPoint,...Object.keys(e.constants??{})],r=v(t,o),n=p.get(r);return n||p.set(r,n=R.call(a,{code:r})),{stage:{...e,module:n},code:r}},j=(e,t)=>{let o=P.get(e);if(!o)return;let r=o.map((i,C)=>t.some(O=>O.includes(`@group(${C})`))?i:null),n=r.map(i=>i?g.get(i):null);if(!n.every(i=>i!==void 0))return;let s=w.get(e);s||w.set(e,s=new Map);let l=r.map(Boolean).join(),d=s.get(l);return d||(d=h.call(a,{bindGroupLayouts:r}),s.set(l,d)),{layout:d,plain:n}},A=async(e,t,o,r)=>{let n=[],s={...r};for(let[d,i]of Object.entries(o))if(i){if(i.code===void 0)return t;s[d]={...i.stage,module:n.push(i.code)-1}}let l=t==="auto"?{layout:t,plain:t}:j(t,n);return l?(await q({kind:e,layouts:l.plain,modules:n,descriptor:s}),l.layout):t},{createRenderPipelineAsync:F,createComputePipelineAsync:S}=a;a.createRenderPipelineAsync=async e=>{let{layout:t,vertex:o,fragment:r,...n}=e,s={vertex:f(o),fragment:r&&f(r)};return F.call(a,{...n,layout:await A("createRenderPipelineAsync",t,s,n),vertex:s.vertex.stage,fragment:s.fragment?.stage})},a.createComputePipelineAsync=async e=>{let{layout:t,compute:o,...r}=e,n=f(o);return S.call(a,{...r,layout:await A("createComputePipelineAsync",t,{compute:n},r),compute:n.stage})}}export{K as compilePipelinesInWorkers,z as pipelinesInFlight};
