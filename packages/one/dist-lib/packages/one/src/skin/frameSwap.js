import{shaderProgram as i}from"../platform/shaderContract.js";var h=420,b=`
fn shade(uv: vec2f) -> vec4f {
  let progress = clamp(uniforms.time / ${h/1e3}, 0.0, 1.0);
  let aspect = uniforms.resolution / max(uniforms.resolution.x, uniforms.resolution.y);
  let offset = uv - vec2f(0.5);
  let distance = length(offset * aspect);
  let edge = mix(-0.06, 0.5 * length(aspect) + 0.06, progress);
  let front = distance - edge;
  let ripple = sin(front * 95.0) * exp(-abs(front) * 45.0) * 0.04;
  let old = sample_backdrop(uv + offset * ripple);
  return vec4f(old.rgb, old.a * smoothstep(-0.025, 0.035, front));
}`;function y(){return i(b,void 0,"backdrop")}var f=Symbol.for("one.skin.capture-frame"),c=Symbol.for("one.skin.prewarm-shader");function k(e){Reflect.set(globalThis,f,e)}function v(e){return Reflect.get(globalThis,f)?.(e)}function w(e){Reflect.set(globalThis,c,e)}function x(e){if(!e)return;let t=Reflect.get(globalThis,c);if(!t)return;let o=new Set;for(let s of e.roles.values())for(let p of[...s.underlays,...s.overlays]){let r=p.shader;if(!r)continue;let n=!!r.effect,a=Object.keys(r.uniforms??{}),l=`${n?1:0}:${a.join(",")}:${r.source}`;if(o.has(l))continue;o.add(l);let u=Object.fromEntries(a.map(g=>[g,0])),{wgsl:d,data:m}=i(r.source,u,n?"backdrop":"none");t(d,m.byteLength,n)}}export{v as captureSkinFrame,k as installSkinFrameCapture,w as installSkinShaderPrewarm,x as prewarmSkinShaders,h as skinRippleDuration,y as skinRippleProgram};
