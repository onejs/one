import t from"typegpu";import*as e from"typegpu/data";var o=e.struct({viewProjection:e.mat4x4f,inverseViewProjection:e.mat4x4f,eye:e.vec3f,size:e.vec2f}),r=t["~unstable"].rawCodeSnippet("scene_camera.view",o,"uniform",!1),n=t.fn([e.vec2u],e.f32)`(pixel: vec2u) -> f32 {
  return textureLoad(scene_depth, scene_pixel(pixel), 0);
}`,i=t.fn([e.vec2u],e.vec4f)`(pixel: vec2u) -> vec4f {
  return scene_opaqueLight(scene_pixel(pixel));
}`;export{o as ViewCamera,i as loadSceneColor,n as loadSceneDepth,r as viewCamera};
