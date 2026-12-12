import{G,cr,Gn}from"/demos/tidekeep/c/4c5xrdhd.js";var _=7,m=[{span:cr[0],peak:12.3,low:0.24,high:4.6,height:0.31},{span:cr[1],peak:1.9,low:2.8,high:26,height:0.042}],g=m.length*G*G,w=9.81;function C(){let u=new Float32Array(g*2),r=1829,c=()=>((r=Math.imul(r,1664525)+1013904223>>>0)+0.5)/4294967296;for(let[f,e]of m.entries()){let d=2*Math.PI/e.span,h=Math.sqrt(w*2*Math.PI/e.peak),o=f*G*G*2,l=0;for(let t=0;t<G;t++)for(let n=0;n<G;n++){if(n===G/2||t===G/2)continue;let p=(n<G/2?n:n-G)*d,i=(t<G/2?t:t-G)*d,a=Math.hypot(p,i);if(a<=e.low||a>=e.high)continue;let s=Math.sqrt(w*a),b=s/h,M=b<1?0.07:0.09,B=Math.exp(-0.5*((b-1)/M)**2),P=(p*0.88+i*0.475)/a,F=0.1+Math.max(0,P)**(f===0?6:3),U=Math.min(1,(a-e.low)/(0.24*e.low),(e.high-a)/(0.2*e.high)),j=Math.exp(-1.25/b**4)*3.3**B*F*U/(s**6*a),y=Math.sqrt(-j*Math.log(c())),z=2*Math.PI*c(),k=o+(t*G+n)*2;u[k]=y*Math.cos(z),u[k+1]=y*Math.sin(z),l+=2*y*y}let x=e.height/Math.sqrt(l),v=o+G*G*2;for(let t=o;t<v;t++)u[t]*=x}return u}var X=`
const n = ${G}u;
const mask = n - 1u;
const spans = ${Gn};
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
var<workgroup> signal: array<Wave, ${G}>;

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

@compute @workgroup_size(${G})
fn transformRows(@builtin(local_invocation_index) lane: u32, @builtin(workgroup_id) line: vec3u) {
  let x = lane;
  let z = line.x;
  let layer = line.y;
  let bin = vec2i(i32(x), i32(z));
  let centered = select(bin, bin - i32(n), bin >= vec2i(i32(n / 2u)));
  let k = vec2f(centered) * tau / spans[layer];
  let magnitude = length(k);
  let phase = sqrt(${w} * magnitude) * clock.time;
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

@compute @workgroup_size(${G})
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
`,W=class u{constructor(r,c,f,e,{displacement:d,differential:h}){this.rows=c,this.columns=f,this.resolve=e;let o=r.createBuffer({size:16,usage:GPUBufferUsage.UNIFORM|GPUBufferUsage.COPY_DST}),l=(a)=>r.createBuffer({size:a,usage:GPUBufferUsage.STORAGE|GPUBufferUsage.COPY_DST}),x=l(g*8);r.queue.writeBuffer(x,0,C());let v=l(g*32),t=l(g*16),n=[l(g*4),l(g*4)];this.buffers=[o,x,v,t,...n],this.clockBuffer=o;let p=(a,s)=>r.createBindGroup({layout:a.getBindGroupLayout(0),entries:s}),i=(a,s)=>({binding:a,resource:{buffer:s}});this.groups=[p(c,[i(0,o),i(1,x),i(2,v)]),p(f,[i(2,v),i(3,t)]),...n.map((a,s)=>p(e,[i(0,o),i(3,t),i(4,a),i(5,n[1-s]),{binding:6,resource:d},{binding:7,resource:h}]))]}static async create(r,c){let f=r.createShaderModule({code:X,label:"ocean spectrum and inverse FFT"}),e=(l)=>r.createComputePipelineAsync({label:l,layout:"auto",compute:{module:f,entryPoint:l}}),[d,h,o]=await Promise.all([e("transformRows"),e("transformColumns"),e("resolve")]);return new u(r,d,h,o,c)}buffers;clockBuffer;groups;nativeResources(){return{clock:this.clockBuffer,bindings:this.groups,passes:[{pipeline:this.rows,groups:[G,m.length,1]},{pipeline:this.columns,groups:[G,m.length,1]},{pipeline:this.resolve,groups:[G/8,G/8,m.length]}]}}dispose(){for(let r of this.buffers)r.destroy()}};export{W as OceanWaves};
