import t from"typegpu";import*as e from"typegpu/data";var f=e.struct({color:e.vec4f,uv:e.vec2f,texel:e.vec2f,depth:e.f32,params:e.vec4f,time:e.f32,eye:e.vec3f,ray:e.vec3f}),r=`
  let low = vec2i(frame.region.xy);
  let pixel = clamp(vec2i(frame.region.xy + uv * frame.region.zw), low, low + vec2i(frame.region.zw) - 1);`,o=t.fn([e.vec2f],e.vec4f)`(uv: vec2f) -> vec4f {${r}
  return textureLoad(source, pixel, 0);
}`,v=t.fn([e.vec2f],e.f32)`(uv: vec2f) -> f32 {${r}
  return textureLoad(depth, pixel, 0);
}`;export{f as EffectInput,o as sampleSceneColor,v as sampleSceneDepth};
