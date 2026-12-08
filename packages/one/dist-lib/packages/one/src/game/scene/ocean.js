import{lengths as j,resolution as e,spans as B}from"./oceanSurface.js";var _=7,y=[{span:B[0],peak:12.3,low:.24,high:4.6,height:.31},{span:B[1],peak:1.9,low:2.8,high:26,height:.042}],h=y.length*e*e,z=9.81;function R(){let u=new Float32Array(h*2),i=1829,p=()=>((i=Math.imul(i,1664525)+1013904223>>>0)+.5)/4294967296;for(let[f,t]of y.entries()){let d=2*Math.PI/t.span,x=Math.sqrt(z*2*Math.PI/t.peak),s=f*e*e*2,o=0;for(let a=0;a<e;a++)for(let l=0;l<e;l++){if(l===e/2||a===e/2)continue;let g=(l<e/2?l:l-e)*d,n=(a<e/2?a:a-e)*d,r=Math.hypot(g,n);if(r<=t.low||r>=t.high)continue;let c=Math.sqrt(z*r),w=c/x,U=w<1?.07:.09,M=Math.exp(-.5*((w-1)/U)**2),S=(g*.88+n*.475)/r,C=.1+Math.max(0,S)**(f===0?6:3),F=Math.min(1,(r-t.low)/(.24*t.low),(t.high-r)/(.2*t.high)),$=Math.exp(-1.25/w**4)*3.3**M*C*F/(c**6*r),b=Math.sqrt(-$*Math.log(p())),k=2*Math.PI*p(),P=s+(a*e+l)*2;u[P]=b*Math.cos(k),u[P+1]=b*Math.sin(k),o+=2*b*b}let m=t.height/Math.sqrt(o),v=s+e*e*2;for(let a=s;a<v;a++)u[a]*=m}return u}var X=`
const n = ${e}u;
const mask = n - 1u;
const spans = ${j};
const tau = 6.28318530718;

struct Wave { heightX: vec4f, z: vec2f }
struct Clock { time: f32, delta: f32 }
@group(0) @binding(0) var<uniform> clock: Clock;
@group(0) @binding(1) var<storage, read> spectrum: array<vec2f>;
@group(0) @binding(2) var<storage, read_write> rows: array<Wave>;
@group(0) @binding(3) var<storage, read_write> spatial: array<vec4f>;
@group(0) @binding(4) var<storage, read> oldFoam: array<f32>;
@group(0) @binding(5) var<storage, read_write> newFoam: array<f32>;
@group(0) @binding(6) var displacement: texture_storage_2d_array<rgba16float, write>;
@group(0) @binding(7) var differential: texture_storage_2d_array<rgba16float, write>;
var<workgroup> signal: array<Wave, ${e}>;

fn index(x: u32, z: u32, layer: u32) -> u32 {
  return ((layer * n + (z & mask)) * n + (x & mask));
}

fn complex(a: vec2f, b: vec2f) -> vec2f {
  return vec2f(a.x * b.x - a.y * b.y, a.x * b.y + a.y * b.x);
}

fn butterfly(lane: u32) {
  for (var stride = 1u; stride < n; stride *= 2u) {
    if (lane < n / 2u) {
      let j = lane % stride;
      let i = (lane / stride) * (2u * stride) + j;
      let a = signal[i];
      let b = signal[i + stride];
      let phase = tau * f32(j) / f32(2u * stride);
      let twiddle = vec2f(cos(phase), sin(phase));
      let rotated = vec4f(complex(b.heightX.xy, twiddle), complex(b.heightX.zw, twiddle));
      let z = complex(b.z, twiddle);
      signal[i] = Wave(a.heightX + rotated, a.z + z);
      signal[i + stride] = Wave(a.heightX - rotated, a.z - z);
    }
    workgroupBarrier();
  }
}

@compute @workgroup_size(${e})
fn transformRows(@builtin(local_invocation_index) lane: u32, @builtin(workgroup_id) line: vec3u) {
  let x = lane;
  let z = line.x;
  let layer = line.y;
  let bin = vec2i(i32(x), i32(z));
  let centered = select(bin, bin - i32(n), bin >= vec2i(i32(n / 2u)));
  let k = vec2f(centered) * tau / spans[layer];
  let magnitude = length(k);
  let phase = sqrt(${z} * magnitude) * clock.time;
  let evolve = vec2f(cos(phase), -sin(phase));
  let a = spectrum[index(x, z, layer)];
  let b = spectrum[index(n - x, n - z, layer)] * vec2f(1.0, -1.0);
  let height = complex(a, evolve) + complex(b, evolve * vec2f(1.0, -1.0));
  let shifted = vec2f(-height.y, height.x) * select(1.15, 0.85, layer == 1u);
  let direction = k / max(magnitude, 0.0001);
  signal[reverseBits(lane) >> ${32-_}u] =
    Wave(vec4f(height, shifted * direction.x), shifted * direction.y);
  workgroupBarrier();
  butterfly(lane);
  rows[index(x, z, layer)] = signal[lane];
}

@compute @workgroup_size(${e})
fn transformColumns(@builtin(local_invocation_index) lane: u32, @builtin(workgroup_id) line: vec3u) {
  let x = line.x;
  let z = lane;
  let layer = line.y;
  signal[reverseBits(lane) >> ${32-_}u] = rows[index(x, z, layer)];
  workgroupBarrier();
  butterfly(lane);
  let wave = signal[lane];
  spatial[index(x, z, layer)] = vec4f(wave.heightX.z, wave.heightX.x, wave.z.x, 0.0);
}

@compute @workgroup_size(8, 8)
fn resolve(@builtin(global_invocation_id) point: vec3u) {
  let x = point.x;
  let z = point.y;
  let layer = point.z;
  let i = index(x, z, layer);
  let scale = f32(n) * 0.5 / spans[layer];
  let dx = (spatial[index(x + 1u, z, layer)].xyz - spatial[index(x - 1u, z, layer)].xyz) * scale;
  let dz = (spatial[index(x, z + 1u, layer)].xyz - spatial[index(x, z - 1u, layer)].xyz) * scale;
  let normal = cross(dz + vec3f(0.0, 0.0, 1.0), dx + vec3f(1.0, 0.0, 0.0));
  let jacobian = normal.y;
  let slope = clamp(normal.xz / max(0.24, jacobian), vec2f(-2.5), vec2f(2.5));
  let wave = spatial[i].xyz;
  let crest = (1.0 - smoothstep(0.27, 0.58, jacobian)) * smoothstep(0.02, 0.38, wave.y);
  let drift = min(clock.delta * f32(n) / spans[layer] * vec2f(0.63, 0.34), vec2f(0.98));
  let trail = mix(
    mix(oldFoam[i], oldFoam[index(x - 1u, z, layer)], drift.x),
    mix(oldFoam[index(x, z - 1u, layer)], oldFoam[index(x - 1u, z - 1u, layer)], drift.x),
    drift.y,
  );
  let foam = max(crest, trail * exp(-clock.delta * 1.18));
  newFoam[i] = foam;
  textureStore(displacement, vec2i(point.xy), i32(layer), vec4f(wave, foam));
  textureStore(differential, vec2i(point.xy), i32(layer), vec4f(slope, jacobian, dot(slope, slope)));
}
`,G=class u{constructor(i,p,f,t,{displacement:d,differential:x}){this.rows=p;this.columns=f;this.resolve=t;let s=i.createBuffer({size:16,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST}),o=r=>i.createBuffer({size:r,usage:GPUBufferUsage.STORAGE|GPUBufferUsage.COPY_DST}),m=o(h*8);i.queue.writeBuffer(m,0,R());let v=o(h*32),a=o(h*16),l=[o(h*4),o(h*4)];this.buffers=[s,m,v,a,...l],this.clockBuffer=s;let g=(r,c)=>i.createBindGroup({layout:r.getBindGroupLayout(0),entries:c}),n=(r,c)=>({binding:r,resource:{buffer:c}});this.groups=[g(p,[n(0,s),n(1,m),n(2,v)]),g(f,[n(2,v),n(3,a)]),...l.map((r,c)=>g(t,[n(0,s),n(3,a),n(4,r),n(5,l[1-c]),{binding:6,resource:d},{binding:7,resource:x}]))]}static async create(i,p){let f=i.createShaderModule({code:X,label:"ocean spectrum and inverse FFT"}),t=o=>i.createComputePipelineAsync({label:o,layout:"auto",compute:{module:f,entryPoint:o}}),[d,x,s]=await Promise.all([t("transformRows"),t("transformColumns"),t("resolve")]);return new u(i,d,x,s,p)}buffers;clockBuffer;groups;nativeResources(){return{clock:this.clockBuffer,bindings:this.groups,passes:[{pipeline:this.rows,groups:[e,y.length,1]},{pipeline:this.columns,groups:[e,y.length,1]},{pipeline:this.resolve,groups:[e/8,e/8,y.length]}]}}dispose(){for(let i of this.buffers)i.destroy()}};export{G as OceanWaves};
