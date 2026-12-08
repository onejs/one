import x from"typegpu";import*as r from"typegpu/data";var f={"2d":r.texture2d,cube:r.textureCube,"3d":r.texture3d},g=["colorTexture","ormTexture","normalTexture","emissiveTexture","occlusion"];function y(n){let t=[],o=g.map((l,i)=>{let u=l==="occlusion"?n.gltf?.occlusion:n[l];if(!u)return;let d=t.length;t.push({id:u,kind:"2d",srgb:i===0||i===3,normal:i===2});let c=n.gltf?.uvSets[i]===1?"in.uv1":"in.uv";return`textureSample(map${d}, sample${d}, ${c})`});for(let{slot:l,texture:i}of n.textures??[]){if(t.some(u=>u.slot===l))throw new Error("Scene.material repeats a texture slot");t.push({id:i,kind:l.kind,srgb:!1,slot:l})}if(!t.length)return;let[e,s,p,a,m]=o;return{maps:t,...b(t,2),color:e?`in.color * ${e}`:"in.color",alpha:e?`in.alpha * ${e}.a`:"in.alpha",normal:p?`mapNormal(n, in.world, ${n.gltf?.uvSets[2]===1?"in.uv1":"in.uv"}, ${p}.xyz)`:"n",normalFunction:p?`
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
}`:"",orm:s?`let orm = ${s}.rgb;`:"let orm = vec3f(1.0);",emission:a?`matUniform.emissive.rgb * ${a}.rgb`:"matUniform.emissive.rgb",occlusion:m?`mix(1.0, ${m}.r, matUniform.mapParams.y)`:n.gltf?"1.0":"orm.r"}}function b(n,t){return{declarations:n.map(({kind:o},e)=>`
@group(1) @binding(${t+e*2}) var map${e}: texture_${o}<f32>;
@group(1) @binding(${t+e*2+1}) var sample${e}: sampler;`).join(""),config(o){let{rawCodeSnippet:e}=x["~unstable"];for(let[s,{kind:p,slot:a}]of n.entries())a&&(o=o.with(a.texture,e(`map${s}`,f[p](),"handle",!1)).with(a.sampler,e(`sample${s}`,r.sampler(),"handle",!1)));return o}}}export{y as materialTextures,b as textureShader};
