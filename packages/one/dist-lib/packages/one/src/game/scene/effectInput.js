import t from"typegpu";import*as e from"typegpu/data";import{SurfaceInput as c}from"./surface.js";var r=e.struct({color:e.vec4f,uv:e.vec2f,texel:e.vec2f,depth:e.f32,params:e.vec4f,time:e.f32,eye:e.vec3f,ray:e.vec3f}),p=t.fn([e.vec2f],e.vec4f)`(uv: vec2f) -> vec4f {
  return scene_sourceAt(scene_pixelAt(uv));
}`,d=t.fn([e.vec2f],e.f32)`(uv: vec2f) -> f32 {
  return scene_depthAt(scene_pixelAt(uv));
}`,u=t.fn([c],e.f32)`(input: SurfaceInput) -> f32 {
  return scene_distanceBehind(input.world, input.view, input.screen);
}`.$uses({SurfaceInput:c});export{r as EffectInput,u as distanceBehind,p as sampleSceneColor,d as sampleSceneDepth};
