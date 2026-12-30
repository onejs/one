import v from"typegpu";import*as i from"typegpu/data";import{drawnParticles as w}from"./particleSlots.js";import{filterable as $}from"./texture.js";var x=e=>e.slot?.access==="write";function P(e=[],n){if(new Set(e.map(({slot:a})=>a)).size!==e.length)throw new Error(`${n} repeats a texture slot`);return e.map(({slot:a,texture:r})=>({id:r,kind:a.kind,srgb:!1,slot:a}))}var M=["colorTexture","ormTexture","normalTexture","emissiveTexture","occlusion","detailNormalTexture"];function k(e=[],n){if(new Set(e.map(({slot:a})=>a)).size!==e.length)throw new Error(`${n} repeats a buffer slot`);return e.map(({slot:a,buffer:r})=>({id:r,kind:"buffer",data:a}))}function q(e){let n=[],a=M.map((m,u)=>{let c=m==="occlusion"?e.gltf?.occlusion:e[m];if(!c)return;let g=n.length;n.push({id:c,kind:"2d",srgb:u===0||u===3,normal:u===2||u===5});let h=u===5?"(in.uv * matUniform.mapParams.w)":e.gltf?.uvSets[u]===1?"in.uv1":"in.uv";return`textureSampleBias(map${g}, sample${g}, ${h}, frame.renderParams.x)`});for(let{slot:m,texture:u}of e.textures??[]){if(n.some(c=>c.kind!=="buffer"&&c.slot===m))throw new Error("Scene.material repeats a texture slot");n.push({id:u,kind:m.kind,srgb:!1,slot:m})}if(n.push(...k(e.buffers,"Scene.material")),e.particles&&n.push({id:e.particles.buffer,kind:"buffer",data:w}),!n.length)return;T(n,"Scene.material");let[r,t,o,f,s,d]=a,l=e.gltf?.uvSets[2]===1?"in.uv1":"in.uv",p=o?`mapNormal(n, in.world, ${l}, ${o}.xyz)`:"n",y=d?`mapDetailNormal(${p}, in.world, in.uv, ${d}.xyz)`:p;return{maps:n,...b(n,2),color:r?`in.color * ${r}`:"in.color",alpha:r?`in.alpha * ${r}.a`:"in.alpha",normal:y,normalFunction:`${o?`
fn mapNormal(n: vec3f, p: vec3f, uv: vec2f, texel: vec3f) -> vec3f {
  let px = dpdx(p);
  let py = dpdy(p);
  let tx = dpdx(uv);
  let ty = dpdy(uv);
  let det = tx.x * ty.y - tx.y * ty.x;
  let tangent = (px * ty.y - py * tx.y) * sign(det);
  let ortho = tangent - n * dot(tangent, n);
  let lengthSq = dot(ortho, ortho);
  let t = ortho * inverseSqrt(max(lengthSq, 1e-20));
  let b = cross(n, t) * sign(det * dot(cross(px, py), n));
  let bump = texel * 2.0 - 1.0;
  let mapped = (t * bump.x + b * bump.y) * matUniform.mapParams.x + n * bump.z;
  return select(n, normalize(mapped), lengthSq > 1e-20);
}`:""}${d?`
fn mapDetailNormal(n: vec3f, p: vec3f, uv: vec2f, texel: vec3f) -> vec3f {
  let scaledUv = uv * matUniform.mapParams.w;
  let foot = max(length(dpdx(scaledUv)), length(dpdy(scaledUv)));
  let px = dpdx(p);
  let py = dpdy(p);
  let tx = dpdx(uv);
  let ty = dpdy(uv);
  let strength = matUniform.response.w * clamp(1.0 - smoothstep(0.25, 1.1, foot), 0.0, 1.0);
  if (strength <= 0.001) { return n; }
  let det = tx.x * ty.y - tx.y * ty.x;
  let tangent = (px * ty.y - py * tx.y) * sign(det);
  let ortho = tangent - n * dot(tangent, n);
  let lengthSq = dot(ortho, ortho);
  let t = ortho * inverseSqrt(max(lengthSq, 1e-20));
  let b = cross(n, t) * sign(det * dot(cross(px, py), n));
  let bump = texel * 2.0 - 1.0;
  let mapped = (t * bump.x + b * bump.y) * strength + n * max(bump.z, 0.01);
  return select(n, normalize(mapped), lengthSq > 1e-20);
}`:""}`,orm:t?`let orm = ${t}.rgb;`:"let orm = vec3f(1.0);",emission:f?`matUniform.emissive.rgb * ${f}.rgb`:"matUniform.emissive.rgb",occlusion:s?`mix(1.0, ${s}.r, matUniform.mapParams.y)`:e.gltf?"1.0":"orm.r"}}function b(e,n){let a=n,r=e.map(t=>{let o=a;return a+=t.kind==="buffer"||x(t)?1:2,o});return{bindings:r,declarations:e.map((t,o)=>t.kind==="buffer"?`
@group(1) @binding(${r[o]}) var<storage, ${t.data.access==="write"?"read_write":"read"}> data${o}: array<Element${o}>;`:x(t)?`
@group(1) @binding(${r[o]}) var map${o}: texture_storage_${t.kind}<${t.slot?.format}, write>;`:`
@group(1) @binding(${r[o]}) var map${o}: texture_${t.kind}<${t.slot?.format==="r32uint"?"u32":"f32"}>;
@group(1) @binding(${r[o]+1}) var sample${o}: sampler;`).join(""),externals:Object.fromEntries(e.flatMap((t,o)=>t.kind==="buffer"?[[`Element${o}`,t.data.schema]]:[])),config(t){let{rawCodeSnippet:o}=v["~unstable"];for(let[f,s]of e.entries()){if(s.kind==="buffer"){t=t.with(s.data.data,o(`data${f}`,i.arrayOf(s.data.schema,0),s.data.access==="write"?"mutable":"readonly"));continue}let{kind:d,slot:l}=s;if(!l)continue;if(l.access==="write"&&l.format&&d!=="cube"){t=t.with(l.texture,o(`map${f}`,d==="3d"?i.textureStorage3d(l.format):i.textureStorage2d(l.format),"handle",!1));continue}let p=l.format==="r32uint"?i.u32:i.f32;t=t.with(l.texture,o(`map${f}`,d==="cube"?i.textureCube(p):d==="3d"?i.texture3d(p):i.texture2d(p),"handle",!1)).with(l.sampler,o(`sample${f}`,i.sampler(),"handle",!1))}return t}}}function S(e,n,a){return e.flatMap((r,t)=>r.kind==="buffer"?[{binding:n[t],visibility:a(r),buffer:{type:r.data.access==="write"?"storage":"read-only-storage"}}]:x(r)?[{binding:n[t],visibility:a(r),storageTexture:{format:r.slot.format,viewDimension:r.kind==="3d"?"3d":"2d"}}]:[{binding:n[t],visibility:a(r),texture:{viewDimension:r.kind,sampleType:r.slot?.format==="r32uint"?"uint":$(r.slot?.format)?"float":"unfilterable-float"}},{binding:n[t]+1,visibility:a(r),sampler:{type:"filtering"}}])}function T(e,n){if(e.some(a=>(a.kind==="buffer"?a.data.access:a.slot?.access)==="write"))throw new Error(`${n} reads its buffers and textures; write them from Scene.compute`);return e}var z=e=>S(e,b(e,2).bindings,n=>GPUShaderStage.FRAGMENT|(n.kind==="buffer"||n.slot?GPUShaderStage.VERTEX:0));export{k as bufferMaps,S as mapLayoutEntries,z as materialLayoutEntries,q as materialTextures,T as readOnly,P as textureMaps,b as textureShader};
