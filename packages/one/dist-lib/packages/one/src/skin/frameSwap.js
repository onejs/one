import{shaderProgram as f}from"../platform/shaderContract.js";var b=420,y=`
fn shade(uv: vec2f) -> vec4f {
  let progress = clamp(uniforms.time / ${b/1e3}, 0.0, 1.0);
  let aspect = uniforms.resolution / max(uniforms.resolution.x, uniforms.resolution.y);
  let offset = uv - vec2f(0.5);
  let distance = length(offset * aspect);
  let edge = mix(-0.06, 0.5 * length(aspect) + 0.06, progress);
  let front = distance - edge;
  let ripple = sin(front * 95.0) * exp(-abs(front) * 45.0) * 0.04;
  let old = sample_backdrop(uv + offset * ripple);
  return vec4f(old.rgb, old.a * smoothstep(-0.025, 0.035, front));
}`;function S(){return f(y,void 0,"backdrop")}var c=Symbol.for("one.skin.capture-frame"),p=Symbol.for("one.skin.prewarm-shader");function w(e){Reflect.set(globalThis,c,e)}function v(e){return Reflect.get(globalThis,c)?.(e)}function x(e){Reflect.set(globalThis,p,e)}function P(e){let t=Reflect.get(globalThis,p);if(!t)return;let o=S();if(t(o.wgsl,o.data.byteLength,!0),!e)return;let s=new Set;for(let a of e.roles.values())for(let u of[...a.underlays,...a.overlays]){let r=u.shader;if(!r)continue;let n=!!r.effect,l=Object.keys(r.uniforms??{}),i=`${n?1:0}:${l.join(",")}:${r.source}`;if(s.has(i))continue;s.add(i);let d=Object.fromEntries(l.map(h=>[h,0])),{wgsl:m,data:g}=f(r.source,d,n?"backdrop":"none");t(m,g.byteLength,n)}}export{v as captureSkinFrame,w as installSkinFrameCapture,x as installSkinShaderPrewarm,P as prewarmSkinShaders,b as skinRippleDuration,S as skinRippleProgram};
