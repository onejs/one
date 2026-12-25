import o from"typegpu";import*as t from"typegpu/data";var e=t.struct({direction:t.vec3f,color:t.vec3f,shadow:t.f32}),r=o.fn([],t.u32)`() -> u32 { return scene_lightCount(); }`,d=o.fn([t.u32,t.vec3f],e)`(index: u32, world: vec3f) -> LightSample {
  let light = scene_light(index, world);
  return LightSample(light.direction, light.color, light.shadow);
}`.$uses({LightSample:e});export{e as LightSample,d as light,r as lightCount};
