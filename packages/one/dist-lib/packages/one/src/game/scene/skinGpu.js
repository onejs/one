var c=34,u={arrayStride:24,attributes:[{shaderLocation:7,offset:0,format:"uint16x4"},{shaderLocation:8,offset:8,format:"float32x4"}]},m="@location(7) joints: vec4u, @location(8) weights: vec4f,",x=`
@group(1) @binding(34) var<storage, read> jointPalette: array<vec4f>;

struct DeformedVertex { position: vec3f, normal: vec3f }

fn skinVertex(in: VertexIn, instance: u32) -> DeformedVertex {
  let entity = instanceEntry(instance) & 0xfffffu;
  if (entity >= bitcast<u32>(jointPalette[0].x)) {
    return DeformedVertex(in.position, in.normal);
  }
  let pair = bitcast<vec4u>(jointPalette[1u + entity / 2u]);
  let lane = (entity & 1u) * 2u;
  let start = pair[lane];
  let count = pair[lane + 1u];
  var transform: mat4x4f;
  var total = 0.0;
  for (var i = 0u; i < 4u; i++) {
    let j = in.joints[i];
    let w = in.weights[i];
    if (j < count && w > 0.0) {
      let m = start + j * 4u;
      transform += w * mat4x4f(jointPalette[m], jointPalette[m + 1u], jointPalette[m + 2u], jointPalette[m + 3u]);
      total += w;
    }
  }
  if (total == 0.0) { return DeformedVertex(in.position, in.normal); }
  let x = transform[0].xyz;
  let y = transform[1].xyz;
  let z = transform[2].xyz;
  let cofactors = mat3x3f(cross(y, z), cross(z, x), cross(x, y));
  let direction = (cofactors * in.normal) * sign(dot(x, cofactors[0]));
  let normal = select(in.normal, normalize(direction), dot(direction, direction) > 0.0);
  return DeformedVertex((transform * vec4f(in.position, 1.0)).xyz / total, normal);
}
`;function y(o,s,e){let{joints:i,weights:n}=s;if(i.length!==e*4||n.length!==e*4||n.some(t=>!Number.isFinite(t)||t<0))throw new RangeError("invalid skinned mesh attributes");let r=new ArrayBuffer(e*u.arrayStride),f=new Uint16Array(r),l=new Float32Array(r);for(let t=0;t<e;t++)f.set(i.subarray(t*4,t*4+4),t*12),l.set(n.subarray(t*4,t*4+4),t*6+2);let a=o.createBuffer({size:Math.max(24,r.byteLength),usage:GPUBufferUsage.VERTEX|GPUBufferUsage.COPY_DST});return o.queue.writeBuffer(a,0,r),a}export{c as skinBinding,y as skinBuffer,m as skinInputs,x as skinShader,u as skinVertexLayout};
